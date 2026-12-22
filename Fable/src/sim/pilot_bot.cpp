// BREAKWATER - automated test pilot implementation. Output is limited to ordinary key bits.
#include "sim/pilot_bot.h"

#include "sim/ai.h"

namespace bw {

const char* botStageName(BotStage s) {
    switch (s) {
        case BotStage::Start: return "START";
        case BotStage::TakeoffRoll: return "TAKEOFF_ROLL";
        case BotStage::Rotate: return "ROTATE";
        case BotStage::ClimbOut: return "CLIMB_OUT";
        case BotStage::Combat: return "COMBAT";
        case BotStage::ToInitialPoint: return "TO_INITIAL_POINT";
        case BotStage::Final: return "FINAL";
        case BotStage::Flare: return "FLARE";
        case BotStage::Rollout: return "ROLLOUT";
        default: return "DONE";
    }
}

namespace {

// Converts continuous stick demands into key presses: a key is held while the smoothed stick
// position is short of the demand and released once it gets there.
uint32_t digitize(const Aircraft& a, float pitchCmd, float rollCmd, float yawCmd = 0.0f) {
    uint32_t bits = 0;
    const float band = 0.06f;
    if (yawCmd > a.stickYaw + band && yawCmd > 0.03f) bits |= InYawRight;
    else if (yawCmd < a.stickYaw - band && yawCmd < -0.03f) bits |= InYawLeft;
    if (pitchCmd > a.stickPitch + band) bits |= InPitchUp;
    else if (pitchCmd < a.stickPitch - band) bits |= InPitchDown;
    if (rollCmd > a.stickRoll + band) bits |= InRollRight;
    else if (rollCmd < a.stickRoll - band) bits |= InRollLeft;
    return bits;
}

uint32_t throttleKeys(const Sim& sim, float target) {
    if (sim.throttleLever < target - 0.025f) return InThrottleUp;
    if (sim.throttleLever > target + 0.025f) return InThrottleDown;
    return 0;
}

bool surfaceThreat(const Sim& sim, const Aircraft& a, float margin) {
    const float times[3] = {1.5f, 3.0f, 5.0f};
    for (float t : times) {
        Vec3 p = a.pos + a.vel * t;
        if (p.y < sim.world().surfaceHeight(p.x, p.z) + margin) return true;
    }
    return false;
}

} // namespace

PlayerInput PilotBot::update(const Sim& sim) {
    PlayerInput out;
    const Aircraft& a = sim.player();
    const Mission& m = sim.mission;
    const float dt = kPhysicsDt;
    stageTime += dt;
    rocketTimer = maxf(0.0f, rocketTimer - dt);
    tabTimer = maxf(0.0f, tabTimer - dt);
    auto setStage = [&](BotStage s) { stage = s; stageTime = 0.0f; };

    if (sim.missionOver()) { stage = BotStage::Done; return out; }
    if (!a.flyable()) return out;

    float north = -a.pos.z;
    float pitchAngle = aircraftPitch(a);
    float bank = aircraftBank(a);
    float heading = aircraftHeading(a);

    switch (stage) {
        case BotStage::Start: {
            if (m.phase == MissionPhase::Ready) {
                if (--startDelayTicks <= 0) out.bits |= InStart;
            } else {
                setStage(BotStage::TakeoffRoll);
            }
            break;
        }
        case BotStage::TakeoffRoll: {
            out.bits |= throttleKeys(sim, 1.0f);
            maxLateralError = maxf(maxLateralError, absf(a.pos.x));
            // Small rudder corrections toward the centerline (the ground assistance holds the heading).
            float headingErr = wrapPi(heading);
            float yawCmd = -a.pos.x * 0.05f - headingErr * 3.0f;
            if (yawCmd > 0.35f) out.bits |= InYawRight;
            else if (yawCmd < -0.35f) out.bits |= InYawLeft;
            if (a.ias * kMsToKmh >= 160.0f) {
                rotationIas = a.ias * kMsToKmh;
                setStage(BotStage::Rotate);
            }
            break;
        }
        case BotStage::Rotate: {
            out.bits |= throttleKeys(sim, 1.0f);
            maxLateralError = maxf(maxLateralError, absf(a.pos.x));
            if (pitchAngle < 9.5f * kDegToRad) out.bits |= InPitchUp;
            float rollCmd = clampf(-bank * 2.0f, -1.0f, 1.0f);
            if (!a.weightOnWheels) out.bits |= digitize(a, a.stickPitch, rollCmd) & (InRollLeft | InRollRight);
            if (!a.wheelContact[0] && !a.wheelContact[1] && a.agl > 2.6f) {
                liftoffNorth = north;
                liftoffTime = m.clock;
                setStage(BotStage::ClimbOut);
            }
            break;
        }
        case BotStage::ClimbOut: {
            SteerRequest req;
            float climb = a.ias > 62.0f ? 0.15f : 0.07f; // shallow at first to build speed, then climb
            req.dir = normalize(Vec3{-a.pos.x * 0.0015f, climb, -1.0f});
            req.speed = 120.0f;
            req.maxG = 2.5f;
            req.maxBank = 25.0f * kDegToRad;
            req.throttleBias = 1.0f;
            ControlInput c = flyToward(a, req, control, dt);
            out.bits |= digitize(a, c.pitch, c.roll);
            out.bits |= throttleKeys(sim, 1.0f);
            if (!gearRequested && a.gearDown && a.agl > 12.0f && a.verticalSpeed > 1.0f) { out.bits |= InGear; gearRequested = true; }
            if (!flapsRequested && a.flapSetting == FlapSetting::Takeoff && a.agl > 60.0f && a.ias * kMsToKmh > 200.0f) { out.bits |= InFlaps; flapsRequested = true; }
            if ((gearRequested && flapsRequested && a.agl > 120.0f) || stageTime > 40.0f) setStage(BotStage::Combat);
            break;
        }
        case BotStage::Combat: {
            if (m.phase == MissionPhase::ReturnToBase) { setStage(BotStage::ToInitialPoint); break; }
            // Late gear / flap clean-up if the climb-out stage timed out.
            if (a.gearDown && !a.weightOnWheels && stageTime > 1.0f && !gearRequested) { out.bits |= InGear; gearRequested = true; }
            int target = -1;
            float best = 1e30f;
            for (int i = 1; i < kMaxAircraft; ++i) {
                if (!sim.enemyAlive(i)) continue;
                float d = distance(sim.aircraft[static_cast<size_t>(i)].pos, a.pos);
                // Strongly prefer aircraft that can still fly; wrecks on their way down need no more attention.
                if (!sim.enemyCanFly(i)) d += 20000.0f;
                if (d < best) { best = d; target = i; }
            }
            SteerRequest req;
            req.maxG = 6.0f;
            req.speed = 115.0f;
            req.throttleBias = 1.0f;
            bool fire = false, rocket = false;
            if (target < 0 || !fightEnabled || best > 15000.0f) {
                // Nothing to fight yet: head for the channel and hold there.
                Vec3 hold = enu(0.0f, 3200.0f, 600.0f);
                Vec3 to = hold - a.pos;
                if (length(Vec3{to.x, 0.0f, to.z}) < 700.0f) {
                    Vec3 tangent = normalizeOr(cross(Vec3{0.0f, 1.0f, 0.0f}, to), aircraftForward(a));
                    req.dir = tangent + to * (1.0f / 1200.0f);
                } else {
                    req.dir = to;
                }
                req.maxG = 3.0f;
                req.maxBank = 50.0f * kDegToRad;
                req.speed = 90.0f;
            } else {
                const Aircraft& t = sim.aircraft[static_cast<size_t>(target)];
                if (m.selectedTarget != target && tabTimer <= 0.0f) { out.bits |= InNextTarget; tabTimer = 0.4f; }
                Vec3 lead = t.pos;
                float tof = 0.0f;
                bool haveLead = sim.computeLead(a, t, lead, tof);
                Vec3 to = t.pos - a.pos;
                float range = length(to);
                Vec3 fwd = aircraftForward(a);
                float offNose = std::acos(clampf(dot(fwd, to / maxf(range, 1.0f)), -1.0f, 1.0f));
                bool manta = t.spec->type == AircraftType::Manta;
                if (range > 900.0f || !haveLead) {
                    // Pursue a point slightly ahead of the target.
                    req.dir = (t.pos + t.vel * minf(range / 300.0f, 4.0f)) - a.pos;
                } else {
                    req.dir = lead - a.pos;
                    req.aimNose = offNose < 35.0f * kDegToRad;
                    req.trackRate = true;
                    Vec3 toLead = lead - a.pos;
                    float leadDist = length(toLead);
                    float aimErr = std::acos(clampf(dot(fwd, toLead / maxf(leadDist, 1.0f)), -1.0f, 1.0f));
                    float cone = maxf(0.9f * kDegToRad, std::atan2(manta ? 5.0f : 2.8f, range));
                    if (range < 520.0f && aimErr < cone) fire = true;
                    if (useRockets && manta && a.rocketsLeft > 0 && range < 430.0f && range > 140.0f) {
                        // Unguided rocket solution: time to cover the range with the motor burning, then
                        // aim at the future target position raised by the gravity drop.
                        float closing = -dot(t.vel - a.vel, to / maxf(range, 1.0f));
                        float accel = kRocketDeltaV / kRocketBurnTime;
                        float tr = (-closing + std::sqrt(maxf(0.0f, closing * closing + 2.0f * accel * range))) / accel;
                        tr = minf(tr, 2.0f);
                        Vec3 rocketAim = t.pos + (t.vel - a.vel) * tr + Vec3{0.0f, 0.5f * kGravity * tr * tr, 0.0f};
                        Vec3 toAim = rocketAim - a.pos;
                        req.dir = toAim;
                        float rocketErr = std::acos(clampf(dot(fwd, normalize(toAim)), -1.0f, 1.0f));
                        fire = false;
                        if (rocketErr < 0.7f * kDegToRad && rocketTimer <= 0.0f) {
                            rocket = true;
                            rocketTimer = 1.2f;
                        }
                    }
                    // Do not overrun a slower target from behind.
                    bool behind = dot(aircraftForward(t), to) > 0.0f;
                    if (behind && range < 320.0f) {
                        req.speed = maxf(58.0f, t.ias + 4.0f);
                        req.throttleBias = 0.4f;
                    }
                }
                // Collision avoidance at very close range.
                if (range < (manta ? 150.0f : 95.0f)) {
                    req.dir = normalize(aircraftUp(a) * 0.9f + fwd * 0.3f - to * (1.0f / maxf(range, 1.0f)));
                    req.aimNose = false;
                    fire = false;
                }
                // Keep some energy.
                if (a.ias < 52.0f) { req.dir.y = minf(req.dir.y, 0.0f); req.maxG = 2.5f; }
            }
            for (int i = 1; i < kMaxAircraft; ++i) {
                Vec3 avoid;
                if (collisionAvoidance(a, sim.aircraft[static_cast<size_t>(i)], avoid)) {
                    req.dir = avoid;
                    req.aimNose = false;
                    req.maxG = 7.0f;
                    req.maxBank = kPi;
                    rocket = false;
                    break;
                }
            }
            if (surfaceThreat(sim, a, 90.0f)) {
                Vec3 fwd = aircraftForward(a);
                req.dir = normalize(Vec3{fwd.x, 0.55f, fwd.z});
                req.aimNose = false;
                req.maxG = 6.5f;
                fire = false;
            }
            ControlInput c = flyToward(a, req, control, dt);
            out.bits |= digitize(a, c.pitch, c.roll, c.yaw);
            out.bits |= throttleKeys(sim, c.throttle);
            if (fire) out.bits |= InFire;
            if (rocket) out.bits |= InRocket;
            break;
        }
        case BotStage::ToInitialPoint: {
            // Fly down one side of the extended centerline to a base point south of the field; the turn
            // onto the runway heading from there rolls out close to the centerline.
            if (patternSide == 0.0f) patternSide = a.pos.x >= 0.0f ? 1.0f : -1.0f;
            Vec3 ip = enu(patternSide * 1500.0f, -4300.0f, 300.0f);
            Vec3 to = ip - a.pos;
            SteerRequest req;
            req.dir = normalize(Vec3{to.x, 0.0f, to.z});
            req.dir.y = clampf((ip.y - a.pos.y) * 0.002f, -0.15f, 0.15f);
            req.speed = 78.0f;
            req.maxG = 2.5f;
            req.maxBank = 40.0f * kDegToRad;
            req.throttleBias = 0.55f;
            // The last kill often ends in a dive: recover from it first, with the same firm pull-up the
            // combat stage uses, before settling into the gentle turns of the approach.
            if (surfaceThreat(sim, a, 120.0f) || (a.verticalSpeed < -22.0f && a.agl < 700.0f)) {
                Vec3 fwd = aircraftForward(a);
                req.dir = normalize(Vec3{fwd.x, 0.55f, fwd.z});
                req.maxG = 6.5f;
                req.maxBank = kPi;
                req.throttleBias = 0.8f;
            }
            ControlInput c = flyToward(a, req, control, dt);
            out.bits |= digitize(a, c.pitch, c.roll);
            out.bits |= throttleKeys(sim, c.throttle);
            if (length(Vec3{to.x, 0.0f, to.z}) < 300.0f) setStage(BotStage::Final);
            break;
        }
        case BotStage::Final: {
            const float aimNorth = -kRunwayHalfLength + 140.0f; // touchdown aim point just past the numbers
            float d = aimNorth - north;                         // distance to go
            const float slope = std::tan(3.4f * kDegToRad);
            auto pathAlt = [&](float dist) { return minf(300.0f, kRunwayAltitude + 2.0f + maxf(0.0f, dist) * slope); };
            float look = clampf(d * 0.5f, 220.0f, 650.0f);
            Vec3 aim = enu(0.0f, north + look, pathAlt(d - look));
            // Correct the vertical error directly so that the aircraft settles on the glide path.
            float altErr = pathAlt(d) - a.pos.y;
            SteerRequest req;
            req.dir = aim - a.pos;
            req.dir.y += altErr * 1.2f;
            bool configured = d < 3300.0f;
            req.speed = configured ? 43.0f : 72.0f;
            req.maxG = 2.0f;
            req.maxBank = (d < 1500.0f ? 15.0f : (configured ? 25.0f : 38.0f)) * kDegToRad;
            // Gentle, damped line-up: with keys and landing flaps at approach speed a firm correction overshoots.
            req.headingGain = 0.9f;
            req.turnLead = 0.9f;
            req.throttleBias = configured ? 0.42f : 0.5f;
            ControlInput c = flyToward(a, req, control, dt);
            out.bits |= digitize(a, c.pitch, c.roll);
            out.bits |= throttleKeys(sim, c.throttle);
            if (configured && !landingConfigDone && stageTime > 0.5f) {
                if (!a.gearDown) out.bits |= InGear;
                else if (a.flapSetting != FlapSetting::Landing) { out.bits |= InFlaps; }
                else landingConfigDone = true;
                stageTime = 0.0f; // one key press at a time
            }
            float wheelHeight = a.agl - 1.9f;
            if (d < 400.0f && wheelHeight < 7.0f) setStage(BotStage::Flare);
            // Missed the runway entirely: go around via the initial point.
            if (d < -900.0f) { landingConfigDone = false; patternSide = 0.0f; setStage(BotStage::ToInitialPoint); }
            break;
        }
        case BotStage::Flare: {
            float wheelHeight = a.agl - 1.9f;
            // A little power is kept until the wheels are close to the runway.
            out.bits |= throttleKeys(sim, wheelHeight > 1.2f ? 0.22f : 0.0f);
            // Hold a sink rate that shrinks toward the ground and raise the nose toward the landing attitude.
            float sinkTarget = -clampf(wheelHeight * 0.55f, 0.35f, 2.4f);
            // The nose comes up only as the speed bleeds off, which avoids ballooning.
            float maxPitch = lerpf(3.0f, 10.5f, saturate((150.0f - a.ias * kMsToKmh) / 22.0f)) * kDegToRad;
            float pitchTarget = clampf(5.5f * kDegToRad + (sinkTarget - a.verticalSpeed) * 0.045f, 1.5f * kDegToRad, maxPitch);
            float pitchCmd = clampf((pitchTarget - pitchAngle) * 5.0f - a.omega.x * 0.9f, -1.0f, 1.0f);
            float headingErr = wrapPi(heading);
            float bankTarget = clampf(-a.pos.x * 0.012f - headingErr * 1.2f, -0.10f, 0.10f);
            float rollCmd = clampf((bankTarget - bank) * 3.0f + a.omega.z * 0.5f, -1.0f, 1.0f);
            out.bits |= digitize(a, pitchCmd, rollCmd);
            if (a.wheelContact[0] || a.wheelContact[1]) setStage(BotStage::Rollout);
            if (stageTime > 30.0f) setStage(BotStage::Rollout);
            break;
        }
        case BotStage::Rollout: {
            out.bits |= throttleKeys(sim, 0.0f);
            if (a.weightOnWheels) {
                out.bits |= InBrake;
                float headingErr = wrapPi(heading);
                float yawCmd = -a.pos.x * 0.04f - headingErr * 3.0f;
                if (yawCmd > 0.4f) out.bits |= InYawRight;
                else if (yawCmd < -0.4f) out.bits |= InYawLeft;
            } else {
                // Bounced: hold the landing attitude and let it settle.
                float pitchCmd = clampf((7.0f * kDegToRad - pitchAngle) * 5.0f - a.omega.x * 0.9f, -1.0f, 1.0f);
                float rollCmd = clampf(-bank * 3.0f + a.omega.z * 0.5f, -1.0f, 1.0f);
                out.bits |= digitize(a, pitchCmd, rollCmd);
            }
            break;
        }
        default: break;
    }
    return out;
}

} // namespace bw
