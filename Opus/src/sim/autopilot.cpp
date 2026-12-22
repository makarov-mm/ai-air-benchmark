#include "sim/autopilot.h"

namespace bw {

double Autopilot::HoldAlpha(const FlightState& s, double alpha, double pitchRate, double dt) {
    const double error = alpha - s.alpha;
    alphaIntegral_ = Clamp(alphaIntegral_ + error * 1.4 * dt, -0.4, 0.4);
    const double slow = 1.0 - SmoothStep(700.0, 1900.0, s.dynamicPressure);
    return Clamp((alpha - Radians(1.0)) / Radians(16.0) + Lerp(2.2, 1.4, slow) * error + alphaIntegral_ - 0.65 * (s.omega.x - pitchRate), -1.0, 1.0);
}

SteeringSolution SolveSteering(const AircraftSpec& spec, const FlightState& s, const SteeringGoal& goal) {
    SteeringSolution r;
    const Quatd& q = s.pose.orientation;
    const double speed = std::max(Length(s.velocity), 20.0);
    r.path = Normalize(s.velocity, q.Forward());
    const Vec3d reference = goal.pointNose ? q.Forward() : r.path;
    const Vec3d wanted = Normalize(goal.direction, r.path);
    const Vec3d support = Vec3d{0, 1, 0} - r.path * r.path.y;
    const double carrying = Length(support);

    Vec3d lift;
    if (std::hypot(reference.x, reference.z) > 0.5 && carrying > 0.5 && std::hypot(wanted.x, wanted.z) > 0.3) {
        // Turning and climbing are separate channels, so a wide turn does not end in a dive.
        const Vec3d vertical = support / carrying;
        const double heading = HeadingOf(r.path);
        const Vec3d right{std::cos(heading), 0.0, std::sin(heading)};
        const double climb = std::asin(Clamp(wanted.y, -1.0, 1.0)) - std::asin(Clamp(reference.y, -1.0, 1.0));
        const double turn = WrapAngle(HeadingOf(wanted) - HeadingOf(reference)) * std::hypot(reference.x, reference.z);
        double pull = kGravity * carrying + speed * Clamp(goal.gain * climb, -1.2, 1.2);
        // Small corrections downward are flown by unloading the wing instead of rolling inverted, in a turn even less.
        const double unload = Lerp(0.30, 0.75, SmoothStep(Radians(10.0), Radians(45.0), std::abs(turn)));
        pull = std::max(pull, kGravity * Lerp(unload, -12.0, SmoothStep(Radians(16.0), Radians(32.0), -climb)));
        lift = vertical * pull + right * (speed * Clamp(goal.gain * turn, -1.2, 1.2));
    } else {
        // Close to the vertical the nose follows the shortest arc.
        const double angle = std::acos(Clamp(Dot(reference, wanted), -1.0, 1.0));
        Vec3d toward = wanted - reference * Dot(wanted, reference);
        toward = LengthSq(toward) > 1e-10 ? Normalize(toward) : q.Up();
        lift = toward * (speed * std::min(goal.gain * angle, 1.2)) + support * kGravity;
    }
    lift -= r.path * Dot(lift, r.path);
    // When the wing cannot deliver everything, holding height comes before turning.
    const double available = std::max(AvailableLoadFactor(spec, s) * 0.93, 0.3);
    const double limit = std::min(goal.maxLoad, available) * kGravity;
    if (Length(lift) > limit && carrying > 0.2) {
        const Vec3d vertical = support / carrying;
        const double pull = Dot(lift, vertical);
        const Vec3d turn = lift - vertical * pull;
        if (pull > 0.0) {
            const double kept = std::min(pull, limit * 0.96);
            lift = vertical * kept + Normalize(turn) * std::sqrt(std::max(limit * limit - kept * kept, 0.0));
        }
    }
    r.load = std::min({Length(lift) / kGravity, goal.maxLoad, available});
    const Vec3d liftDirection = Normalize(lift, q.Up());
    r.up = q.Up();
    r.up = Normalize(r.up - r.path * Dot(r.up, r.path), Vec3d{0, 1, 0});
    r.bankError = std::atan2(Dot(Cross(r.up, liftDirection), r.path), Dot(r.up, liftDirection));
    r.supportUp = support.y * std::max(r.up.y, -1.0);
    return r;
}

FlightControls Autopilot::Steer(const AircraftSpec& spec, const FlightState& s, const SteeringGoal& goal, double dt) {
    FlightControls c;
    c.gearDown = false;
    c.flaps = FlapSetting::Up;
    const Quatd& q = s.pose.orientation;
    const double speed = std::max(Length(s.velocity), 20.0);
    const SteeringSolution solution = SolveSteering(spec, s, goal);
    const double bankError = solution.bankError, load = solution.load;

    // Roll the lift vector into the demanded plane.
    double span = 0.0, damping = 0.0;
    for (const LiftPanel& panel : spec.panels) {
        if (panel.kind == LiftPanel::Kind::WingOuter) span += panel.area * std::abs(panel.position.x);
        if (panel.kind == LiftPanel::Kind::WingOuter || panel.kind == LiftPanel::Kind::WingInner) damping += panel.area * Square(panel.position.x);
    }
    const double fullRate = std::max(spec.aileronPower * std::min(1.0, Square(spec.rollLimitSpeed / speed)) * speed * span / damping, 0.2);
    const double rollCommand = Clamp(bankError * 3.2, -fullRate * 0.95, fullRate * 0.95);
    c.roll = Clamp(rollCommand / fullRate + 0.35 * (rollCommand + s.omega.z) / fullRate, -1.0, 1.0);

    // Pull with the elevator once the lift vector points roughly the right way.
    const double aligned = std::abs(bankError) < Radians(100.0) ? std::max(std::cos(bankError), 0.0) : 0.0;
    const double commanded = std::max(load * (0.25 + 0.75 * aligned) * (aligned > 0.0 ? 1.0 : 0.35), 0.15);
    const double alphaWanted = AngleForLift(spec, s, commanded * spec.mass * kGravity);
    const double pitchRate = kGravity * (commanded - solution.supportUp) / speed;
    c.pitch = HoldAlpha(s, alphaWanted, pitchRate, dt);

    const double yawRate = -s.omega.y;
    const double coordinated = kGravity / speed * Clamp(q.Right().y * -1.0, -1.0, 1.0);
    c.yaw = Clamp(3.0 * s.beta + 0.8 * (coordinated - yawRate), -1.0, 1.0);

    if (goal.fixedThrottle >= 0.0) {
        throttle_ = goal.fixedThrottle;
    } else {
        const double error = goal.speed - s.airspeed;
        throttle_ = Approach(throttle_, Clamp(0.55 + error * 0.09 + solution.path.y * 1.6, 0.0, 1.0), 0.8 * dt);
    }
    c.throttle = throttle_;
    return c;
}

}  // namespace bw
