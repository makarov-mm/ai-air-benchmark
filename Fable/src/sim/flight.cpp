// BREAKWATER - six-degree-of-freedom flight model, engine model and ground handling.
//
// Body frame: +X right wing, +Y up, +Z aft. Positive body rates: omega.x pitches the nose up,
// omega.y yaws the nose left, omega.z rolls left. Forces are accumulated in the body frame for
// aerodynamics and thrust and in the world frame for gravity and ground contact.
#include "sim/flight.h"

namespace bw {

namespace {

constexpr float kRho0 = 1.225f;
constexpr float kIdlePower = 0.07f;

float nextRandom(Aircraft& a) {
    a.rngState = a.rngState * 0x6A09E66Du + 0xBB67AE85u;
    return static_cast<float>((a.rngState >> 8) & 0xFFFFu) * (1.0f / 32768.0f) - 1.0f;
}

void followStick(float& stick, float target, float dt) {
    const float rateOn = 2.8f, rateOff = 4.5f;
    bool increasing = absf(target) > absf(stick) && target * stick >= 0.0f;
    stick = moveToward(stick, target, (increasing ? rateOn : rateOff) * dt);
}

void updateControls(Aircraft& a, float dt) {
    const AircraftSpec& s = *a.spec;
    bool live = a.flyable();
    ControlInput in = a.input;
    if (!live) { in.pitch = 0.0f; in.roll = 0.0f; in.yaw = 0.0f; in.brake = false; }
    followStick(a.stickPitch, clampf(in.pitch, -1.0f, 1.0f), dt);
    followStick(a.stickRoll, clampf(in.roll, -1.0f, 1.0f), dt);
    followStick(a.stickYaw, clampf(in.yaw, -1.0f, 1.0f), dt);
    a.throttle = live ? clampf(in.throttle, 0.0f, 1.0f) : 0.0f;

    float q = maxf(a.dynamicPressure, 1.0f);
    float elevScale = minf(1.0f, s.elevatorQRef / q);
    float ailScale = minf(1.0f, s.aileronQRef / q);
    float rudScale = minf(1.0f, s.rudderQRef / q);

    // Modest automatic pitch trim: with the pitch keys released the trim slowly cancels the pitch rate.
    if (a.assists && a.autoTrim && live) {
        if (a.weightOnWheels) {
            a.pitchTrim = moveToward(a.pitchTrim, 0.0f, 0.3f * dt);
        } else if (absf(in.pitch) < 0.05f) {
            float rate = -0.9f * a.omega.x;
            // Give up authority near the stall so that the trim never holds the aircraft in a stall.
            float over = a.aoa - 11.0f * kDegToRad;
            if (over > 0.0f) rate -= over * 2.5f;
            a.pitchTrim = clampf(a.pitchTrim + clampf(rate, -0.6f, 0.6f) * dt, -0.30f, 0.42f);
        }
    } else {
        a.pitchTrim = moveToward(a.pitchTrim, 0.0f, 0.5f * dt);
    }

    // Ground attitude assistance for the taildragger: once there is enough airflow the tail is raised
    // to a shallow attitude and held there until the pilot rotates (or lowered again as the speed decays).
    float groundAssist = 0.0f;
    if (a.assists && live && a.weightOnWheels && absf(in.pitch) < 0.05f) {
        float pitch = aircraftPitch(a);
        float authority = smoothstep(14.0f, 24.0f, a.ias);
        groundAssist = clampf(-(pitch - 4.0f * kDegToRad) * 20.0f - a.omega.x * 1.6f, -0.8f, 0.3f) * authority;
    }
    // Stall protection for keyboard flying: a held pull-up key is a full stick deflection, which would
    // drive the wing far beyond its lift peak. Nose-up authority therefore fades as the wing stalls. The
    // aircraft still stalls with buffet, sink and a possible wing drop, but it stays close to the onset
    // of the stall, where lowering the nose recovers it.
    float noseUp = 1.0f;
    if (a.assists && a.autoTrim && live && !a.weightOnWheels) noseUp = 1.0f - 0.85f * smoothstep(0.20f, 0.95f, a.stall);
    float stick = a.stickPitch > 0.0f ? a.stickPitch * noseUp : a.stickPitch;
    float trim = a.pitchTrim > 0.0f ? a.pitchTrim * noseUp : a.pitchTrim;
    // Flap compensation: lowered flaps add lift and deflect the airflow at the tail downward, which pitches this
    // aircraft up strongly; a keyboard pilot would have to hold the nose down through the whole approach, and
    // flaps selected at speed would throw the aircraft into a steep climb. A nose-down elevator offset in
    // proportion to the flap deflection takes that out, so the trim change with the flaps stays small.
    float flapComp = 0.0f;
    if (a.assists && a.autoTrim && live) flapComp = -s.flapTrimComp * a.flapPos;
    a.elevator = clampf(stick * elevScale + trim + flapComp + groundAssist, -1.0f, 1.0f);
    // Aileron trim that cancels the propeller reaction torque (the airframe is rigged for it).
    float rollTrim = 0.0f;
    if (a.assists && live) {
        const AeroSurfaceSpec& outer = s.surfaces[1]; // left outer wing panel
        float perUnit = 2.0f * q * outer.area * outer.clAlpha * outer.controlAlpha * absf(outer.pos.x);
        rollTrim = clampf(a.propTorque / maxf(perUnit, 500.0f), -0.25f, 0.25f);
    }
    // Automatic roll trim against battle damage: a wing that has lost lift pulls the aircraft into a roll
    // that a keyboard pilot could only fight with constant taps. With the roll keys released the trim
    // slowly cancels the steady roll rate. Its authority grows with the difference between the two wings
    // and is zero for an undamaged aircraft; it lets go in a stall, so a wing can still drop.
    float wingAsymmetry = absf(componentHealth(a, CompWingL) - componentHealth(a, CompWingR));
    float trimAuthority = minf(0.40f, 1.2f * wingAsymmetry);
    a.rollIdleTime = absf(in.roll) < 0.05f ? minf(a.rollIdleTime + dt, 10.0f) : 0.0f;
    if (a.assists && a.autoTrim && live && !a.weightOnWheels && a.stall < 0.3f && trimAuthority > 0.0f) {
        // The trim only works while the pilot leaves the roll keys alone for a moment; it never fights
        // short corrective taps.
        if (a.rollIdleTime > 0.4f) a.rollTrim += clampf(1.2f * a.omega.z, -0.5f, 0.5f) * dt;
        a.rollTrim = clampf(a.rollTrim, -trimAuthority, trimAuthority);
    } else {
        a.rollTrim = moveToward(a.rollTrim, 0.0f, 0.4f * dt);
    }
    a.aileron = clampf(a.stickRoll * ailScale + rollTrim + a.rollTrim, -1.0f, 1.0f);

    float yawCmd = a.stickYaw * rudScale;
    if (a.assists && live) {
        if (a.weightOnWheels) {
            // Ground steering assistance: damps yaw, opposes sideslip and holds the heading the roll started
            // with while the rudder keys are released. It acts through the rudder and the tailwheel only.
            float heading = aircraftHeading(a);
            if (absf(in.yaw) > 0.05f || a.tas < 4.0f || !a.groundHeadingValid) {
                a.groundHeadingRef = heading;
                a.groundHeadingValid = true;
            }
            float headingError = wrapPi(heading - a.groundHeadingRef); // positive: nose has swung right
            yawCmd += clampf(5.0f * a.beta * smoothstep(8.0f, 20.0f, a.tas) + 2.5f * a.omega.y - 3.5f * headingError, -0.85f, 0.85f);
        } else {
            a.groundHeadingValid = false;
            // Coordinated-turn assistance: rudder against sideslip plus a small aileron interconnect.
            yawCmd += clampf(2.4f * a.beta, -0.45f, 0.45f) + 0.12f * a.aileron;
        }
    }
    a.rudder = clampf(yawCmd, -1.0f, 1.0f);

    // Landing gear: about three seconds of travel. Retraction is blocked with weight on the wheels.
    if (!a.gearBroken) {
        float target = a.gearDown ? 1.0f : 0.0f;
        a.gearPos = moveToward(a.gearPos, target, dt / s.gearTravelTime);
    }
    a.flapPos = moveToward(a.flapPos, flapTarget(a.flapSetting), dt / s.flapTravelTime);
}

void updateEngines(Aircraft& a, float dt, float simTime, Vec3 vBody, float rho, Vec3& force, Vec3& torque) {
    const AircraftSpec& s = *a.spec;
    float washSum = 0.0f;
    float reaction = 0.0f;
    for (int i = 0; i < s.engineCount; ++i) {
        const EngineSpec& e = s.engines[static_cast<size_t>(i)];
        float health = componentHealth(a, e.component);
        bool lost = a.detached[e.component] || health <= 0.0f;
        // Progressive power loss below 60% integrity, rough running below 25%, nothing at zero.
        float limit = health >= 0.6f ? 1.0f : std::pow(maxf(health, 0.0f) / 0.6f, 0.8f);
        if (health < 0.25f && health > 0.0f) {
            float ph = simTime * 11.0f + static_cast<float>(a.id * 3 + i) * 1.7f;
            limit *= 0.62f + 0.38f * (0.5f + 0.5f * std::sin(ph) * std::sin(ph * 0.37f + 1.0f));
        }
        bool running = a.state == AircraftState::Flying && !a.wrecked && !lost;
        float demand = running ? (kIdlePower + (1.0f - kIdlePower) * a.throttle) * limit : 0.0f;
        float tau = demand > a.enginePower[i] ? 0.9f : 1.4f;
        a.enginePower[i] += (demand - a.enginePower[i]) * expBlend(1.0f / tau, dt);
        float power = a.enginePower[i];

        Vec3 vHub = vBody + cross(a.omega, e.pos);
        float vAxial = maxf(0.0f, -vHub.z);
        float sigma = rho / kRho0;
        float pAvail = e.maxPower * power * std::pow(sigma, 0.9f);
        float tStatic = e.staticThrust * power * std::sqrt(sigma) * maxf(0.5f, 1.0f - e.thrustLapse * vAxial);
        float tDynamic = e.propEfficiency * pAvail / maxf(vAxial, 8.0f);
        float thrust = smoothMin(tStatic, tDynamic, 0.12f * e.staticThrust);
        if (thrust < 0.0f) thrust = 0.0f;
        // Drag of an idling, windmilling or stopped propeller.
        float disk = 0.25f * kPi * e.propDiameter * e.propDiameter;
        float propDrag = 0.5f * rho * vAxial * vAxial * disk * (lost ? 0.05f : 0.035f) * (1.0f - power);
        float net = a.detached[e.component] ? 0.0f : thrust - propDrag;
        a.engineThrust[i] = net;
        Vec3 f{0.0f, 0.0f, -net};
        force += f;
        torque += cross(e.pos, f);
        // Propeller reaction torque (about the roll axis).
        float rpmTarget;
        if (!lost && a.state == AircraftState::Flying && !a.wrecked) {
            rpmTarget = e.idleRpm + (e.maxRpm - e.idleRpm) * std::pow(saturate(power), 0.55f);
        } else {
            rpmTarget = a.wrecked ? 0.0f : minf(950.0f, vAxial * 7.5f); // a failed engine winds down or windmills
        }
        a.engineRpm[i] += (rpmTarget - a.engineRpm[i]) * expBlend(lost ? 0.6f : 1.6f, dt);
        float propOmega = a.engineRpm[i] * (kTwoPi / 60.0f) * 0.5f; // 2:1 reduction gear
        a.propAngle[i] = std::fmod(a.propAngle[i] + propOmega * dt, kTwoPi);
        if (!lost && propOmega > 20.0f) reaction += e.rotationSign * s.torqueFactor * pAvail / propOmega;
        // Momentum theory induced velocity for the slipstream.
        if (net > 0.0f) washSum += 0.5f * (-vAxial + std::sqrt(vAxial * vAxial + 2.0f * net / (rho * disk)));
    }
    torque.z += reaction;
    a.propTorque = reaction;
    a.propWash = washSum / static_cast<float>(s.engineCount);
}

void computeAerodynamics(Aircraft& a, Vec3 vb, float rho, Vec3& force, Vec3& torque) {
    const AircraftSpec& s = *a.spec;
    float speed = length(vb);
    a.tas = speed;
    a.ias = speed * std::sqrt(rho / kRho0);
    a.dynamicPressure = 0.5f * rho * speed * speed;
    a.aoa = speed > 1.0f ? std::atan2(-vb.y, maxf(-vb.z, 1e-3f)) : 0.0f;
    a.beta = speed > 1.0f ? std::asin(clampf(vb.x / speed, -1.0f, 1.0f)) : 0.0f;
    float eps = s.downwashFactor * clampf(a.aoa + 0.05f, -0.3f, 0.3f);
    float stallMax = 0.0f;
    const Vec3 aft{0.0f, 0.0f, 1.0f};

    for (int i = 0; i < s.surfaceCount; ++i) {
        const AeroSurfaceSpec& sf = s.surfaces[static_cast<size_t>(i)];
        if (a.detached[sf.component]) continue;
        float health = componentHealth(a, sf.component);
        Vec3 v = vb + cross(a.omega, sf.pos);
        v.z -= sf.slipstream * a.propWash * 1.6f;
        float vf = -v.z;
        float vn = dot(v, sf.normal);
        float speed2 = vf * vf + vn * vn;
        if (speed2 < 0.01f) continue;
        float alpha = std::atan2(-vn, vf);

        float ctl = 0.0f;
        switch (sf.control) {
            case ControlKind::AileronL: ctl = a.aileron; break;
            case ControlKind::AileronR: ctl = -a.aileron; break;
            case ControlKind::Elevator: ctl = -a.elevator; break;
            case ControlKind::Rudder: ctl = -a.rudder; break;
            default: break;
        }
        ctl *= a.controlHealth[static_cast<size_t>(sf.control)] * (0.45f + 0.55f * health);

        // Geometric angle of attack of the section; flaps add lift at the same angle and stall slightly earlier.
        float aGeom = wrapPi(alpha + sf.alpha0 + ctl * sf.controlAlpha - sf.downwash * eps);
        float flapCl = a.flapPos * sf.flapCl;
        float limit = aGeom >= 0.0f ? sf.alphaStall + a.flapPos * sf.flapStallShift : sf.alphaStall * 0.85f;
        const float width = 0.07f;
        float sigma = smoothstep(limit - width * 0.5f, limit + width, absf(aGeom));
        float sinA = std::sin(aGeom);
        float clLinear = sf.clAlpha * aGeom + flapCl;
        float clPost = 0.95f * std::sin(2.0f * aGeom) + 0.35f * flapCl;
        float cl = lerpf(clLinear, clPost, sigma);
        float cdLinear = sf.cd0 + a.flapPos * a.flapPos * sf.flapCd + clLinear * clLinear / (kPi * 0.8f * sf.aspect);
        float cdPost = sf.cd0 + a.flapPos * a.flapPos * sf.flapCd + 1.9f * sinA * sinA;
        float cd = lerpf(cdLinear, cdPost, sigma);
        // Damage: less lift and more drag from a holed surface.
        // A damaged surface loses lift progressively (down to 60 % just before it separates): the pull
        // toward the damaged side stays within what the ailerons can hold at moderate load factors.
        cl *= 0.60f + 0.40f * health;
        cd *= 1.0f + 0.8f * (1.0f - health);

        float q = 0.5f * rho * speed2;
        float inv = 1.0f / std::sqrt(speed2);
        Vec3 liftDir = (sf.normal * vf + aft * vn) * inv;
        Vec3 dragDir = (aft * vf - sf.normal * vn) * inv;
        Vec3 f = (liftDir * cl + dragDir * cd) * (q * sf.area);
        force += f;
        torque += cross(sf.pos, f);
        if (sf.isWing) stallMax = maxf(stallMax, sigma);
    }

    // Parasitic drag of the fuselage, the landing gear and battle damage.
    float fuselageHealth = componentHealth(a, CompFuselage);
    float cdA = s.bodyDragArea * (1.0f + 0.6f * (1.0f - fuselageHealth)) + s.gearDragArea * a.gearPos;
    force += vb * (-0.5f * rho * speed * cdA);
    a.stall = stallMax;

    // Stall buffet: small random moments while a wing panel is stalled in flight.
    if (stallMax > 0.15f && a.state == AircraftState::Flying && !a.weightOnWheels) {
        float k = stallMax * a.dynamicPressure * s.wingArea * 0.012f;
        torque.x += nextRandom(a) * k * 0.6f;
        torque.z += nextRandom(a) * k * 1.4f;
        torque.y += nextRandom(a) * k * 0.4f;
    }
}

struct SurfaceFriction {
    float roll, lateral, brake;
};

SurfaceFriction frictionFor(SurfaceType t) {
    switch (t) {
        case SurfaceType::Runway: return {0.018f, 0.95f, 0.40f};
        case SurfaceType::Paved: return {0.020f, 0.95f, 0.40f};
        case SurfaceType::Sand: return {0.11f, 0.65f, 0.35f};
        case SurfaceType::Rock: return {0.12f, 0.70f, 0.35f};
        default: return {0.065f, 0.75f, 0.36f};
    }
}

// Wheel contact. Forces are accumulated in the world frame, torques about the center of mass.
void computeWheels(Aircraft& a, const World& world, float dt, Vec3& forceW, Vec3& torqueW) {
    const AircraftSpec& s = *a.spec;
    Vec3 omegaW = rotate(a.rot, a.omega);
    Vec3 bodyUp = aircraftUp(a);
    bool anyMain = false;
    bool tailLight = !a.wheelContact[2];
    for (int i = 0; i < 3; ++i) {
        const WheelSpec& ws = s.wheels[static_cast<size_t>(i)];
        bool wasContact = a.wheelContact[i];
        a.wheelContact[i] = false;
        a.wheelLoad[i] = 0.0f;
        bool usable = a.gearPos > 0.97f && !a.gearBroken && a.state != AircraftState::Gone;
        Vec3 wp = bodyToWorld(a, ws.pos);
        float ground = world.height(wp.x, wp.z);
        float pen = ground - wp.y;
        if (!usable || ground <= 0.0f || pen <= 0.0f) {
            a.wheelComp[i] = moveToward(a.wheelComp[i], 0.0f, 2.0f * dt);
            a.wheelSpin[i] *= 1.0f - minf(1.0f, 0.6f * dt);
            a.wheelAngle[i] = std::fmod(a.wheelAngle[i] + a.wheelSpin[i] * dt, kTwoPi);
            a.brakeSlip[i] = 0.0f;
            continue;
        }
        float comp = minf(pen / maxf(bodyUp.y, 0.5f), ws.travel * 1.6f);
        Vec3 r = wp - a.pos;
        Vec3 vp = a.vel + cross(omegaW, r);
        float compRate = -vp.y;
        float normal = ws.springK * comp + ws.damper * compRate;
        if (comp > ws.travel) normal += (comp - ws.travel) * ws.springK * 6.0f;
        normal = clampf(normal, 0.0f, ws.springK * ws.travel * 7.0f);

        if (!wasContact) {
            // First contact of this wheel.
            if (i < 2 && a.airborneTime > 0.25f) {
                a.events |= EvTouchdown;
                a.eventSinkRate = maxf(a.eventSinkRate, compRate);
                a.eventPos = wp;
                a.eventWheel = i;
                if (compRate > 4.2f) a.events |= EvHardLanding;
                if (compRate > 7.5f) a.events |= EvGearCollapse;
                float slip = absf(dot(vp, aircraftForward(a)) - a.wheelSpin[i] * ws.radius);
                if (slip > 12.0f) a.events |= EvTireSmoke;
            }
        }

        Vec3 fwdBody{0.0f, 0.0f, -1.0f};
        if (ws.steerable) {
            float steer = a.rudder * 0.40f; // tailwheel steering follows the rudder
            // Positive rudder swings the nose right: the tailwheel must run toward the left (-X).
            fwdBody = Vec3{-std::sin(steer), 0.0f, -std::cos(steer)};
        }
        Vec3 fwd = rotate(a.rot, fwdBody);
        fwd.y = 0.0f;
        float fl = length(fwd);
        if (fl < 1e-3f) continue;
        fwd = fwd / fl;
        Vec3 lat{fwd.z, 0.0f, -fwd.x};
        float vLong = dot(vp, fwd), vLat = dot(vp, lat);
        SurfaceFriction mu = frictionFor(world.surfaceAt(wp.x, wp.z));

        float brakeMu = 0.0f;
        if (ws.braked && a.input.brake && a.flyable()) {
            brakeMu = mu.brake * (tailLight ? 0.45f : 1.0f); // ease off when the tail comes up (nose-over protection)
        }
        float fLong = -normal * mu.roll * clampf(vLong / 0.5f, -1.0f, 1.0f);
        if (brakeMu > 0.0f) {
            if (absf(vLong) < 0.6f) {
                // Static hold: a stiff spring anchored where the wheel stopped.
                a.brakeSlip[i] = clampf(a.brakeSlip[i] + vLong * dt, -0.05f, 0.05f);
                float hold = -a.brakeSlip[i] * 400000.0f - vLong * 30000.0f;
                fLong += clampf(hold, -normal * brakeMu, normal * brakeMu);
            } else {
                a.brakeSlip[i] = 0.0f;
                fLong -= normal * brakeMu * signf(vLong);
            }
        } else {
            a.brakeSlip[i] = 0.0f;
        }
        // Lateral force from the tire slip angle: linear cornering stiffness up to the friction limit.
        float slipAngle = std::atan2(vLat, absf(vLong) + 2.0f);
        float cornering = (i == 2 ? 8.6f : 4.3f); // lateral force per radian of slip, as a fraction of the load
        float fLat = -normal * clampf(cornering * slipAngle, -mu.lateral, mu.lateral);
        Vec3 f = Vec3{0.0f, normal, 0.0f} + fwd * fLong + lat * fLat;
        forceW += f;
        torqueW += cross(r, f);

        a.wheelComp[i] = comp;
        a.wheelContact[i] = true;
        a.wheelLoad[i] = normal;
        float spinTarget = (brakeMu > 0.0f && absf(vLong) > 3.0f) ? vLong / ws.radius * 0.6f : vLong / ws.radius;
        a.wheelSpin[i] += (spinTarget - a.wheelSpin[i]) * expBlend(25.0f, dt);
        a.wheelAngle[i] = std::fmod(a.wheelAngle[i] + a.wheelSpin[i] * dt, kTwoPi);
        if (i < 2) anyMain = true;
    }
    a.weightOnWheels = anyMain || a.wheelContact[2];
    if (anyMain) a.airborneTime = 0.0f; else a.airborneTime += dt;
}

void destroyOnImpact(Aircraft& a, uint32_t event, Vec3 where) {
    a.events |= event;
    a.eventPos = where;
    a.state = AircraftState::Gone;
}

// Contact of the airframe itself (belly, nose, wing tips, tail) with terrain, water and buildings.
void computeAirframeContact(Aircraft& a, const World& world, Vec3& forceW, Vec3& torqueW) {
    const AircraftSpec& s = *a.spec;
    Vec3 omegaW = rotate(a.rot, a.omega);
    float speed = length(a.vel);
    bool scraping = false;
    for (int i = 0; i < s.contactPointCount; ++i) {
        const ContactPoint& cp = s.contactPoints[static_cast<size_t>(i)];
        if (a.detached[cp.component]) continue;
        Vec3 wp = bodyToWorld(a, cp.pos);
        const BoxCollider* box = nullptr;
        if (world.pointInsideCollider(wp, &box)) {
            if (speed > 4.0f || a.state == AircraftState::Falling) {
                destroyOnImpact(a, EvCrashBuilding, wp);
                return;
            }
            // Very slow contact: just stop against the obstacle.
            a.vel = a.vel * 0.5f;
            continue;
        }
        float ground = world.height(wp.x, wp.z);
        bool water = ground <= 0.0f;
        float surface = water ? 0.0f : ground;
        float pen = surface - wp.y;
        if (pen <= 0.0f) continue;
        Vec3 r = wp - a.pos;
        Vec3 vp = a.vel + cross(omegaW, r);
        if (water) {
            // A controlled ditching near the landing speed is survivable for the airframe (it becomes a
            // floating wreck); anything faster or steeper is a high-energy impact.
            if (a.state == AircraftState::Falling || speed > 48.0f || -a.vel.y > 4.5f) {
                destroyOnImpact(a, EvCrashWater, Vec3{wp.x, 0.0f, wp.z});
                return;
            }
            if (!a.wrecked) {
                a.wrecked = true;
                a.state = AircraftState::Wreck;
                a.events |= EvDitch;
                a.eventPos = Vec3{wp.x, 0.0f, wp.z};
            }
            // Buoyancy and strong water drag while the ditched aircraft settles.
            Vec3 f = Vec3{0.0f, s.mass * 9.0f * minf(pen, 1.2f), 0.0f} - vp * (s.mass * 1.6f);
            forceW += f;
            torqueW += cross(r, f) * 0.5f;
            continue;
        }
        Vec3 n = world.normal(wp.x, wp.z);
        float vn = -dot(vp, n);
        if (a.state == AircraftState::Falling) {
            destroyOnImpact(a, EvCrashGround, wp);
            return;
        }
        if (!a.wrecked) {
            bool severe = vn > 6.5f || speed > 58.0f || (speed > 30.0f && n.y < 0.9f);
            if (severe) {
                destroyOnImpact(a, EvCrashGround, wp);
                return;
            }
            if (speed > 9.0f || vn > 3.0f) {
                a.wrecked = true;
                a.state = AircraftState::Wreck;
                a.events |= EvBellyContact;
                a.eventPos = wp;
            }
        }
        // Penalty contact with friction; strongly damped so that wreckage never gains energy.
        float k = s.mass * 70.0f, d = s.mass * 9.0f;
        float normal = maxf(0.0f, k * pen + d * vn);
        Vec3 vt = vp + n * vn;
        float vtLen = length(vt);
        Vec3 f = n * normal;
        if (vtLen > 0.05f) f -= vt * (minf(0.6f * normal, s.mass * vtLen * 30.0f) / vtLen);
        forceW += f;
        torqueW += cross(r, f);
        if (vtLen > 2.0f) scraping = true;
    }
    if (scraping) a.events |= EvScrape;
}

} // namespace

float componentHealth(const Aircraft& a, Component c) {
    float full = a.spec->integrity[c];
    if (full <= 0.0f) return 1.0f;
    return saturate(a.integrity[c] / full);
}

float aircraftHeading(const Aircraft& a) { return headingOf(aircraftForward(a)); }
float aircraftPitch(const Aircraft& a) { return std::asin(clampf(aircraftForward(a).y, -1.0f, 1.0f)); }
float aircraftBank(const Aircraft& a) { return std::atan2(-aircraftRight(a).y, aircraftUp(a).y); }
float aircraftSpecificEnergy(const Aircraft& a) { return 0.5f * lengthSq(a.vel) + kGravity * a.pos.y; }

void aircraftReset(Aircraft& a, const AircraftSpec& spec, int id, int team) {
    a = Aircraft{};
    a.spec = &spec;
    a.id = id;
    a.team = team;
    a.state = AircraftState::Inactive;
    for (int c = 0; c < CompCount; ++c) a.integrity[c] = spec.integrity[static_cast<size_t>(c)];
    for (int g = 0; g < spec.gunCount; ++g) a.ammo[g] = spec.ammoPerGun;
    a.rocketsLeft = spec.rocketCount;
    for (int r = 0; r < spec.rocketCount; ++r) a.rocketOnRail[r] = true;
    a.rngState = 0x3C6EF373u ^ (static_cast<uint32_t>(id + 1) * 0xA54FF53Bu) ^ kWorldSeed;
}

void aircraftPlaceAirborne(Aircraft& a, Vec3 pos, float headingRad, float speed, float throttle) {
    a.state = AircraftState::Flying;
    a.pos = pos;
    a.rot = quatFromHeadingPitchBank(headingRad, 0.03f, 0.0f);
    a.vel = headingDir(headingRad) * speed;
    a.omega = Vec3{};
    a.prevPos = a.pos;
    a.prevRot = a.rot;
    a.gearDown = false;
    a.gearPos = 0.0f;
    a.flapSetting = FlapSetting::Up;
    a.flapPos = 0.0f;
    a.throttle = throttle;
    a.input.throttle = throttle;
    for (int i = 0; i < a.spec->engineCount; ++i) {
        a.enginePower[i] = kIdlePower + (1.0f - kIdlePower) * throttle;
        const EngineSpec& e = a.spec->engines[static_cast<size_t>(i)];
        a.engineRpm[i] = e.idleRpm + (e.maxRpm - e.idleRpm) * std::pow(a.enginePower[i], 0.55f);
    }
    a.airborneTime = 10.0f;
    a.tas = speed;
    a.ias = speed;
    a.dynamicPressure = 0.5f * airDensity(pos.y) * speed * speed;
}

void aircraftPlaceOnGround(Aircraft& a, const World& world, float east, float north, float headingRad) {
    const AircraftSpec& s = *a.spec;
    const WheelSpec& mainWheel = s.wheels[0];
    const WheelSpec& tailWheel = s.wheels[2];
    // Three-point attitude: the line through the tire bottoms is level.
    float pitch = std::atan2(tailWheel.pos.y - mainWheel.pos.y, tailWheel.pos.z - mainWheel.pos.z);
    float cgHeight = -(mainWheel.pos.y * std::cos(pitch) - mainWheel.pos.z * std::sin(pitch));
    a.state = AircraftState::Flying;
    float ground = world.height(east, -north);
    a.pos = enu(east, north, ground + cgHeight - 0.11f);
    a.rot = quatFromHeadingPitchBank(headingRad, pitch, 0.0f);
    a.vel = Vec3{};
    a.omega = Vec3{};
    a.prevPos = a.pos;
    a.prevRot = a.rot;
    a.gearDown = true;
    a.gearPos = 1.0f;
    a.flapSetting = FlapSetting::Takeoff;
    a.flapPos = flapTarget(FlapSetting::Takeoff);
    a.throttle = 0.0f;
    a.input = ControlInput{};
    for (int i = 0; i < s.engineCount; ++i) {
        a.enginePower[i] = kIdlePower;
        a.engineRpm[i] = s.engines[static_cast<size_t>(i)].idleRpm;
    }
    a.airborneTime = 0.0f;
    a.weightOnWheels = true;
    for (int i = 0; i < 3; ++i) a.wheelContact[i] = true;
}

void aircraftStep(Aircraft& a, const World& world, float dt, float simTime) {
    a.events = 0;
    a.eventSinkRate = 0.0f;
    a.eventWheel = -1;
    if (!a.active()) return;
    const AircraftSpec& s = *a.spec;
    a.prevPos = a.pos;
    a.prevRot = a.rot;
    if (a.state == AircraftState::Wreck && a.wrecked && lengthSq(a.vel) < 0.01f && lengthSq(a.omega) < 0.01f && a.agl < 3.0f) {
        // A wreck at rest stays where it is.
        a.vel = Vec3{};
        a.omega = Vec3{};
        a.gunFlash = 0.0f;
        return;
    }

    float rho = airDensity(a.pos.y);
    Vec3 vb = rotateInv(a.rot, a.vel - windVelocity());

    updateControls(a, dt);

    Vec3 forceB{}, torqueB{};
    updateEngines(a, dt, simTime, vb, rho, forceB, torqueB);
    Vec3 aeroForce{}, aeroTorque{};
    computeAerodynamics(a, vb, rho, aeroForce, aeroTorque);
    forceB += aeroForce;
    torqueB += aeroTorque;
    a.loadFactor = aeroForce.y / (s.mass * kGravity);

    Vec3 forceW{0.0f, -s.mass * kGravity, 0.0f};
    Vec3 torqueW{};
    computeWheels(a, world, dt, forceW, torqueW);
    computeAirframeContact(a, world, forceW, torqueW);
    if (a.state == AircraftState::Gone) return;
    if (a.events & EvGearCollapse) {
        a.gearBroken = true;
        a.gearPos = 0.0f;
        a.gearDown = false;
    }

    // Integrate (semi-implicit Euler at the fixed physics rate).
    Vec3 accel = (rotate(a.rot, forceB) + forceW) / s.mass;
    Vec3 torque = torqueB + rotateInv(a.rot, torqueW);
    Vec3 inertia = s.inertia;
    // A detached wing or tail leaves a lighter, more compact body.
    Vec3 iw{inertia.x * a.omega.x, inertia.y * a.omega.y, inertia.z * a.omega.z};
    Vec3 gyro = cross(a.omega, iw);
    Vec3 omegaDot{(torque.x - gyro.x) / inertia.x, (torque.y - gyro.y) / inertia.y, (torque.z - gyro.z) / inertia.z};
    a.vel += accel * dt;
    a.omega += omegaDot * dt;
    float w = length(a.omega);
    const float maxRate = 9.0f;
    if (w > maxRate) a.omega = a.omega * (maxRate / w);
    if (a.wrecked) {
        // Extra damping for sliding wrecks.
        a.omega = a.omega * (1.0f - minf(1.0f, 2.5f * dt));
        if (lengthSq(a.vel) < 0.36f) a.vel = a.vel * (1.0f - minf(1.0f, 6.0f * dt));
    }
    Vec3 newPos = a.pos + a.vel * dt;

    // Continuous collision of the center of mass against buildings and terrain to prevent tunneling.
    {
        float t;
        Vec3 n;
        if (world.segmentHitsCollider(a.pos, newPos, t, n)) {
            Vec3 hit = a.pos + (newPos - a.pos) * t;
            if (length(a.vel) > 4.0f) {
                a.pos = hit;
                destroyOnImpact(a, EvCrashBuilding, hit);
                return;
            }
            a.vel = Vec3{};
            newPos = a.pos;
        }
        float surface = world.surfaceHeight(newPos.x, newPos.z);
        if (newPos.y < surface - 0.5f) {
            // The center of mass is below the surface: the contact points were skipped this step.
            bool water = world.height(newPos.x, newPos.z) <= 0.0f;
            if (length(a.vel) > 20.0f || a.state == AircraftState::Falling) {
                a.pos = Vec3{newPos.x, surface, newPos.z};
                destroyOnImpact(a, water ? EvCrashWater : EvCrashGround, a.pos);
                return;
            }
            newPos.y = surface - 0.5f;
            if (a.vel.y < 0.0f) a.vel.y = 0.0f;
        }
    }
    a.pos = newPos;
    a.rot = integrateBodyRate(a.rot, a.omega, dt);

    a.verticalSpeed = a.vel.y;
    a.agl = a.pos.y - world.surfaceHeight(a.pos.x, a.pos.z);
    a.gunFlash = maxf(0.0f, a.gunFlash - dt * 14.0f);
    if (a.wrecked && lengthSq(a.vel) < 0.05f && !(a.events & EvWreckStopped) && a.state == AircraftState::Wreck) {
        if (lengthSq(a.vel) < 0.01f) a.events |= EvWreckStopped;
    }
    if (!isFinite(a.pos) || !isFinite(a.vel) || !isFinite(a.omega)) {
        // Numerical failure guard: remove the aircraft rather than propagate invalid values.
        a.vel = Vec3{};
        a.omega = Vec3{};
        a.pos = a.prevPos;
        a.rot = a.prevRot;
        a.state = AircraftState::Gone;
        a.events |= EvCrashGround;
    }
}

} // namespace bw
