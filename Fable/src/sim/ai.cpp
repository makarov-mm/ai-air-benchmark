// BREAKWATER - enemy AI: explicit state machines for the Viper fighters and the Manta strike aircraft.
//
// States and their entry / exit conditions (fighters):
//   Patrol       fly the briefed heading or loiter; exit to Approach when the target is seen within contact range.
//   Approach     position for a pass (crossing attack for the lead, stern conversion otherwise);
//                exit to Attack inside 1,000 m with the target in the forward hemisphere.
//   Attack       lead pursuit with short gun bursts; exit to Break at minimum range or after a time limit,
//                to Extend when the target is far off the nose, to Regroup when sight is lost, to Evade when threatened.
//   Break        timed hard turn away after a pass (the lead climbs away on its first pass); exit to Extend.
//   Evade        defensive jinking while the target sits behind with its nose on; exit to Extend or Attack.
//   Extend       timed straight run to regain separation and energy; exit to Approach.
//   Regroup      no sight of the target: search around the last known position (escort: rejoin the strike aircraft).
//   TerrainAvoid wings level climb whenever the predicted flight path comes too close to the surface; returns to the previous state.
//   Disabled     the aircraft can no longer fight (engine dead or structure lost).
// The strike aircraft uses Patrol (route and offshore orbit), Evade (banks away under fire), TerrainAvoid and Disabled.
#include "sim/ai.h"

