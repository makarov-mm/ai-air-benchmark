#include "sim/flight.h"

#include "world/geography.h"
#include "world/terrain.h"

namespace bw {
namespace {

constexpr double kSeaLevelDensity = 1.225;

/// Extra airspeed behind the propeller disk from momentum theory.
double SlipstreamSpeed(double thrust, double speed, double density, double diameter) {
    if (thrust <= 0.0) return 0.0;
    const double disk = kPi * Square(diameter * 0.5);
    return std::sqrt(speed * speed + 2.0 * thrust / (density * disk)) - speed;
}

struct ForceAccumulator {
    Vec3d force;    // Body space
    Vec3d torque;   // Body space
    void Add(const Vec3d& f, const Vec3d& at) {
        force += f;
        torque += Cross(at, f);
    }
};

double WingHealthLift(const AirframeHealth& health, Part part) {
    return health.Lost(part) ? 0.0 : 0.50 + 0.50 * Saturate(health.Of(part));
}

void StepActuators(const AircraftSpec& spec, FlightState& s, const FlightControls& c, double dt) {
    const double speed = std::max(s.airspeed, 1.0);
    const double rollLimit = std::min(1.0, Square(spec.rollLimitSpeed / speed));
    const double pitchLimit = std::min(1.0, Square(spec.pitchLimitSpeed / speed));
    s.aileron = Approach(s.aileron, Clamp(c.roll, -1.0, 1.0) * rollLimit, 5.5 * dt);
    s.elevator = Approach(s.elevator, Clamp(c.pitch, -1.0, 1.0) * pitchLimit, 5.0 * dt);
    s.rudder = Approach(s.rudder, Clamp(c.yaw, -1.0, 1.0) * std::min(1.0, Square(KmhToMs(420) / speed)), 4.5 * dt);
    s.flap = Approach(s.flap, FlapTravel(c.flaps), dt / spec.flapTime);
    // Weight on wheels blocks the retraction.
    const bool down = c.gearDown || s.mainWheelsOnGround;
    s.gear = Approach(s.gear, down ? 1.0 : 0.0, dt / spec.gearTime);
    s.throttle = Clamp(c.throttle, 0.0, 1.0);
}

void StepEngines(const AircraftSpec& spec, FlightState& s, double density, double forwardSpeed, double time, double dt,
                 ForceAccumulator& sum) {
    for (int i = 0; i < spec.engines; ++i) {
        EngineState& e = s.engine[static_cast<size_t>(i)];
        const Part part = i == 0 ? Part::EngineLeft : Part::EngineRight;
        const Part mount = spec.engines == 2 ? (i == 0 ? Part::WingLeft : Part::WingRight) : Part::Fuselage;
        const bool gone = s.health.Lost(part) || (spec.engines == 2 && s.health.Lost(mount));
        e.health = gone ? 0.0 : s.health.Of(part);
        const double factor = EnginePowerFactor(e.health, time + i * 3.7);
        const double speed = std::max(forwardSpeed, 0.0);
        const double windmill = std::min(spec.maxRpm * 0.55, speed * 11.0);
        const double target = factor > 0.0 ? Lerp(spec.idleRpm, spec.maxRpm, std::pow(s.throttle, 0.72)) * (0.72 + 0.28 * factor) : windmill;
        const double rate = target > e.rpm ? 1.9 : 0.9;
        e.rpm += (target - e.rpm) * Damp(factor > 0.0 ? rate : 0.45, dt);
        const double turning = Saturate((e.rpm - spec.idleRpm) / (spec.maxRpm - spec.idleRpm));
        const double altitude = Clamp(density / AirDensity(2800.0), 0.0, 1.0);
        e.power = factor > 0.0 ? spec.maxPower * factor * altitude * std::pow(turning, 1.35) : 0.0;
        const double reference = std::pow(std::pow(speed, 4.0) + std::pow(spec.propReferenceSpeed, 4.0), 0.25);
        const double pull = e.power * spec.propEfficiency / reference;
        const double idlePull = factor > 0.0 ? 260.0 * Saturate(1.0 - speed / 45.0) : 0.0;
        const double disk = kPi * Square(spec.propDiameter * 0.5);
        const double drag = 0.5 * density * speed * speed * disk * (factor > 0.0 ? 0.040 * (1.0 - turning) : 0.052);
        e.thrust = gone ? 0.0 : pull + idlePull - drag;
        e.propAngle = std::fmod(e.propAngle + e.rpm * (2.0 * kPi / 60.0) * dt, 2.0 * kPi);
        if (gone) continue;
        sum.Add({0, 0, -e.thrust}, spec.propeller[static_cast<size_t>(i)]);
        // The airframe reacts against the propeller torque by rolling to the left.
        const double angular = std::max(e.rpm, 400.0) * (2.0 * kPi / 60.0) * 0.48;
        sum.torque.z += e.power / angular * spec.torqueFactor;
    }
}

void StepPanels(const AircraftSpec& spec, FlightState& s, const Vec3d& airVelocity, double density, double time, ForceAccumulator& sum) {
    const double speed = Length(airVelocity);
    double slip = 0.0;
    for (int i = 0; i < spec.engines; ++i) {
        slip += SlipstreamSpeed(s.engine[static_cast<size_t>(i)].thrust, speed, density, spec.propDiameter) / spec.engines;
    }
    const double flapLift = s.flap <= 0.36 ? spec.takeoffFlapLift * s.flap / 0.36
                                           : Lerp(spec.takeoffFlapLift, spec.landingFlapLift, (s.flap - 0.36) / 0.64);
    const double height = std::max(s.heightAboveGround, 0.5) / spec.span;
    const double groundEffect = Square(16.0 * height) / (1.0 + Square(16.0 * height));

    // A riddled tail keeps most of its stability but loses control authority.
    const double tail = Saturate(s.health.Of(Part::Tail));
    const double tailLift = 0.82 + 0.18 * tail, tailAuthority = 0.55 + 0.45 * tail;

    double liftSum = 0.0, areaSum = 0.0, separated = 0.0;
    for (const LiftPanel& panel : spec.panels) {
        if (s.health.Lost(panel.part)) continue;
        const bool wing = panel.kind == LiftPanel::Kind::WingInner || panel.kind == LiftPanel::Kind::WingOuter;
        const double side = panel.position.x < 0.0 ? -1.0 : 1.0;
        Vec3d v = airVelocity + Cross(s.omega, panel.position);
        double wash = 0.0;
        if (panel.kind == LiftPanel::Kind::WingInner) wash = slip * (spec.engines == 2 ? 0.35 : 0.22);
        if (!wing) wash = slip * (spec.engines == 2 ? 0.45 : 0.78);
        v.z -= wash;
        const double length = Length(v);
        if (length < 0.5) continue;

        const Vec3d forward{0, 0, -1};
        const Vec3d normal = Cross(panel.spanAxis, forward);
        const double u = Dot(v, forward), w = Dot(v, normal);
        double alpha = std::atan2(-w, std::max(u, 0.01 * length)) + panel.incidence;
        if (u < 0.0) alpha = std::atan2(-w, u);

        const AirfoilCurve* curve = &spec.wing;
        double extraLift = 0.0, stallShift = 0.0, health = 1.0;
        if (wing) {
            health = WingHealthLift(s.health, panel.part);
            if (panel.kind == LiftPanel::Kind::WingInner) {
                extraLift = flapLift;
            } else {
                const double stalled = SmoothStep(Radians(13.0), Radians(20.0), std::abs(alpha));
                alpha += -side * s.aileron * spec.aileronPower * (1.0 - 0.72 * stalled) * health;
            }
            // Rigging tolerances let the left wing let go slightly earlier.
            stallShift += side < 0.0 ? -Radians(0.5) : Radians(0.1);
        } else if (panel.kind == LiftPanel::Kind::Horizontal) {
            curve = &spec.horizontal;
            health = tailLift;
            const double wingLift = areaSum > 0.0 ? liftSum / areaSum : 0.0;
            alpha -= spec.downwash * wingLift / spec.wing.slope * (0.35 + 0.65 * groundEffect);
            const double lowSpeed = 1.0 + 0.70 * (1.0 - SmoothStep(700.0, 1900.0, s.dynamicPressure));
            const double wake = 1.0 - 0.25 * s.separation;
            alpha -= s.elevator * spec.elevatorPower * lowSpeed * wake * tailAuthority;
        } else {
            curve = &spec.vertical;
            health = tailLift;
            alpha += s.rudder * spec.rudderPower * tailAuthority;
        }

        PanelCoefficients c = EvaluateCurve(*curve, alpha, extraLift, stallShift);
        if (wing) {
            // Induced drag is reduced close to the ground.
            c.drag += curve->induced * Square(c.lift) * (0.25 + 0.75 * groundEffect) * (1.0 - c.separation);
            c.lift *= health * (1.0 + 0.05 * (1.0 - groundEffect));
            c.drag += 0.035 * (1.0 - health);
            liftSum += c.lift * panel.area;
            areaSum += panel.area;
            separated += c.separation * panel.area;
        } else {
            c.drag += 0.009 + curve->induced * Square(c.lift);
            c.lift *= health;
        }
        const double q = 0.5 * density * length * length;
        const Vec3d dragDirection = v * (-1.0 / length);
        const Vec3d liftDirection = Normalize(Cross(dragDirection, panel.spanAxis));
        Vec3d at = panel.position;
        if (wing) at.z += spec.meanChord * 0.10 * c.separation;  // The center of pressure moves aft in the stall.
        sum.Add((liftDirection * c.lift + dragDirection * c.drag) * (q * panel.area), at);
        // Lowered flaps load the rear of the wing and push the nose down.
        if (extraLift > 0.0) sum.torque.x -= 0.31 * extraLift * q * panel.area * spec.meanChord * (1.0 - c.separation) * health;
    }
    s.separation = areaSum > 0.0 ? separated / spec.wingArea : 1.0;
    if (s.separation > 0.03) {
        // Separated flow shakes the airframe.
        const double strength = std::min(s.separation, 0.6) * s.dynamicPressure * spec.wingArea;
        sum.torque.x += strength * 0.030 * std::sin(time * 71.0) * std::sin(time * 13.0);
        sum.torque.z += strength * 0.055 * std::sin(time * 53.0 + 1.0) * std::sin(time * 17.0);
        sum.force.y += strength * 0.05 * std::sin(time * 64.0);
    }
}

void StepAirframeDrag(const AircraftSpec& spec, FlightState& s, const Vec3d& airVelocity, ForceAccumulator& sum) {
    const double speed = Length(airVelocity);
    if (speed < 0.1) return;
    const double q = s.dynamicPressure;
    double cd = spec.parasiteDrag + spec.gearDrag * s.gear;
    cd += s.flap <= 0.36 ? spec.takeoffFlapDrag * s.flap / 0.36
                         : Lerp(spec.takeoffFlapDrag, spec.landingFlapDrag, (s.flap - 0.36) / 0.64);
    for (const Part p : {Part::WingLeft, Part::WingRight, Part::Tail}) {
        if (s.health.Lost(p)) cd += 0.035;
    }
    cd += 0.012 * (1.0 - Saturate(s.health.Of(Part::Fuselage)));
    const double sideways = Square(s.beta) * 0.55 + Square(std::sin(s.alpha)) * 0.12;
    sum.force += airVelocity * (-(cd + sideways) * q * spec.wingArea / speed);
    sum.force.x -= spec.fuselageSideForce * std::sin(s.beta) * q * spec.wingArea;
    sum.torque.y += spec.fuselageYaw * std::sin(s.beta) * q * spec.wingArea * spec.span * 0.5;
    const double damping = q / speed * spec.wingArea;
    sum.torque.x -= s.omega.x * damping * Square(spec.meanChord) * spec.pitchDamping;
    sum.torque.y -= s.omega.y * damping * Square(spec.span) * spec.yawDamping;
    // Rotational drag of the fuselage keeps tumbling wrecks bounded.
    const double spinDamping = 0.5 * kSeaLevelDensity * spec.wingArea * spec.length * 0.12 * (10.0 + speed * 0.12);
    sum.torque -= s.omega * (spinDamping * Length(s.omega));
}

void StepWheels(const AircraftSpec& spec, FlightState& s, const FlightControls& c, const Terrain& terrain, double dt, ForceAccumulator& sum) {
    s.mainWheelsOnGround = false;
    const Quatd& q = s.pose.orientation;
    for (int i = 0; i < 3; ++i) {
        const WheelSpec& w = spec.wheels[static_cast<size_t>(i)];
        WheelState& state = s.wheel[static_cast<size_t>(i)];
        const Part mount = i == 2 ? Part::Tail : (i == 0 ? Part::WingLeft : Part::WingRight);
        const bool extended = s.gear > 0.985 && !s.health.Lost(mount);
        const Vec3d axle = s.pose.ToWorld(w.axle);
        const double ground = terrain.Height(axle.x, axle.z);
        const Vec3d up = q.Up();
        const double penetration = extended && ground > 0.0 && up.y > 0.35 ? (ground + w.radius - axle.y) / up.y : 0.0;
        if (penetration <= 0.0) {
            state.contact = false;
            state.compression = Approach(state.compression, 0.0, dt * 1.2);
            state.load = 0.0;
            state.slip = 0.0;
            state.bristle = {};
            state.spinRate *= 1.0 - 0.35 * dt;
            state.spin = std::fmod(state.spin + state.spinRate * dt, 2.0 * kPi);
            continue;
        }
        state.contact = true;
        if (i < 2) s.mainWheelsOnGround = true;
        const Vec3d normal = terrain.Normal(axle.x, axle.z);
        const Vec3d contactPoint = axle - up * (w.radius - std::min(penetration, w.travel + 0.12));
        const Vec3d arm = q.InverseRotate(contactPoint - s.pose.position);
        const Vec3d velocity = s.velocity + q.Rotate(Cross(s.omega, arm));
        const double closing = -Dot(velocity, normal);
        const double compression = std::min(penetration, w.travel + 0.15);
        double load = w.stiffness * compression + w.damping * closing * (closing > 0.0 ? 1.15 : 2.0);
        if (penetration > w.travel) load += w.stiffness * 5.0 * (penetration - w.travel);  // Bump stop
        load = Clamp(load, 0.0, spec.mass * kGravity * 7.0);
        state.compression = std::min(compression, w.travel);
        state.load = load;

        Vec3d forward = q.Forward();
        if (w.steered) {
            const double authority = SmoothStep(38.0, 6.0, s.groundSpeed);
            forward = q.Rotate(Quatd::AxisAngle({0, 1, 0}, s.rudder * Radians(4.0 + 26.0 * authority)).Rotate({0, 0, -1}));
        }
        forward = Normalize(forward - normal * Dot(forward, normal));
        const Vec3d side = Cross(forward, normal);
        const double rolling = Dot(velocity, forward), sliding = Dot(velocity, side);

        // Bristle tire model: elastic below the grip limit, sliding friction above it.
        const double grip = w.lateralGrip * load;
        // The pedals release the outer brake, which keeps the aircraft straight on the rollout.
        const double pedal = i == 0 ? Saturate(c.yaw) : Saturate(-c.yaw);
        const double braking = (c.brakes && w.braked ? 0.38 * (1.0 - 0.9 * pedal) : 0.0) * load;
        const double tireStiffness = 60e3, tireDamping = 5.5e3, relaxation = 0.42;
        state.bristle.y += (sliding - std::abs(rolling) / relaxation * state.bristle.y) * dt;
        double lateral = -(tireStiffness * state.bristle.y + tireDamping * sliding * std::min(1.0, 3.0 / (1.0 + std::abs(rolling))));
        const double limit = std::sqrt(std::max(grip * grip - braking * braking * 0.5, 0.0));
        if (std::abs(lateral) > limit) {
            lateral = Clamp(lateral, -limit, limit);
            state.bristle.y = Clamp(state.bristle.y, -limit / tireStiffness, limit / tireStiffness);
        }
        double longitudinal = 0.0;
        if (braking > 0.0) {
            state.bristle.x += rolling * dt;
            longitudinal = -(tireStiffness * state.bristle.x + tireDamping * 2.0 * rolling);
            if (std::abs(longitudinal) > braking) {
                longitudinal = Clamp(longitudinal, -braking, braking);
                state.bristle.x = Clamp(state.bristle.x, -braking / tireStiffness, braking / tireStiffness);
            }
        } else {
            state.bristle.x = 0.0;
        }
        const double resistance = (0.021 + 0.00012 * std::abs(rolling)) * load;
        longitudinal -= resistance * Clamp(rolling / 0.35, -1.0, 1.0);

        sum.Add(q.InverseRotate(normal * load + forward * longitudinal), arm);
        // The legs of the main gear twist under side load, which moves the effective contact point close to the center of
        // mass. Without this effect every touchdown with drift would end in a ground loop.
        sum.Add(q.InverseRotate(side * lateral), w.steered ? arm : Vec3d{arm.x, arm.y, arm.z * 0.25});

        // The tire spins up quickly after touchdown and slips until it matches the ground speed.
        const double freeRate = rolling / w.radius;
        const double target = c.brakes && w.braked && braking >= std::abs(longitudinal) * 0.98 && std::abs(rolling) > 2.0 ? freeRate * 0.7 : freeRate;
        const double before = state.spinRate;
        state.spinRate += (target - state.spinRate) * Damp(14.0, dt);
        state.slip = std::abs(before * w.radius - rolling) + std::abs(sliding) * 0.6;
        state.spin = std::fmod(state.spin + state.spinRate * dt, 2.0 * kPi);
    }
}

void StepBodyContacts(const AircraftSpec& spec, FlightState& s, const Terrain& terrain, double dt, ForceAccumulator& sum) {
    s.contact = {};
    const Quatd& q = s.pose.orientation;
    if (s.heightAboveGround > spec.boundingRadius + Length(s.velocity) * dt + 1.0) return;
    for (const ContactPoint& point : spec.contacts) {
        if (s.health.Lost(point.part)) continue;
        const Vec3d at = s.pose.ToWorld(point.position);
        const double ground = terrain.Height(at.x, at.z);
        const double depth = std::max(ground, 0.0) - at.y;
        if (depth <= 0.0) continue;
        const bool water = ground <= 0.0;
        const Vec3d normal = water ? Vec3d{0, 1, 0} : terrain.Normal(at.x, at.z);
        const Vec3d velocity = s.velocity + q.Rotate(Cross(s.omega, point.position));
        const double closing = -Dot(velocity, normal);
        const Vec3d tangent = velocity + normal * closing;
        const double slide = Length(tangent);
        if (!s.contact.active || closing > s.contact.normalSpeed) {
            s.contact = {true, water, point.part, closing, slide, at, normal};
        }
        double load, friction;
        if (water) {
            load = std::min(depth, 1.5) * 26e3 + std::max(closing, 0.0) * 9e3;
            friction = std::min(depth, 1.0) * 700.0 * slide;
        } else {
            load = std::min(depth, 0.6) * 260e3 + closing * (closing > 0.0 ? 16e3 : 3e3);
            friction = 0.46;
        }
        load = Clamp(load, 0.0, spec.mass * 90.0);
        if (!water) friction *= load * std::min(slide / 0.5, 1.0);
        Vec3d force = normal * load;
        if (slide > 1e-4) force -= tangent * (std::min(friction, spec.mass * 0.45 * slide / dt / static_cast<double>(spec.contacts.size())) / slide);
        sum.Add(q.InverseRotate(force), point.position);
    }
}

}  // namespace

double AirDensity(double altitude) {
    return kSeaLevelDensity * std::pow(std::max(1.0 - 2.25577e-5 * std::max(altitude, 0.0), 0.05), 4.2559);
}

PanelCoefficients EvaluateCurve(const AirfoilCurve& curve, double alpha, double extraLift, double stallShift) {
    const double lift = curve.zeroLift + extraLift + curve.slope * alpha;
    const double limit = alpha >= 0.0 ? curve.stallAngle + stallShift : curve.stallAngle * 0.88;
    const double separation = SmoothStep(limit - curve.stallWidth, limit + curve.stallWidth, std::abs(alpha));
    const double plate = 1.08 * std::sin(2.0 * alpha) + 0.35 * extraLift * std::cos(alpha);
    PanelCoefficients c;
    c.separation = separation;
    c.lift = Lerp(lift, plate, separation);
    c.drag = separation * (0.03 + 1.75 * Square(std::sin(alpha)));
    return c;
}

double EnginePowerFactor(double integrity, double time) {
    if (integrity <= 0.0) return 0.0;
    if (integrity >= 0.60) return 1.0;
    if (integrity >= 0.25) return Lerp(0.55, 1.0, (integrity - 0.25) / 0.35);
    const double rough = 0.5 + 0.5 * std::sin(time * 9.0) * std::sin(time * 23.0 + 1.3) * std::sin(time * 3.1);
    return Lerp(0.22, 0.55, integrity / 0.25) * (0.72 + 0.28 * rough);
}

void StepFlight(const AircraftSpec& spec, FlightState& s, const FlightControls& controls, const Terrain& terrain, double time, double dt) {
    StepActuators(spec, s, controls, dt);

    const Quatd& q = s.pose.orientation;
    const double density = AirDensity(s.pose.position.y);
    const Vec3d airVelocity = q.InverseRotate(s.velocity - geo::kWind);
    s.airspeed = Length(airVelocity);
    s.dynamicPressure = 0.5 * density * s.airspeed * s.airspeed;
    s.indicatedAirspeed = s.airspeed * std::sqrt(density / kSeaLevelDensity);
    s.groundSpeed = std::sqrt(Square(s.velocity.x) + Square(s.velocity.z));
    if (s.airspeed > 1.0) {
        s.alpha = std::atan2(-airVelocity.y, -airVelocity.z);
        s.beta = std::asin(Clamp(airVelocity.x / s.airspeed, -1.0, 1.0));
    } else {
        s.alpha = s.beta = 0.0;
    }
    s.heightAboveGround = s.pose.position.y - terrain.SurfaceHeight(s.pose.position.x, s.pose.position.z);

    ForceAccumulator sum;
    StepEngines(spec, s, density, -airVelocity.z, time, dt, sum);
    StepPanels(spec, s, airVelocity, density, time, sum);
    StepAirframeDrag(spec, s, airVelocity, sum);
    StepWheels(spec, s, controls, terrain, dt, sum);
    StepBodyContacts(spec, s, terrain, dt, sum);
    s.onGround = s.contact.active || s.wheel[0].contact || s.wheel[1].contact || s.wheel[2].contact;

    double mass = spec.mass;
    if (s.health.Lost(Part::WingLeft)) mass -= spec.mass * 0.09;
    if (s.health.Lost(Part::WingRight)) mass -= spec.mass * 0.09;
    if (s.health.Lost(Part::Tail)) mass -= spec.mass * 0.07;
    s.acceleration = q.Rotate(sum.force) / mass;
    s.loadFactor = sum.force.y / (mass * kGravity);

    s.velocity += (s.acceleration + Vec3d{0, -kGravity, 0}) * dt;
    const Vec3d momentum = spec.inertia * s.omega;
    const Vec3d gyroscopic = Cross(s.omega, momentum);
    const Vec3d angular = sum.torque - gyroscopic;
    s.omega += Vec3d{angular.x / spec.inertia.x, angular.y / spec.inertia.y, angular.z / spec.inertia.z} * dt;
    s.omega = ClampLength(s.omega, 14.0);
    s.pose.position += s.velocity * dt;
    s.pose.orientation = (s.pose.orientation * Quatd::FromRotationVector(s.omega * dt)).Normalized();
}

FlightState MakeAirborne(const AircraftSpec& spec, const Vec3d& position, double heading, double speed) {
    FlightState s;
    s.pose = {position, QuatFromHeadingPitchBank(heading, 0.0, 0.0)};
    s.velocity = s.pose.orientation.Forward() * speed + geo::kWind;
    s.airspeed = speed;
    s.dynamicPressure = 0.5 * AirDensity(position.y) * speed * speed;
    s.flap = 0.0;
    s.gear = 0.0;
    s.throttle = 0.6;
    const double alpha = AngleForLift(spec, s, spec.mass * kGravity);
    s.pose.orientation = QuatFromHeadingPitchBank(heading, alpha, 0.0);
    s.alpha = alpha;
    s.heightAboveGround = position.y;
    s.indicatedAirspeed = speed;
    s.groundSpeed = speed;
    for (int i = 0; i < spec.engines; ++i) s.engine[static_cast<size_t>(i)].rpm = Lerp(spec.idleRpm, spec.maxRpm, 0.7);
    return s;
}

FlightState MakeParked(const AircraftSpec& spec, const Vec3d& groundPoint, double heading) {
    // Static equilibrium: solve strut compression from the weight distribution, then derive the attitude.
    const WheelSpec& main = spec.wheels[0];
    const WheelSpec& tail = spec.wheels[2];
    const double base = tail.axle.z - main.axle.z;
    const double weight = spec.mass * kGravity;
    const double mainLoad = weight * tail.axle.z / base, tailLoad = weight - mainLoad;
    const double mainDrop = -main.axle.y + main.radius - mainLoad * 0.5 / main.stiffness;
    const double tailDrop = -tail.axle.y + tail.radius - tailLoad / tail.stiffness;
    const double pitch = std::atan2(mainDrop - tailDrop, base);
    FlightState s;
    s.pose.orientation = QuatFromHeadingPitchBank(heading, pitch, 0.0);
    const double height = mainDrop * std::cos(pitch) + main.axle.z * std::sin(pitch);
    s.pose.position = groundPoint + Vec3d{0, height, 0};
    s.heightAboveGround = height;
    s.onGround = s.mainWheelsOnGround = true;
    for (int i = 0; i < 3; ++i) {
        s.wheel[static_cast<size_t>(i)].contact = true;
        s.wheel[static_cast<size_t>(i)].load = i == 2 ? tailLoad : mainLoad * 0.5;
        s.wheel[static_cast<size_t>(i)].compression = s.wheel[static_cast<size_t>(i)].load / spec.wheels[static_cast<size_t>(i)].stiffness;
    }
    for (int i = 0; i < spec.engines; ++i) s.engine[static_cast<size_t>(i)].rpm = spec.idleRpm;
    return s;
}

double AngleForLift(const AircraftSpec& spec, const FlightState& s, double liftForce) {
    const double q = std::max(s.dynamicPressure, 30.0);
    const double flapLift = s.flap <= 0.36 ? spec.takeoffFlapLift * s.flap / 0.36
                                           : Lerp(spec.takeoffFlapLift, spec.landingFlapLift, (s.flap - 0.36) / 0.64);
    const double coefficient = liftForce / (q * spec.wingArea);
    const double limit = spec.wing.stallAngle - spec.wing.stallWidth * 0.55;
    return Clamp((coefficient - spec.wing.zeroLift - flapLift * 0.55) / spec.wing.slope - Radians(0.5), -limit * 0.8, limit);
}

double AvailableLoadFactor(const AircraftSpec& spec, const FlightState& s) {
    const double limit = spec.wing.stallAngle - spec.wing.stallWidth * 0.55;
    const double coefficient = spec.wing.zeroLift + spec.wing.slope * limit;
    const double wings = 0.5 * (WingHealthLift(s.health, Part::WingLeft) + WingHealthLift(s.health, Part::WingRight));
    return s.dynamicPressure * spec.wingArea * coefficient * wings / (spec.mass * kGravity);
}

}  // namespace bw
