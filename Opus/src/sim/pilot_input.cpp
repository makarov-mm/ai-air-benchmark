#include "sim/pilot_input.h"

#include <fstream>
#include <sstream>

namespace bw {
namespace {

constexpr double kThrottleRate = 0.35;   // Fraction of full travel per second

/// Digital stick: slow at first for fine corrections, faster when held, quick return to neutral.
double StepStick(double value, double command, double dt) {
    if (command == 0.0) return Approach(value, 0.0, 5.0 * dt);
    if (value * command < 0.0) return Approach(value, 0.0, 9.0 * dt);
    return Approach(value, command, (1.7 + 3.6 * std::abs(value)) * dt);
}

double PropellerTorque(const AircraftSpec& spec, const FlightState& s) {
    const EngineState& e = s.engine[0];
    return e.power / (std::max(e.rpm, 400.0) * (2.0 * kPi / 60.0) * 0.48) * spec.torqueFactor;
}

/// Rolling moment of both ailerons at full deflection.
double AileronMoment(const AircraftSpec& spec, const FlightState& s) {
    double moment = 0.0;
    for (const LiftPanel& panel : spec.panels) {
        if (panel.kind == LiftPanel::Kind::WingOuter) moment += panel.area * std::abs(panel.position.x);
    }
    return moment * s.dynamicPressure * spec.wing.slope * spec.aileronPower;
}

}  // namespace

void PlayerControls::Reset() { *this = PlayerControls{}; }

FlightControls PlayerControls::Update(const PilotKeys& keys, const AircraftSpec& spec, const FlightState& s, double dt) {
    const auto axis = [&](Key negative, Key positive) { return (keys.Has(positive) ? 1.0 : 0.0) - (keys.Has(negative) ? 1.0 : 0.0); };
    throttle_ = Clamp(throttle_ + axis(Key::ThrottleDown, Key::ThrottleUp) * kThrottleRate * dt, 0.0, 1.0);
    pitch_ = StepStick(pitch_, axis(Key::PitchDown, Key::PitchUp), dt);
    roll_ = StepStick(roll_, axis(Key::RollLeft, Key::RollRight), dt);
    yaw_ = StepStick(yaw_, axis(Key::YawLeft, Key::YawRight), dt);
    if (keys.Has(Key::ToggleGear) && !(gearDown_ && s.mainWheelsOnGround)) gearDown_ = !gearDown_;
    if (keys.Has(Key::CycleFlaps)) flaps_ = NextFlapSetting(flaps_);

    FlightControls c;
    c.throttle = throttle_;
    c.gearDown = gearDown_;
    c.flaps = flaps_;
    c.brakes = keys.Has(Key::Brakes);

    const bool flying = !s.onGround && s.airspeed > 25.0;
    const double bank = s.Bank(), rollRate = -s.omega.z, yawRate = -s.omega.y, pitchRate = s.omega.x;
    if (flying) {
        // Pitch trim follows the load needed to hold the current flight path while the stick rests near neutral.
        const double neutral = Square(Saturate(1.0 - std::abs(pitch_) * 2.5));
        const double banked = Clamp(std::abs(bank), 0.0, Radians(62.0));
        const double inverted = SmoothStep(Radians(62.0), Radians(110.0), std::abs(bank));
        const double turn = kGravity / std::max(s.airspeed, 30.0) * std::sin(banked) * std::tan(banked) * (1.0 - inverted);
        const double error = turn - pitchRate;
        trim_ = Clamp(trim_ + error * neutral * 1.5 * dt, -0.42, 0.55);
        c.pitch = Clamp(pitch_ + trim_ * (1.0 - std::abs(pitch_)) + error * neutral * 0.9, -1.0, 1.0);

        // Ailerons balance the propeller torque and hold the bank angle while the roll keys are released.
        const double balance = 0.85 * PropellerTorque(spec, s) / std::max(AileronMoment(spec, s), 1.0);
        if (roll_ == 0.0) {
            // Near the vertical a bank angle has no meaning. Only the roll rate is held there, so loops stay in their plane.
            const bool steep = std::abs(s.pose.orientation.Forward().y) > 0.72;
            if (steep) bankHeld_ = false;
            if (!steep && !bankHeld_ && std::abs(rollRate) < Radians(25.0)) {
                heldBank_ = std::abs(bank) < Radians(6.0) ? 0.0 : bank;
                bankHeld_ = true;
            }
            const double wanted = bankHeld_ ? Clamp(WrapAngle(heldBank_ - bank) * 1.6, -0.5, 0.5) : 0.0;
            const double rollError = wanted - rollRate;
            rollTrim_ = Clamp(rollTrim_ + rollError * 0.5 * dt, -0.25, 0.25);
            c.roll = Clamp(balance + rollTrim_ + rollError * 0.28, -1.0, 1.0);
        } else {
            bankHeld_ = false;
            c.roll = Clamp(roll_ + (balance + rollTrim_) * (1.0 - std::abs(roll_)), -1.0, 1.0);
        }

        // Coordination: the rudder removes sideslip and damps yaw unless the player steps on it.
        const double feetOff = Saturate(1.0 - std::abs(yaw_) * 2.0);
        const double desiredYaw = kGravity / std::max(s.airspeed, 30.0) * std::sin(bank);
        c.yaw = Clamp(yaw_ + feetOff * (2.6 * s.beta + 0.9 * (desiredYaw - yawRate)), -1.0, 1.0);
        headingHeld_ = false;
    } else {
        bankHeld_ = false;
        trim_ = Approach(trim_, 0.0, dt);
        rollTrim_ = Approach(rollTrim_, 0.0, dt);
        c.pitch = pitch_;
        if (pitch_ == 0.0 && s.groundSpeed > 12.0) {
            // With the tail off the ground the released stick keeps the propeller clear of the runway.
            const bool landing = s.throttle < 0.4;
            const double level = Clamp((Radians(2.0) - s.Pitch()) * 5.0 - s.omega.x * 0.9, landing ? -0.35 : -0.12, 0.9);
            // After a landing it first pins the wheels down, then lowers the tail for steering.
            const double fast = SmoothStep(KmhToMs(100), KmhToMs(130), s.airspeed);
            if (landing) c.pitch = Lerp(0.45, s.wheel[2].contact ? 0.0 : level, fast);
            else if (!s.wheel[2].contact) c.pitch = level;
        }
        // Ailerons keep the wings level during the takeoff run while the keys are released.
        c.roll = Clamp(roll_ + (roll_ == 0.0 ? -1.5 * bank - 0.5 * rollRate : 0.0), -1.0, 1.0);
        // Hold the runway heading while the rudder keys are released. After a touchdown with drift the nose follows the track.
        const double heading = s.Heading();
        if (yaw_ != 0.0) {
            heldHeading_ = heading + yawRate * 0.3;
            headingHeld_ = true;
        } else if (!headingHeld_) {
            heldHeading_ = s.groundSpeed > 15.0 ? HeadingOf(s.velocity) : heading;
            headingHeld_ = true;
        }
        const double steer = WrapAngle(heldHeading_ - heading) * 7.0 - yawRate * 4.0;
        c.yaw = Clamp(yaw_ + (yaw_ == 0.0 ? steer : 0.0), -1.0, 1.0);
    }
    return c;
}

void InputRecording::Record(uint32_t tick, const PilotKeys& keys) {
    if (changes_.empty() ? keys.bits == 0 : changes_.back().bits == keys.bits) return;
    changes_.push_back({tick, keys.bits});
}

PilotKeys InputRecording::At(uint32_t tick) {
    while (cursor_ < changes_.size() && changes_[cursor_].tick <= tick) current_.bits = changes_[cursor_++].bits;
    return current_;
}

bool InputRecording::Save(const std::string& path) const {
    std::ofstream file(path, std::ios::trunc);
    if (!file) return false;
    file << "BREAKWATER INPUT 1\n# tick key_bits_hex (inputs only, " << kTicksPerSecond << " ticks per second)\n";
    for (const Change& change : changes_) file << change.tick << ' ' << std::hex << change.bits << std::dec << '\n';
    return static_cast<bool>(file);
}

bool InputRecording::Load(const std::string& path) {
    std::ifstream file(path);
    std::string line;
    if (!file || !std::getline(file, line) || !line.starts_with("BREAKWATER INPUT 1")) return false;
    changes_.clear();
    Rewind();
    while (std::getline(file, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream in(line);
        uint32_t tick = 0, bits = 0;
        if (!(in >> tick >> std::hex >> bits)) return false;
        if (!changes_.empty() && tick < changes_.back().tick) return false;
        changes_.push_back({tick, static_cast<uint16_t>(bits)});
    }
    return true;
}

}  // namespace bw