namespace bw {

const char* aiStateName(AiState s) {
    switch (s) {
        case AiState::Inactive: return "INACTIVE";
        case AiState::Patrol: return "PATROL";
        case AiState::Approach: return "APPROACH";
        case AiState::Attack: return "ATTACK";
        case AiState::Break: return "BREAK";
        case AiState::Evade: return "EVADE";
        case AiState::Extend: return "EXTEND";
        case AiState::Regroup: return "REGROUP";
        case AiState::TerrainAvoid: return "TERRAIN";
        case AiState::Disabled: return "DISABLED";
        default: return "?";
    }
}

Vec3 strikeRouteDirection() {
    // From the nominal spawn toward the harbor: a south-westerly track.
    Vec3 from = enu(1900.0f, 9600.0f, 0.0f), to = enu(-1500.0f, 2600.0f, 0.0f);
    return normalize(to - from);
}
Vec3 strikeOrbitCenter() { return enu(-250.0f, 3750.0f, kStrikeOrbitAltitude); }

// Longest range at which a fighter pilot opens fire from behind the target, and in a frontal pass.
constexpr float kGunRange = 420.0f;
constexpr float kFrontalGunRange = 600.0f;

// -------------------------------------------------------------------------------------------------
// Flight controller
// -------------------------------------------------------------------------------------------------
ControlInput flyToward(const Aircraft& a, const SteerRequest& req, FlightControlState& state, float dt) {
    ControlInput out;
    float& loadIntegral = state.loadIntegral;
    Vec3 fwd = aircraftForward(a), up = aircraftUp(a), right = aircraftRight(a);
    float speed = maxf(a.tas, 25.0f);
    Vec3 vhat = normalizeOr(a.vel, fwd);
    Vec3 ref = req.aimNose ? fwd : vhat;
    Vec3 d = normalizeOr(req.dir, fwd);

    // Gun tracking follows a moving aim point with the matching turn rate instead of trailing behind it: the
    // angular rate of the requested direction is measured from tick to tick and smoothed over about 0.15 s.
    Vec3 dirRate{};
    if (req.aimNose && req.trackRate) {
        if (state.dirValid) {
            Vec3 raw = (d - state.prevDir) / dt;
            raw = raw - d * dot(raw, d);
            if (lengthSq(raw) > 0.8f * 0.8f) raw = Vec3{}; // the aim point jumped (new target or a new estimate); not a rate
            state.dirRate = lerp(state.dirRate, raw, minf(dt / 0.15f, 1.0f));
        } else {
            state.dirRate = Vec3{};
        }
        state.prevDir = d;
        state.dirValid = true;
        dirRate = state.dirRate;
    } else {
        state.dirValid = false;
        state.dirRate = Vec3{};
    }

    // Available load factor from the wing at the current dynamic pressure.
    float clMax = 1.32f + 0.75f * a.flapPos;
    float liftLimit = 0.92f * a.dynamicPressure * a.spec->wingArea * clMax / (a.spec->mass * kGravity);
    float gAvail = clampf(minf(req.maxG, liftLimit), 0.6f, 9.0f);

    Vec3 aPerp{};
    Vec3 aRate{}; // part of aPerp that follows the motion of the aim point
    const Vec3 worldUp{0.0f, 1.0f, 0.0f};
    Vec3 upPerp = worldUp - vhat * vhat.y;
    float upLen = length(upPerp);
    upPerp = upLen > 1e-3f ? upPerp / upLen : up;
    bool navMode = req.maxBank < 3.0f;
    // A large reversal close to the surface is flown as a level (or climbing) turn, never as a split-S.
    bool lowReversal = !navMode && a.agl < 700.0f && dot(d, ref) < -0.25f;
    if (navMode || lowReversal) {
        // Heading and flight-path-angle control: sideways acceleration limited by the bank limit,
        // vertical acceleration from the flight path angle error.
        Vec3 vh = normalizeOr(Vec3{vhat.x, 0.0f, vhat.z}, normalizeOr(Vec3{fwd.x, 0.0f, fwd.z}, Vec3{0.0f, 0.0f, -1.0f}));
        Vec3 rightH = cross(vh, worldUp);
        Vec3 dh{d.x, 0.0f, d.z};
        float headingErr = 0.0f;
        if (lengthSq(dh) > 1e-8f) headingErr = std::atan2(dot(dh, rightH), dot(dh, vh)); // positive: turn right
        float bankLimit = navMode ? req.maxBank : 72.0f * kDegToRad;
        float latLimit = minf(kGravity * std::tan(bankLimit), gAvail * kGravity);
        float headingGain = navMode ? req.headingGain : 1.5f;
        if (navMode && req.turnLead > 0.0f) {
            // The turn that is already under way keeps changing the heading while the bank is taken off.
            float turnRateNow = kGravity * std::tan(clampf(std::asin(clampf(-right.y, -1.0f, 1.0f)), -1.2f, 1.2f)) / speed;
            headingErr -= turnRateNow * req.turnLead;
        }
        float latAcc = clampf(headingErr * headingGain * speed, -latLimit, latLimit);
        float gamma = std::asin(clampf(vhat.y, -1.0f, 1.0f));
        float gammaDes = std::asin(clampf(d.y, -1.0f, 1.0f));
        if (lowReversal) gammaDes = maxf(gammaDes, 0.03f);
        float vertAcc = clampf((gammaDes - gamma) * 1.3f * speed, -0.7f * kGravity, maxf(0.12f, gAvail - 1.0f) * kGravity);
        aPerp = rightH * latAcc + upPerp * vertAcc;
    } else {
        Vec3 err = d - ref * dot(d, ref);
        float errLen = length(err);
        float angle = std::atan2(errLen, dot(d, ref));
        float turnRateMax = gAvail * kGravity / speed;
        float gain = req.aimNose ? 2.6f : 1.7f;
        float turnRate = minf(angle * gain, turnRateMax);
        if (errLen > 1e-5f) aPerp = err * (turnRate * speed / errLen);
        aRate = (dirRate - vhat * dot(dirRate, vhat)) * speed;
        float rateLen = length(aRate), rateMax = turnRateMax * speed;
        if (rateLen > rateMax) aRate = aRate * (rateMax / rateLen);
        aPerp += aRate;
        float perpLen = length(aPerp);
        if (perpLen > rateMax) aPerp = aPerp * (rateMax / perpLen);
    }
    // Lift must also carry the weight component perpendicular to the flight path.
    Vec3 gComp = Vec3{0.0f, kGravity, 0.0f} - vhat * (kGravity * vhat.y);
    Vec3 lift = aPerp + gComp;
    float liftLen = length(lift);
    float n = minf(liftLen / kGravity, gAvail);

    float rollErr = 0.0f;
    if (liftLen > 0.12f * kGravity) rollErr = std::atan2(dot(lift, right), dot(lift, up));
    // Gentle version of the same bank for gun tracking: small pointing errors are flown out with a shallow,
    // coordinated bank (a turn rate of about one error angle per second) instead of a skid on the rudder alone.
    Vec3 softLift = (aPerp - aRate) * 0.4f + aRate + gComp;
    float softErr = std::atan2(dot(softLift, right), dot(softLift, up));
    float rollRateRight = -a.omega.z;
    out.roll = clampf(rollErr * 2.6f - rollRateRight * 0.45f, -1.0f, 1.0f);

    // Fine gun tracking weight: when the nose is already close to the aim point the nose is steered
    // directly with pitch and rudder instead of re-banking for every small correction.
    float fine = 0.0f, ep = 0.0f, ey = 0.0f;
    if (req.aimNose) {
        Vec3 db = rotateInv(a.rot, d);
        if (db.z < 0.0f) {
            ep = std::atan2(db.y, -db.z); // positive: aim point above the nose
            ey = std::atan2(db.x, -db.z); // positive: aim point right of the nose
            float total = std::sqrt(ep * ep + ey * ey);
            fine = 1.0f - smoothstep(6.0f * kDegToRad, 13.0f * kDegToRad, total);
        }
    }

    // Coarse loop: pull only as far as the lift vector points the right way.
    const float aoaLimit = 13.0f * kDegToRad;
    float align = maxf(0.0f, std::cos(rollErr));
    float nTarget = n * align + 0.25f * (1.0f - align);
    float e = nTarget - a.loadFactor;
    loadIntegral = clampf(loadIntegral + e * 0.55f * dt * (1.0f - fine), -0.45f, 0.95f);
    float pitch = e * 0.16f + loadIntegral - a.omega.x * 0.22f;
    if (a.aoa > aoaLimit) {
        // Angle of attack protection: back off before the stall.
        pitch -= (a.aoa - aoaLimit) * 7.0f;
        loadIntegral = minf(loadIntegral, loadIntegral - (a.aoa - aoaLimit) * 2.0f * dt);
    }
    out.pitch = clampf(pitch, -1.0f, 1.0f);
    out.yaw = 0.0f;

    if (fine > 0.0f) {
        // Proportional plus derivative control of the pointing error, with a slow integral for trim.
        float epDot = state.fineValid ? clampf((ep - state.prevPitchErr) / dt, -2.5f, 2.5f) : 0.0f;
        float eyDot = state.fineValid ? clampf((ey - state.prevYawErr) / dt, -2.5f, 2.5f) : 0.0f;
        state.prevPitchErr = ep;
        state.prevYawErr = ey;
        state.fineValid = true;
        // Gains are scheduled with dynamic pressure so that the response stays well damped at any speed.
        float sched = clampf(5200.0f / maxf(a.dynamicPressure, 800.0f), 0.45f, 2.0f);
        // Load factor that the motion of the aim point asks for (1 g against a target that flies straight).
        float nRate = minf(length(aRate + gComp) / kGravity, gAvail);
        float eRate = nRate - a.loadFactor;
        float finePitch = loadIntegral + eRate * 0.16f + (ep * 8.5f + epDot * 0.95f) * sched;
        if (a.aoa > aoaLimit) finePitch -= (a.aoa - aoaLimit) * 7.0f;
        out.pitch = clampf(lerpf(out.pitch, finePitch, fine), -1.0f, 1.0f);
        loadIntegral = clampf(loadIntegral + (ep * 2.0f + eRate * 0.55f) * dt * fine, -0.45f, 0.95f);
        // The rudder needs a small standing deflection against the propeller effects; the integral finds it.
        state.yawIntegral = clampf(state.yawIntegral + ey * 3.0f * dt * fine, -0.45f, 0.45f);
        out.yaw = clampf(((ey * 9.0f + eyDot * 1.1f) * sched + state.yawIntegral) * fine, -1.0f, 1.0f);
        // Full bank toward the aim point only for lateral errors that the rudder cannot take out; below that the
        // shallow bank is used, so the wings never stay tilted and drag the nose away in a slow turn.
        float rollScale = lerpf(1.0f, smoothstep(1.5f * kDegToRad, 6.0f * kDegToRad, absf(ey)), fine);
        out.roll = clampf(lerpf(softErr, rollErr, rollScale) * 2.6f - rollRateRight * 0.45f, -1.0f, 1.0f);
    } else {
        state.fineValid = false;
        state.yawIntegral = 0.0f;
    }
    out.throttle = clampf(req.throttleBias + (req.speed - a.ias) * 0.07f, 0.0f, 1.0f);
    return out;
}

bool collisionAvoidance(const Aircraft& self, const Aircraft& other, Vec3& avoidDir) {
    if (!other.active()) return false;
    Vec3 r = other.pos - self.pos;
    float dist = length(r);
    if (dist > 700.0f) return false;
    Vec3 v = other.vel - self.vel;
    float v2 = lengthSq(v);
    if (v2 < 1.0f) return false;
    float tCpa = -dot(r, v) / v2;
    if (tCpa <= 0.0f || tCpa > 2.2f) return false;
    Vec3 miss = r + v * tCpa; // where the other aircraft is relative to me at the closest approach
    float safe = self.spec->boundingRadius + other.spec->boundingRadius + 22.0f;
    if (lengthSq(miss) > safe * safe) return false;
    Vec3 fwd = aircraftForward(self);
    Vec3 away = miss - fwd * dot(miss, fwd);
    float al = length(away);
    Vec3 side = al > 2.0f ? away * (-1.0f / al) : aircraftUp(self);
    // Favor going over the top when the geometry does not say otherwise.
    avoidDir = normalize(fwd * 0.35f + side + Vec3{0.0f, 0.25f, 0.0f});
    return true;
}

void aiSetState(AiPilot& p, AiState s) {
    if (p.state == s) return;
    p.state = s;
    p.stateTime = 0.0f;
    p.reaction = 0.0f;
    // Every attack run starts with a new aiming bias (triangular distribution, in units of the bias angle).
    if (s == AiState::Attack) {
        p.aimBias = Vec3{p.rng.range(-1.0f, 1.0f) + p.rng.range(-1.0f, 1.0f), p.rng.range(-1.0f, 1.0f) + p.rng.range(-1.0f, 1.0f), 0.0f};
        p.burstsThisRun = 0;
        p.inRangeTime = 0.0f;
    }
}

void aiInit(AiPilot& p, AiRole role, uint32_t seed) {
    p = AiPilot{};
    p.role = role;
    p.rng.reseed(seed);
    p.state = AiState::Patrol;
    // Stagger decisions and perception so that aircraft never maneuver in perfect synchrony.
    p.decisionTimer = p.rng.range(0.02f, 0.3f);
    p.perceptionTimer = p.rng.range(0.02f, 0.3f);
    p.aimPhase = p.rng.range(0.0f, 20.0f);
    p.breakSign = p.rng.next01() < 0.5f ? -1.0f : 1.0f;
    p.maxG = role == AiRole::Strike ? 2.6f : 5.2f;
    p.firstPassDelay = role == AiRole::Wingman ? 5.0f : 0.0f;
    p.formationOffset = Vec3{280.0f, 130.0f, 250.0f};
}

namespace {

struct Geometry {
    float range = 0.0f;
    Vec3 dirToTarget;
    float offNose = 0.0f;        // angle of the target off my nose
    float targetOffNose = 0.0f;  // angle of me off the target's nose
    bool behindTarget = false;   // I am in the target's rear hemisphere
    bool targetBehindMe = false; // the target is in my rear hemisphere
};

Geometry computeGeometry(const Aircraft& a, const Aircraft& t) {
    Geometry g;
    Vec3 to = t.pos - a.pos;
    g.range = length(to);
    g.dirToTarget = g.range > 1.0f ? to / g.range : aircraftForward(a);
    Vec3 myFwd = aircraftForward(a), tFwd = aircraftForward(t);
    g.offNose = std::acos(clampf(dot(myFwd, g.dirToTarget), -1.0f, 1.0f));
    g.targetOffNose = std::acos(clampf(dot(tFwd, -g.dirToTarget), -1.0f, 1.0f));
    g.behindTarget = dot(tFwd, g.dirToTarget) > 0.2f;
    g.targetBehindMe = dot(myFwd, g.dirToTarget) < -0.2f;
    return g;
}

bool playerAirborne(const Sim& sim) {
    const Aircraft& p = sim.player();
    return p.active() && !p.weightOnWheels && p.airborneTime > 1.5f && p.agl > 6.0f;
}

// Keeps a steering direction inside the patrol area and below the ceiling.
Vec3 keepInArea(const Aircraft& a, Vec3 dir) {
    float east = a.pos.x - kPatrolCenterEast, north = -a.pos.z - kPatrolCenterNorth;
    float r = std::sqrt(east * east + north * north);
    float w = smoothstep(9800.0f, 10800.0f, r);
    if (w > 0.0f) {
        Vec3 inward = normalize(Vec3{-east, 0.0f, north});
        dir = normalize(lerp(normalizeOr(dir, inward), inward, w));
    }
    float cw = smoothstep(3300.0f, 3700.0f, a.pos.y);
    if (cw > 0.0f) {
        dir.y = lerpf(dir.y, -0.25f, cw);
        dir = normalize(dir);
    }
    return dir;
}

// True when the predicted flight path comes too close to the terrain or the sea.
bool terrainThreat(const Sim& sim, const Aircraft& a, float margin) {
    const World& w = sim.world();
    Vec3 v = a.vel;
    float speed = length(v);
    if (speed < 10.0f) return false;
    const float lookTimes[3] = {1.5f, 3.0f, 5.0f};
    for (float t : lookTimes) {
        Vec3 p = a.pos + v * t;
        float ground = w.surfaceHeight(p.x, p.z);
        if (p.y < ground + margin) return true;
    }
    Vec3 h{v.x, 0.0f, v.z};
    float hl = length(h);
    if (hl > 1.0f) {
        float maxAhead = w.maxHeightAlong(a.pos, h / hl, speed * 6.0f, 6);
        if (a.pos.y < maxAhead + margin * 0.8f && a.vel.y < 3.0f) return true;
    }
    return false;
}

// Angular rate of the line of sight from a to t (rad/s).
float lineOfSightRate(const Aircraft& a, const Aircraft& t) {
    Vec3 rel = t.pos - a.pos;
    return length(cross(rel, t.vel - a.vel)) / maxf(lengthSq(rel), 1.0f);
}

bool friendlyInLine(const Sim& sim, int slot, float range) {
    const Aircraft& a = sim.aircraft[static_cast<size_t>(slot)];
    Vec3 fwd = aircraftForward(a);
    for (int i = 1; i < kMaxAircraft; ++i) {
        if (i == slot) continue;
        const Aircraft& f = sim.aircraft[static_cast<size_t>(i)];
        if (!f.active() || f.team != a.team) continue;
        Vec3 to = f.pos - a.pos;
        float d = length(to);
        if (d < 1.0f || d > range + 150.0f) continue;
        if (dot(to / d, fwd) > 0.9945f) return true; // within about six degrees of the gun line
    }
    return false;
}

void updatePerception(Sim& sim, int slot, AiPilot& p, const Aircraft& a, const Aircraft& t, float dt) {
    p.perceptionTimer -= dt;
    if (p.perceptionTimer > 0.0f) {
        if (!p.seesTarget) p.blindTime += dt;
        return;
    }
    p.perceptionTimer = 0.24f + 0.02f * static_cast<float>(slot);
    bool visible = t.active() && distance(a.pos, t.pos) < 7000.0f && sim.world().canSee(a.pos, t.pos, sim.cloudTime());
    if (visible) {
        p.seesTarget = true;
        p.lastSeenTime = sim.simTime;
        p.lastKnownPos = t.pos;
        p.lastKnownVel = t.vel;
        p.blindTime = 0.0f;
    } else {
        p.seesTarget = false;
        p.blindTime += 0.24f;
    }
}

// Gun handling: short bursts once the firing solution has been valid for the reaction time.
void updateGunnery(Sim& sim, int slot, AiPilot& p, Aircraft& a, const Aircraft& t, const Geometry& g, Vec3 aimPoint, float dt) {
    a.input.fire = false;
    if (sim.testNoEnemyFire || a.spec->gunCount == 0) return;
    p.burstCooldown = maxf(0.0f, p.burstCooldown - dt);
    bool hasAmmo = false;
    for (int i = 0; i < a.spec->gunCount; ++i) hasAmmo = hasAmmo || a.ammo[i] > 0;
    if (p.burstTime > 0.0f) {
        p.burstTime -= dt;
        a.input.fire = hasAmmo;
        if (p.burstTime <= 0.0f) p.burstCooldown = p.rng.range(1.4f, 2.8f);
        return;
    }
    // The pilot fires when the nose is on the point he believes is correct (which includes his aim error).
    Vec3 toLead = aimPoint - a.pos;
    float dist = length(toLead);
    float aimErr = dist > 1.0f ? std::acos(clampf(dot(aircraftForward(a), toLead / dist), -1.0f, 1.0f)) : 1.0f;
    p.lastAimError = aimErr;
    // From behind, a steady target is shot at only with the nose settled on the aim point, inside kGunRange.
    // In a frontal pass the range closes within a second or two, so the pilot opens fire earlier and less
    // precisely. Against a target that crosses the nose he takes a snap shot within a wider cone; most of those
    // rounds pass behind or ahead.
    float losRate = lineOfSightRate(a, t);
    float range = maxf(g.range, 60.0f);
    float cone = g.behindTarget ? clampf(std::atan2(2.5f, range), 0.3f * kDegToRad, 1.0f * kDegToRad)
                                : clampf(std::atan2(9.0f, range), 0.9f * kDegToRad, 2.0f * kDegToRad);
    cone += minf(losRate * 0.30f, 2.0f * kDegToRad);
    float maxRange = g.behindTarget ? kGunRange : kFrontalGunRange;
    bool solution = p.seesTarget && playerAirborne(sim) && t.flyable() && g.range < maxRange && g.range > 90.0f &&
                    aimErr < cone && p.burstCooldown <= 0.0f && hasAmmo && !friendlyInLine(sim, slot, g.range);
    if (solution) {
        p.reaction += dt;
        if (p.reaction > 0.30f) {
            // Four to six rounds from the two guns: a single burst cannot destroy an undamaged wing or tail.
            p.burstTime = p.rng.range(0.17f, 0.25f);
            p.reaction = 0.0f;
            ++p.burstsThisRun;
            a.input.fire = true;
        }
    } else {
        p.reaction = maxf(0.0f, p.reaction - dt * 2.0f);
    }
}

Vec3 aimErrorOffset(const AiPilot& p, Vec3 from, Vec3 aimPoint, float simTime, float scale) {
    // The pilot's estimate of the lead point is wrong by a slowly drifting error plus a bias that is new for
    // every attack run: about 0.5 degrees (root mean square) sideways and 0.35 degrees vertically from behind
    // a target that flies straight. 'scale' enlarges the error for a frontal pass and for a target that crosses
    // the nose. The offset is perpendicular to the line of sight and proportional to the range.
    Vec3 los = aimPoint - from;
    float range = length(los);
    if (range < 1.0f) return Vec3{};
    los = los / range;
    Vec3 side = normalizeOr(cross(los, Vec3{0.0f, 1.0f, 0.0f}), Vec3{1.0f, 0.0f, 0.0f});
    Vec3 up = cross(side, los);
    float ph = simTime * 0.9f + p.aimPhase;
    float ex = std::sin(ph) * 0.6f + std::sin(ph * 2.3f + 1.3f) * 0.4f;
    float ey = std::sin(ph * 1.4f + 2.1f) * 0.6f + std::sin(ph * 3.1f + 0.4f) * 0.4f;
    const float drift = 0.6f * kDegToRad * scale, bias = 0.45f * kDegToRad * scale;
    float sx = (ex * drift + p.aimBias.x * bias) * range;
    float sy = (ey * drift + p.aimBias.y * bias) * 0.7f * range;
    return side * sx + up * sy;
}

void enterBreak(AiPilot& p, const Aircraft& a, const Geometry& g, bool climbAway) {
    aiSetState(p, AiState::Break);
    p.holdTime = p.rng.range(2.4f, 3.8f);
    p.breakSign = p.rng.next01() < 0.5f ? -1.0f : 1.0f;
    p.climbBias = climbAway ? 0.65f : p.rng.range(-0.25f, 0.45f);
    Vec3 side = normalizeOr(cross(g.dirToTarget, Vec3{0.0f, 1.0f, 0.0f}), aircraftRight(a));
    p.steerDir = normalize(side * p.breakSign + Vec3{0.0f, p.climbBias, 0.0f} - g.dirToTarget * 0.15f);
    ++p.passes;
}

void enterExtend(AiPilot& p, const Aircraft& a, const Aircraft& t) {
    aiSetState(p, AiState::Extend);
    p.holdTime = p.rng.range(2.6f, 4.6f);
    Vec3 away = a.pos - t.pos;
    away.y = 0.0f;
    away = normalizeOr(away, aircraftForward(a));
    // Blend with the current heading so that the extension does not start with another hard turn.
    Vec3 h = aircraftForward(a);
    h.y = 0.0f;
    p.steerDir = normalize(away * 0.6f + normalizeOr(h, away) * 0.4f + Vec3{0.0f, a.ias > 95.0f ? 0.22f : 0.04f, 0.0f});
}

void updateFighter(Sim& sim, int slot, AiPilot& p, Aircraft& a, float dt) {
    const Aircraft& t = sim.player();
    const World& world = sim.world();
    Geometry g = computeGeometry(a, t);
    p.lastRange = g.range;
    updatePerception(sim, slot, p, a, t, dt);
    p.stateTime += dt;

    SteerRequest req;
    req.maxG = p.maxG;
    req.speed = 108.0f;
    req.throttleBias = 0.85f;
    Vec3 leadPoint = t.pos;
    Vec3 gunAim = t.pos;
    bool wantGuns = false;

    // ---- Overrides common to all fighter states ----
    bool controllable = a.flyable();
    bool engineDead = componentHealth(a, CompEngine0) <= 0.0f;
    if (!controllable || engineDead) aiSetState(p, AiState::Disabled);
    if (p.state != AiState::Disabled && p.state != AiState::TerrainAvoid && terrainThreat(sim, a, 110.0f)) {
        p.resumeState = p.state == AiState::Attack ? AiState::Extend : p.state;
        aiSetState(p, AiState::TerrainAvoid);
    }

    // ---- Decisions (staggered) ----
    p.decisionTimer -= dt;
    bool decide = p.decisionTimer <= 0.0f;
    if (decide) p.decisionTimer = 0.16f + 0.03f * static_cast<float>(slot);

    bool targetFlying = t.active() && t.state == AircraftState::Flying && !t.wrecked;
    bool threatened = targetFlying && g.range < 650.0f && g.targetOffNose < 22.0f * kDegToRad && g.targetBehindMe && playerAirborne(sim);
    const Aircraft* strike = nullptr;
    for (int i = 1; i < kMaxAircraft; ++i) {
        const Aircraft& o = sim.aircraft[static_cast<size_t>(i)];
        if (o.active() && o.spec->type == AircraftType::Manta && o.flyable()) strike = &o;
    }

    switch (p.state) {
        case AiState::Patrol: {
            // Hold the briefed southerly heading in formation until contact, or loiter over the channel.
            Vec3 dir = headingDir(kPi);
            if (p.role == AiRole::Escort || sim.simTime - p.lastSeenTime > 30.0f) {
                Vec3 to = enu(0.0f, 3600.0f, 800.0f) - a.pos;
                dir = normalizeOr(to, dir);
            }
            dir.y = clampf((p.role == AiRole::Wingman ? 860.0f : 720.0f) - a.pos.y, -80.0f, 80.0f) * 0.002f;
            req.dir = dir;
            req.speed = 320.0f * kKmhToMs;
            req.maxG = 3.0f;
            req.throttleBias = 0.62f;
            if (decide && targetFlying && p.seesTarget && g.range < 4200.0f && p.stateTime >= p.firstPassDelay) aiSetState(p, AiState::Approach);
            if (decide && targetFlying && g.range < 900.0f) aiSetState(p, AiState::Approach);
            break;
        }
        case AiState::Approach: {
            float leadTime = minf(g.range / 260.0f, 5.0f);
            Vec3 predicted = t.pos + t.vel * leadTime;
            Vec3 aim;
            if (p.role == AiRole::Lead && p.passes == 0) {
                // Opening crossing attack: arrive from the beam.
                Vec3 side = normalizeOr(cross(g.dirToTarget, Vec3{0.0f, 1.0f, 0.0f}), aircraftRight(a));
                aim = predicted + side * minf(380.0f, g.range * 0.28f);
            } else {
                // Stern conversion: head for a point behind the target, from a different altitude.
                Vec3 tFwd = aircraftForward(t);
                float alt = (slot % 2 == 0) ? 140.0f : -110.0f;
                float back = minf(480.0f, g.range * 0.5f);
                aim = predicted - tFwd * back + Vec3{0.0f, alt * saturate(g.range / 900.0f), 0.0f};
                if (aim.y < world.surfaceHeight(aim.x, aim.z) + 160.0f) aim.y = world.surfaceHeight(aim.x, aim.z) + 160.0f;
            }
            req.dir = aim - a.pos;
            // The opening pass is flown at cruise power; later approaches use enough speed to catch a target that runs.
            req.speed = p.passes == 0 ? 112.0f : clampf(t.ias + 38.0f, 112.0f, 138.0f);
            if (decide) {
                if (!p.seesTarget && p.blindTime > 2.5f) aiSetState(p, AiState::Regroup);
                else if (threatened) aiSetState(p, AiState::Evade);
                else if (g.range < (p.passes == 0 ? 1500.0f : 1000.0f) && g.offNose < 65.0f * kDegToRad) aiSetState(p, AiState::Attack);
                // An approach that no longer gains on the target is broken off and set up again; a chase that still
                // closes the range may take longer.
                else if ((p.stateTime > 22.0f && -dot(t.vel - a.vel, g.dirToTarget) < 8.0f) || p.stateTime > 60.0f) enterExtend(p, a, t);
            }
            break;
        }
        case AiState::Attack: {
            float tof = 0.0f;
            if (!sim.computeLead(a, t, leadPoint, tof)) leadPoint = t.pos;
            Vec3 aim = leadPoint;
            if (!sim.testNoAimError) {
                // The estimate is worst in a frontal pass and gets worse the faster the target crosses the nose:
                // a player who turns hard is much harder to hit than one who flies straight.
                float scale = (g.behindTarget ? 1.0f : 2.5f) * (1.0f + 2.5f * lineOfSightRate(a, t));
                aim += aimErrorOffset(p, a.pos, aim, sim.simTime, scale);
            }
            gunAim = aim;
            req.dir = aim - a.pos;
            req.aimNose = g.range < 1100.0f;
            req.trackRate = true;
            req.maxG = p.maxG;
            if (g.behindTarget) {
                // Tail chase: close quickly from far behind, then settle to a small overtake so that a slower
                // target is not overshot.
                float overtake = lerpf(6.0f, 42.0f, smoothstep(300.0f, 650.0f, g.range));
                req.speed = clampf(t.ias + overtake, 60.0f, 138.0f);
                if (g.range > 500.0f) req.throttleBias = 1.0f;
            } else {
                req.speed = 112.0f;
            }
            wantGuns = true;
            // Time inside gun range since the last burst (or since the range closed).
            if (g.range < kGunRange) p.inRangeTime = a.input.fire ? 0.0f : p.inRangeTime + dt;
            if (decide) {
                bool headOn = g.targetOffNose < 40.0f * kDegToRad && !g.behindTarget;
                float minRange = headOn ? 330.0f : 170.0f;
                if (g.range < minRange) enterBreak(p, a, g, p.role == AiRole::Lead && p.passes == 0);
                // A run ends after five bursts at the latest; the pauses between the bursts give the target time to react.
                else if (p.burstsThisRun >= 5 && p.burstTime <= 0.0f) enterBreak(p, a, g, false);
                else if (threatened) aiSetState(p, AiState::Evade);
                else if (!p.seesTarget && p.blindTime > 2.5f) aiSetState(p, AiState::Regroup);
                else if (g.offNose > 105.0f * kDegToRad && p.stateTime > 1.5f) enterExtend(p, a, t);
                // A long chase is allowed while the range is still open; inside gun range the pilot gives up after
                // eight seconds without a firing solution and repositions.
                else if (p.inRangeTime > 8.0f || p.stateTime > 45.0f) enterBreak(p, a, g, false);
                else if (!targetFlying) aiSetState(p, AiState::Patrol);
            }
            break;
        }
        case AiState::Break: {
            req.dir = p.steerDir;
            req.maxG = p.maxG;
            req.speed = 112.0f;
            if (p.stateTime > p.holdTime) {
                // A target that is running away is chased at once; otherwise open the distance first.
                bool leaving = dot(t.vel - a.vel, g.dirToTarget) > 25.0f && g.range > 450.0f;
                if (leaving && targetFlying) aiSetState(p, AiState::Approach);
                else enterExtend(p, a, t);
            }
            break;
        }
        case AiState::Evade: {
            // Break into the attacker and jink; change the plane of the turn every second or two.
            p.jinkTimer -= dt;
            if (p.jinkTimer <= 0.0f) {
                p.jinkTimer = p.rng.range(1.6f, 3.0f);
                p.breakSign = -p.breakSign;
                p.climbBias = p.rng.range(-0.55f, 0.5f);
                if (a.pos.y - world.surfaceHeight(a.pos.x, a.pos.z) < 350.0f) p.climbBias = absf(p.climbBias);
            }
            Vec3 fwd = aircraftForward(a);
            Vec3 side = normalizeOr(cross(fwd, Vec3{0.0f, 1.0f, 0.0f}), aircraftRight(a));
            req.dir = normalize(side * p.breakSign + Vec3{0.0f, p.climbBias, 0.0f} + fwd * 0.25f);
            req.maxG = 4.2f;
            req.speed = 112.0f;
            if (decide) {
                if (!threatened && p.stateTime > 1.2f) {
                    if (g.range < 800.0f && g.offNose < 60.0f * kDegToRad) aiSetState(p, AiState::Attack);
                    else enterExtend(p, a, t);
                } else if (p.stateTime > 7.0f) {
                    enterExtend(p, a, t);
                }
            }
            break;
        }
        case AiState::Extend: {
            req.dir = p.steerDir;
            req.maxG = 3.5f;
            req.speed = 115.0f;
            req.throttleBias = 1.0f;
            if (decide) {
                if (threatened && p.stateTime > 1.0f) aiSetState(p, AiState::Evade);
                else if (p.stateTime > p.holdTime || g.range > 1500.0f) {
                    if (p.role == AiRole::Escort && strike && g.range > 3200.0f) aiSetState(p, AiState::Regroup);
                    else aiSetState(p, targetFlying ? AiState::Approach : AiState::Patrol);
                }
            }
            break;
        }
        case AiState::Regroup: {
            if (p.role == AiRole::Escort && strike && (!targetFlying || g.range > 1700.0f || !p.seesTarget)) {
                // Formation on the strike aircraft.
                Vec3 sFwd = aircraftForward(*strike);
                Vec3 sH = normalizeOr(Vec3{sFwd.x, 0.0f, sFwd.z}, Vec3{0.0f, 0.0f, 1.0f});
                Vec3 sRight = normalize(cross(sH, Vec3{0.0f, 1.0f, 0.0f}));
                Vec3 slotPos = strike->pos + sRight * p.formationOffset.x + Vec3{0.0f, p.formationOffset.y, 0.0f} - sH * p.formationOffset.z;
                Vec3 to = slotPos - a.pos;
                float d = length(to);
                // Far away: fly to the slot. Close: match the leader's velocity with a position correction.
                Vec3 dir = d > 250.0f ? to / d : normalize(strike->vel + to * 0.6f);
                req.dir = dir;
                req.speed = strike->ias + clampf(dot(to, sH) * 0.06f, -12.0f, 28.0f);
                req.maxG = 3.2f;
                req.throttleBias = 0.6f;
                bool threatToFormation = targetFlying && p.seesTarget && (g.range < 1600.0f || distance(t.pos, strike->pos) < 1500.0f);
                if (decide && threatToFormation) aiSetState(p, AiState::Approach);
            } else {
                // Search around the last known position of the target.
                Vec3 search = p.lastKnownPos + p.lastKnownVel * minf(p.blindTime, 4.0f);
                float floor = world.surfaceHeight(search.x, search.z) + 260.0f;
                if (search.y < floor) search.y = floor;
                Vec3 to = search - a.pos;
                float d = length(to);
                if (d > 500.0f) {
                    req.dir = to;
                } else {
                    // Orbit the search point.
                    Vec3 tangent = normalizeOr(cross(Vec3{0.0f, 1.0f, 0.0f}, to), aircraftForward(a)) * p.breakSign;
                    req.dir = tangent + to * (1.0f / 900.0f);
                }
                req.speed = 95.0f;
                req.maxG = 3.5f;
                if (decide) {
                    if (p.seesTarget && targetFlying) aiSetState(p, AiState::Approach);
                    else if (p.stateTime > 28.0f) { aiSetState(p, AiState::Patrol); p.lastSeenTime = -100.0f; }
                }
            }
            break;
        }
        case AiState::TerrainAvoid: {
            Vec3 fwd = aircraftForward(a);
            Vec3 h = normalizeOr(Vec3{fwd.x, 0.0f, fwd.z}, Vec3{0.0f, 0.0f, 1.0f});
            req.dir = normalize(h + Vec3{0.0f, 0.5f, 0.0f});
            req.maxG = 6.0f;
            req.speed = 110.0f;
            req.throttleBias = 1.0f;
            if (p.stateTime > 1.2f && !terrainThreat(sim, a, 170.0f)) aiSetState(p, p.resumeState);
            break;
        }
        case AiState::Disabled:
        default: {
            // Glide: keep the wings level and hold the best glide speed.
            Vec3 fwd = aircraftForward(a);
            Vec3 h = normalizeOr(Vec3{fwd.x, 0.0f, fwd.z}, Vec3{0.0f, 0.0f, 1.0f});
            req.dir = normalize(h + Vec3{0.0f, -0.11f, 0.0f});
            req.maxG = 2.0f;
            req.speed = 62.0f;
            req.throttleBias = 0.0f;
            break;
        }
    }

    if (p.state != AiState::TerrainAvoid && p.state != AiState::Disabled) req.dir = keepInArea(a, normalizeOr(req.dir, aircraftForward(a)));
    // Collision avoidance against every other aircraft has priority over the tactical state.
    bool dodging = false;
    if (p.state != AiState::Disabled) {
        for (int i = 0; i < kMaxAircraft && !dodging; ++i) {
            if (i == slot) continue;
            Vec3 avoid;
            if (collisionAvoidance(a, sim.aircraft[static_cast<size_t>(i)], avoid)) {
                req.dir = avoid;
                req.aimNose = false;
                req.maxG = 7.0f;
                req.maxBank = kPi;
                dodging = true;
            }
        }
    }
    if (dodging) wantGuns = false;
    ControlInput out = flyToward(a, req, p.control, dt);
    bool fire = false;
    if (wantGuns && p.state == AiState::Attack) {
        updateGunnery(sim, slot, p, a, t, g, gunAim, dt);
        fire = a.input.fire;
    } else {
        p.burstTime = 0.0f;
        p.reaction = 0.0f;
    }
    out.fire = fire;
    a.input = out;
    a.gearDown = false;
    a.flapSetting = FlapSetting::Up;
}

void updateStrike(Sim& sim, int slot, AiPilot& p, Aircraft& a, float dt) {
    const Aircraft& t = sim.player();
    Geometry g = computeGeometry(a, t);
    p.lastRange = g.range;
    updatePerception(sim, slot, p, a, t, dt);
    p.stateTime += dt;
    p.decisionTimer -= dt;
    bool decide = p.decisionTimer <= 0.0f;
    if (decide) p.decisionTimer = 0.25f;

    SteerRequest req;
    req.maxG = 2.6f;
    req.maxBank = 48.0f * kDegToRad;
    req.speed = 285.0f * kKmhToMs;
    req.throttleBias = 0.72f;
    int enginesAlive = 0;
    for (int i = 0; i < 2; ++i)
        if (componentHealth(a, i == 0 ? CompEngine0 : CompEngine1) > 0.0f) ++enginesAlive;
    if (enginesAlive < 2) { req.speed = 64.0f; req.throttleBias = 1.0f; req.maxBank = 30.0f * kDegToRad; }

    if (!a.flyable() || enginesAlive == 0) aiSetState(p, AiState::Disabled);
    if (p.state != AiState::Disabled && p.state != AiState::TerrainAvoid && terrainThreat(sim, a, 130.0f)) {
        p.resumeState = AiState::Patrol;
        aiSetState(p, AiState::TerrainAvoid);
    }

    switch (p.state) {
        case AiState::Evade: {
            // Bank away from the attacker with a shallow dive, then resume the route.
            Vec3 away = normalizeOr(cross(Vec3{0.0f, 1.0f, 0.0f}, p.threatDir), aircraftRight(a)) * p.breakSign;
            float floor = sim.world().surfaceHeight(a.pos.x, a.pos.z) + 320.0f;
            req.dir = normalize(away + Vec3{0.0f, a.pos.y > floor ? -0.14f : 0.1f, 0.0f});
            req.maxG = 3.0f;
            req.maxBank = 58.0f * kDegToRad;
            req.throttleBias = 1.0f;
            req.speed = 100.0f;
            if (p.stateTime > p.holdTime) aiSetState(p, AiState::Patrol);
            break;
        }
        case AiState::TerrainAvoid: {
            Vec3 fwd = aircraftForward(a);
            Vec3 h = normalizeOr(Vec3{fwd.x, 0.0f, fwd.z}, Vec3{0.0f, 0.0f, 1.0f});
            req.dir = normalize(h + Vec3{0.0f, 0.4f, 0.0f});
            req.maxG = 3.5f;
            req.maxBank = 20.0f * kDegToRad;
            req.throttleBias = 1.0f;
            if (p.stateTime > 1.5f && !terrainThreat(sim, a, 200.0f)) aiSetState(p, p.resumeState);
            break;
        }
        case AiState::Disabled: {
            Vec3 fwd = aircraftForward(a);
            Vec3 h = normalizeOr(Vec3{fwd.x, 0.0f, fwd.z}, Vec3{0.0f, 0.0f, 1.0f});
            req.dir = normalize(h + Vec3{0.0f, -0.12f, 0.0f});
            req.speed = 60.0f;
            req.throttleBias = 0.0f;
            break;
        }
        case AiState::Patrol:
        default: {
            Vec3 center = strikeOrbitCenter();
            Vec3 toCenter = center - a.pos;
            toCenter.y = 0.0f;
            float d = length(toCenter);
            float targetAlt = kStrikeOrbitAltitude;
            if (p.routeIndex == 0) {
                // Inbound along the south-westerly route, descending toward the orbit altitude.
                Vec3 dir = strikeRouteDirection();
                // Aim at the orbit entry rather than strictly along the track once it is close.
                if (d < 4000.0f) dir = normalizeOr(toCenter, dir);
                req.dir = dir;
                if (d < kStrikeOrbitRadius + 250.0f) p.routeIndex = 1;
            } else {
                // Clockwise offshore orbit over the channel.
                Vec3 radial = d > 1.0f ? toCenter * (-1.0f / d) : Vec3{1.0f, 0.0f, 0.0f};
                Vec3 tangent = normalize(cross(Vec3{0.0f, 1.0f, 0.0f}, radial));
                float radiusError = d - kStrikeOrbitRadius;
                req.dir = normalize(tangent - radial * clampf(radiusError / 500.0f, -0.6f, 0.6f));
            }
            req.dir.y = clampf((targetAlt - a.pos.y) * 0.0022f, -0.12f, 0.12f);
            if (enginesAlive < 2) req.dir.y = minf(req.dir.y, 0.02f);
            // Under fire: evade.
            bool underFire = sim.simTime - a.lastDamagedTime < 0.6f;
            bool aimedAt = t.flyable() && g.range < 700.0f && g.targetOffNose < 10.0f * kDegToRad && t.input.fire;
            if (decide && (underFire || aimedAt) && sim.simTime - p.underFireTime > 9.0f) {
                p.underFireTime = sim.simTime;
                p.threatDir = normalizeOr(Vec3{-g.dirToTarget.x, 0.0f, -g.dirToTarget.z}, aircraftForward(a)) * -1.0f;
                // Turn toward the side that opens the angle fastest.
                p.breakSign = dot(cross(Vec3{0.0f, 1.0f, 0.0f}, p.threatDir), aircraftForward(a)) >= 0.0f ? 1.0f : -1.0f;
                p.holdTime = p.rng.range(4.5f, 6.0f);
                aiSetState(p, AiState::Evade);
            }
            break;
        }
    }
    if (p.state != AiState::TerrainAvoid && p.state != AiState::Disabled) req.dir = keepInArea(a, normalizeOr(req.dir, aircraftForward(a)));
    if (p.state != AiState::Disabled) {
        for (int i = 0; i < kMaxAircraft; ++i) {
            if (i == slot) continue;
            Vec3 avoid;
            if (collisionAvoidance(a, sim.aircraft[static_cast<size_t>(i)], avoid)) {
                req.dir = avoid;
                req.maxG = 3.5f;
                req.maxBank = kPi;
                break;
            }
        }
    }
    ControlInput out = flyToward(a, req, p.control, dt);
    out.fire = false;
    a.input = out;
    a.gearDown = false;
    a.flapSetting = FlapSetting::Up;
}

} // namespace

void aiUpdate(Sim& sim, int slot, float dt) {
    AiPilot& p = sim.pilots[static_cast<size_t>(slot)];
    Aircraft& a = sim.aircraft[static_cast<size_t>(slot)];
    if (p.state == AiState::Inactive || !a.active()) return;
    if (a.state != AircraftState::Flying) {
        // Destroyed aircraft keep their last control positions; the pilot does nothing further.
        p.state = AiState::Disabled;
        a.input = ControlInput{};
        return;
    }
    if (p.role == AiRole::Strike) updateStrike(sim, slot, p, a, dt);
    else updateFighter(sim, slot, p, a, dt);
}

} // namespace bw
