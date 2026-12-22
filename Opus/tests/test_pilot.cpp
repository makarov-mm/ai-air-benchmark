#include "test_pilot.h"

#include <cstdio>

#include "world/world.h"

namespace bw {
namespace {

Vec3d Flat(const Vec3d& v) { return Normalize(Vec3d{v.x, 0.0, v.z}, Vec3d{0, 0, -1}); }

/// Taps a key so that the average stick position follows the wanted value. Keys change at most every few ticks.
int KeyForStick(double wanted, double stick, int current, int& ticks, double& balance) {
    balance = Clamp(balance + (wanted - stick) * 0.25, -1.0, 1.0);
    if (++ticks < 4) return current;
    int next = 0;
    if (wanted > 0.95 || (balance > 0.16 && wanted > stick - 0.05)) next = 1;
    else if (wanted < -0.95 || (balance < -0.16 && wanted < stick + 0.05)) next = -1;
    if (next != current) ticks = 0;
    return next;
}

}  // namespace

TestPilot::TestPilot(const TestPilotOptions& options) : options_(options), random_(options.seed, 900) {}

void TestPilot::Press(PilotKeys& keys, Key key, double minimumGap) {
    if (time_ - lastPress_ < minimumGap) return;
    keys.Set(key);
    lastPress_ = time_;
}

void TestPilot::HoldThrottle(const Simulation& simulation, PilotKeys& keys, double wanted) const {
    const double throttle = simulation.Controls().Throttle();
    if (throttle < wanted - 0.02) keys.Set(Key::ThrottleUp);
    if (throttle > wanted + 0.02) keys.Set(Key::ThrottleDown);
}

void TestPilot::SteerWithKeys(const Simulation& simulation, PilotKeys& keys, const SteeringGoal& goal) {
    const Aircraft& player = simulation.Player();
    const FlightState& s = player.flight;
    const SteeringSolution solution = SolveSteering(*player.spec, s, goal);
    const double rollRate = -s.omega.z;
    const double roll = Clamp(solution.bankError * 1.9 - rollRate * 0.30, -1.0, 1.0);
    const double aligned = std::max(std::cos(solution.bankError), 0.0);
    const double neutral = solution.supportUp;
    const double demand = std::abs(solution.bankError) < Radians(80.0) ? solution.load * aligned - neutral : 0.0;
    const double full = std::max(std::min(AvailableLoadFactor(*player.spec, s), 6.5) - neutral, 0.6);
    // Slow flight needs smaller corrections with more damping.
    const double slow = 1.0 - SmoothStep(KmhToMs(190), KmhToMs(290), s.airspeed);
    double pitch = Clamp(demand / full * Lerp(1.30, 0.55, slow) - Lerp(0.10, 0.75, slow) * (s.omega.x - kGravity * demand / std::max(s.airspeed, 40.0)), -1.0, 1.0);
    // In an escape a player simply holds the stick back once the wings are roughly level.
    if (escaping_ && std::abs(solution.bankError) < Radians(65.0) && s.velocity.y < 4.0) pitch = 1.0;
    // The flare is flown on the sink rate alone.
    if (flaring_) pitch = Clamp((-flareSink_ - s.velocity.y) * 0.34 - s.omega.x * 1.5, -0.25, 1.0);
    rollKey_ = KeyForStick(roll, simulation.Controls().StickRoll(), rollKey_, rollTicks_, rollBalance_);
    pitchKey_ = KeyForStick(pitch, simulation.Controls().StickPitch(), pitchKey_, pitchTicks_, pitchBalance_);
    if (goal.pointNose) {
        // Fine lateral aim with the rudder while the error is small.
        const Vec3d local = s.pose.orientation.InverseRotate(goal.direction);
        const double yaw = std::abs(local.x) < 0.07 && local.z < 0.0 ? Clamp(local.x * 11.0, -0.8, 0.8) : 0.0;
        yawKey_ = KeyForStick(yaw, simulation.Controls().Rudder(), yawKey_, yawTicks_, yawBalance_);
        if (yawKey_ > 0) keys.Set(Key::YawRight);
        if (yawKey_ < 0) keys.Set(Key::YawLeft);
    }
    if (rollKey_ > 0) keys.Set(Key::RollRight);
    if (rollKey_ < 0) keys.Set(Key::RollLeft);
    if (pitchKey_ > 0) keys.Set(Key::PitchUp);
    if (pitchKey_ < 0) keys.Set(Key::PitchDown);
}

bool TestPilot::AvoidGround(const Simulation& simulation, SteeringGoal& goal) {
    const FlightState& s = simulation.Player().flight;
    const Terrain& terrain = simulation.Environment().terrain;
    const double speed = std::max(Length(s.velocity), 40.0);
    const double dive = std::max(-s.velocity.y / speed, 0.0);
    const double tilt = Saturate((1.0 - s.pose.orientation.Up().y) * 0.5);
    const double recovery = speed * speed * (1.0 - std::sqrt(1.0 - dive * dive)) / (kGravity * 3.0) + dive * speed * (0.6 + 1.8 * tilt);
    double lowest = s.pose.position.y - terrain.SurfaceHeight(s.pose.position.x, s.pose.position.z) - recovery;
    for (double t = 1.0; t <= 7.0; t += 1.0) {
        const Vec3d p = s.pose.position + s.velocity * t;
        if (terrain.Height(p.x, p.z) > 5.0) lowest = std::min(lowest, p.y - terrain.Height(p.x, p.z));
    }
    if (lowest > (escaping_ ? 150.0 : 85.0)) return escaping_ = false;
    escaping_ = true;
    goal = {};
    goal.direction = Flat(s.velocity) * std::cos(Radians(22.0)) + Vec3d{0, std::sin(Radians(22.0)), 0};
    goal.maxLoad = 5.0;
    goal.gain = 2.4;
    return true;
}

void TestPilot::Depart(const Simulation& simulation, PilotKeys& keys) {
    const Aircraft& player = simulation.Player();
    const FlightState& s = player.flight;
    keys.Set(Key::ThrottleUp);
    const double speed = MsToKmh(s.indicatedAirspeed);
    if (s.onGround) {
        stage_ = "TAKEOFF RUN";
        if (speed > 163.0 && s.Pitch() < Radians(9.0)) keys.Set(Key::PitchUp);
        return;
    }
    stage_ = "CLIMB OUT";
    if (player.controls.gearDown && s.heightAboveGround > 9.0 && s.velocity.y > 1.0) Press(keys, Key::ToggleGear, 1.0);
    if (!player.controls.gearDown && player.controls.flaps == FlapSetting::Takeoff && speed > 205.0) Press(keys, Key::CycleFlaps, 1.0);
    SteeringGoal goal;
    const double climb = speed < 190.0 ? 0.045 : (speed < 240.0 ? 0.08 : 0.14);
    const Vec3d to = geo::kChannelMarker - s.pose.position;
    goal.direction = Normalize(Flat(to) + Vec3d{0, to.y > 60.0 ? climb : 0.0, 0});
    goal.maxLoad = 2.0;
    goal.gain = 0.9;
    SteerWithKeys(simulation, keys, goal);
}

void TestPilot::Engage(const Simulation& simulation, PilotKeys& keys) {
    const Aircraft& player = simulation.Player();
    const FlightState& s = player.flight;
    HoldThrottle(simulation, keys, 1.0);
    if (player.controls.gearDown) Press(keys, Key::ToggleGear, 1.0);
    if (player.controls.flaps != FlapSetting::Up && s.airspeed > 58.0) Press(keys, Key::CycleFlaps, 1.0);

    const int id = simulation.SelectedTarget();
    SteeringGoal goal;
    goal.maxLoad = options_.maxLoad;
    goal.gain = 1.8;
    if (id < 0) {
        const Vec3d to = FromEna(0.0, 3600.0, 700.0) - s.pose.position;
        goal.direction = Normalize(to);
        goal.maxLoad = 2.5;
        stage_ = "PATROL";
    } else {
        const Aircraft& target = simulation.AllAircraft()[static_cast<size_t>(id)];
        const Vec3d offset = target.Position() - s.pose.position;
        const double distance = Length(offset);
        const double closing = -Dot(target.Velocity() - s.velocity, Normalize(offset));
        if (distance < 110.0 || (closing > 60.0 && distance / closing < 1.1)) {
            extendUntil_ = std::max(extendUntil_, time_ + 1.0);
            turnSide_ = Dot(offset, s.pose.orientation.Right()) > 0.0 ? -1.0 : 1.0;
        }
        if (time_ < extendUntil_) {
            stage_ = "AVOID COLLISION";
            const Vec3d heading = Flat(s.velocity), right{-heading.z, 0.0, heading.x};
            goal.direction = Normalize(heading + right * (0.7 * turnSide_) + Vec3d{0, 0.35, 0});
        } else if (distance < 900.0) {
            stage_ = "ATTACK";
            Vec3d lead;
            double flightTime = 0.0;
            SolveLead(s.pose.position, s.velocity, target.Position(), target.Velocity(), lead, flightTime);
            if (random_.Chance(0.012f)) wanderTarget_ = {random_.Gaussian() * options_.wobble, random_.Gaussian() * options_.wobble};
            wander_ = wander_ + (wanderTarget_ - wander_) * 0.02;
            const Vec3d aim = Normalize(lead + s.pose.orientation.Right() * wander_.x + s.pose.orientation.Up() * wander_.y);
            if (time_ - lastAim_ > 0.1) leadRate_ = {};
            else leadRate_ += ((lead - lastLead_) / kTick - leadRate_) * Damp(4.0, kTick);
            lastLead_ = lead;
            lastAim_ = time_;
            goal.gain = 2.8;
            goal.direction = Normalize(aim + leadRate_ * (0.9 / goal.gain));
            goal.pointNose = true;
            const double error = std::acos(Clamp(Dot(lead, s.pose.orientation.Forward()), -1.0, 1.0));
            const double size = target.spec->span * 0.38 / std::max(distance, 40.0);
            if (distance < options_.fireRange && error < options_.aimTolerance + size * 0.5) keys.Set(Key::Fire);
            const bool heavy = target.spec->type == AircraftType::Manta;
            if (heavy && distance < 300.0 && distance > 120.0 && error < 0.03 && player.RocketsLeft() > 0 && time_ - lastRocket_ > 1.2) {
                keys.Set(Key::FireRocket);
                lastRocket_ = time_;
            }
            // Match the speed of the target instead of overshooting.
            const double wanted = Length(target.Velocity()) + Clamp((distance - 210.0) * 0.12, -12.0, 45.0);
            keys.Set(Key::ThrottleUp, false);
            HoldThrottle(simulation, keys, Clamp(0.62 + (wanted - s.airspeed) * 0.05, 0.05, 1.0));
        } else {
            stage_ = "CLOSE IN";
            const double time = Clamp(distance / 200.0, 0.0, 7.0);
            const Vec3d course = Normalize(target.Velocity());
            goal.direction = Normalize(offset + target.Velocity() * time * 0.8 - course * Clamp(distance * 0.25, 0.0, 400.0));
        }
        if (s.airspeed < KmhToMs(215)) goal.maxLoad = std::min(goal.maxLoad, 2.2);
    }
    // Break into an attacker who has settled behind, as any player would after seeing tracers.
    for (const Aircraft& enemy : simulation.AllAircraft()) {
        if (enemy.id == kPlayer || !enemy.Alive() || time_ < restUntil_) continue;
        const Vec3d offset = enemy.Position() - s.pose.position;
        const double distance = Length(offset);
        const Vec3d direction = offset / std::max(distance, 1.0);
        const bool behind = distance < 560.0 && Dot(direction, s.pose.orientation.Forward()) < 0.1;
        if (behind && Dot(enemy.flight.pose.orientation.Forward(), direction) < -std::cos(Radians(9.0))) {
            breakUntil_ = time_ + 2.6;
            restUntil_ = time_ + 5.0;
            turnSide_ = Dot(offset, s.pose.orientation.Right()) > 0.0 ? 1.0 : -1.0;
        }
    }
    if (time_ < breakUntil_) {
        stage_ = "DEFEND";
        const Vec3d heading = Flat(s.velocity), right{-heading.z, 0.0, heading.x};
        goal = {};
        goal.direction = Normalize(right * turnSide_ + heading * 0.1 + Vec3d{0, s.pose.position.y > 700.0 ? -0.15 : 0.06, 0});
        goal.maxLoad = s.airspeed < KmhToMs(240) ? 2.4 : 5.4;
        goal.gain = 2.6;
        keys.Set(Key::Fire, false);
        keys.Set(Key::ThrottleDown, false);
        HoldThrottle(simulation, keys, 1.0);
    }
    SteeringGoal escape;
    if (AvoidGround(simulation, escape)) {
        stage_ = "AVOID GROUND";
        goal = escape;
        keys.Set(Key::Fire, false);
    }
    SteerWithKeys(simulation, keys, goal);
}

void TestPilot::Land(const Simulation& simulation, PilotKeys& keys) {
    const Aircraft& player = simulation.Player();
    const FlightState& s = player.flight;
    const Vec3d p = s.pose.position;
    const double north = -p.z, east = p.x, speed = MsToKmh(s.indicatedAirspeed);
    flaring_ = false;
    if (s.onGround) {
        stage_ = "ROLL OUT";
        keys.Set(Key::ThrottleDown);
        if (s.wheel[2].contact || speed < 110.0) keys.Set(Key::Brakes);
        // The held track keeps the aircraft straight. The rudder is only tapped when it would leave the runway.
        const double drift = east + s.velocity.x * 3.0;
        if (std::abs(drift) > 9.0 && simulation.Tick() % 60 < 30) keys.Set(drift < 0.0 ? Key::YawRight : Key::YawLeft);
        return;
    }
    static const Vec3d kLegs[] = {FromEna(2300.0, 1500.0, 420.0), FromEna(2300.0, -2600.0, 380.0), FromEna(1500.0, -4300.0, 330.0)};
    SteeringGoal goal;
    goal.maxLoad = 2.4;
    goal.gain = 1.1;
    if (leg_ < 3) {
        stage_ = "CIRCUIT";
        const Vec3d to = kLegs[leg_] - p;
        if (std::sqrt(to.x * to.x + to.z * to.z) < 520.0) ++leg_;
        goal.direction = Normalize(Flat(to) + Vec3d{0, Clamp(to.y * 0.0035, -0.16, 0.14), 0});
        HoldThrottle(simulation, keys, Clamp(0.45 + (260.0 - speed) * 0.02, 0.0, 1.0));
    } else {
        stage_ = "FINAL APPROACH";
        const double toThreshold = -geo::kRunwayHalfLength - north;
        if (toThreshold < 2600.0 && !player.controls.gearDown) Press(keys, Key::ToggleGear, 1.0);
        if (player.controls.flaps != FlapSetting::Landing && speed < 260.0) Press(keys, Key::CycleFlaps, 1.0);
        const double glide = geo::kRunwayAltitude + 4.0 + std::max(toThreshold, -60.0) * std::tan(Radians(3.1));
        const double wantedSpeed = toThreshold > 1500.0 ? 200.0 : 172.0;
        double throttle = 0.36 + (wantedSpeed - speed) * 0.018 + (glide - p.y) * 0.01;
        const double height = s.heightAboveGround;
        const double track = Clamp(-east * 0.0045 - s.velocity.x * 0.018, -0.5, 0.5);
        double slope = Clamp((glide - p.y) * 0.010 - 0.054, -0.14, 0.05);
        if (height < 14.0 && north > -geo::kRunwayHalfLength - 150.0) {
            stage_ = "FLARE";
            throttle = 0.0;
            const double sink = Clamp((height - 1.75) * 0.21, 0.35, 2.0);
            slope = -sink / std::max(s.groundSpeed, 25.0);
            flaring_ = true;
            flareSink_ = sink;
        }
        goal.direction = Normalize(Vec3d{track, slope, -1.0});
        goal.maxLoad = 1.9;
        goal.gain = height < 11.0 ? 2.0 : 1.5;
        HoldThrottle(simulation, keys, Clamp(throttle, 0.0, 1.0));
    }
    SteeringGoal escape;
    if (leg_ < 3 && AvoidGround(simulation, escape)) goal = escape;
    SteerWithKeys(simulation, keys, goal);
}

PilotKeys TestPilot::Update(const Simulation& simulation) {
    time_ = simulation.Time();
    PilotKeys keys;
    const Mission& mission = simulation.MissionState();
    if (mission.Phase() == MissionPhase::Ready) {
        if (time_ > options_.startDelay) keys.Set(Key::Start);
        return keys;
    }
    if (!simulation.Player().Alive() || mission.Finished()) return keys;
    if (mission.Phase() == MissionPhase::ReturnToBase && options_.returnHome) Land(simulation, keys);
    else if (mission.Phase() == MissionPhase::TakeOff || !options_.fight) Depart(simulation, keys);
    else Engage(simulation, keys);
    return keys;
}

MissionRun FlyMission(Simulation& simulation, TestPilot& pilot, InputRecording* recording, double limitSeconds, bool verbose) {
    MissionRun run;
    bool released = false;
    const char* stage = "";
    MissionPhase phase = MissionPhase::Ready;
    while (simulation.Time() < limitSeconds) {
        const PilotKeys keys = pilot.Update(simulation);
        if (recording) recording->Record(simulation.Tick(), keys);
        simulation.Step(keys);
        const Mission& mission = simulation.MissionState();
        if (!released && mission.Running()) {
            released = true;
            run.brakeRelease = simulation.Time();
        }
        if (run.interceptTime == 0.0 && mission.Phase() == MissionPhase::Intercept) run.interceptTime = mission.Time();
        if (run.clearTime == 0.0 && mission.Phase() == MissionPhase::ReturnToBase) run.clearTime = mission.Time();
        for (const SimEvent& e : simulation.Weapons().events) {
            if (e.type == EventType::Muzzle && run.firstContact < 0.0) run.firstContact = simulation.Time() - run.brakeRelease;
            if (verbose && (e.type == EventType::Destroyed || e.type == EventType::SectionLost || e.type == EventType::Breakup || e.type == EventType::EngineOut)) {
                std::printf("  %6.1f s  event %d aircraft %d part %s\n", simulation.Time(), static_cast<int>(e.type), e.aircraft, PartName(e.part).data());
            }
        }
        simulation.Weapons().events.clear();
        if (verbose && (stage != pilot.StageName() || phase != mission.Phase())) {
            stage = pilot.StageName();
            phase = mission.Phase();
            const FlightState& s = simulation.Player().flight;
            std::printf("  %6.1f s  %-22s %-18s E %6.0f N %6.0f alt %5.0f  %4.0f km/h\n", simulation.Time(), MissionPhaseName(phase), stage, s.pose.position.x,
                        -s.pose.position.z, s.pose.position.y, MsToKmh(s.airspeed));
        }
        if (mission.Finished()) break;
    }
    const Mission& mission = simulation.MissionState();
    run.complete = mission.Phase() == MissionPhase::Complete;
    run.failure = mission.Failure();
    run.duration = mission.Time();
    run.score = mission.Score();
    run.ticks = simulation.Tick();
    run.digest = simulation.Digest();
    return run;
}

}  // namespace bw
