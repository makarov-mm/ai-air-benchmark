// BREAKWATER - simulation core: reset, the fixed tick, player input and aircraft event handling.
#include "sim/sim.h"

#include <cstdio>
#include <cstring>

#include "sim/ai.h"

namespace bw {

void Sim::init(const World* world) {
    m_world = world;
    bullets.assign(kMaxBullets, Bullet{});
    particles.assign(kMaxParticles, Particle{});
    resetMission();
}

void Sim::resetMission() {
    int best = mission.bestScore;
    for (int i = 0; i < kMaxAircraft; ++i) {
        aircraft[static_cast<size_t>(i)] = Aircraft{};
        pilots[static_cast<size_t>(i)] = AiPilot{};
        decalCount[static_cast<size_t>(i)] = 0;
        m_prevFire[i] = false;
        for (int k = 0; k < 4; ++k) m_fxAccumulator[i][k] = 0.0f;
    }
    for (Bullet& b : bullets) b = Bullet{};
    for (Rocket& r : rockets) r = Rocket{};
    for (Debris& d : debris) d = Debris{};
    for (Particle& p : particles) p = Particle{};
    for (WorldMark& m : marks) m = WorldMark{};
    for (LightFlash& l : lights) l = LightFlash{};
    mission = Mission{};
    mission.bestScore = best;
    for (float& t : mission.contactLastSeen) t = -100.0f;
    feedback = SimFeedback{};
    tick = 0;
    simTime = 0.0f;
    throttleLever = 0.0f;
    liveBullets = liveParticles = liveDebris = 0;
    m_particleCursor = 0;
    m_bulletCursor = 0;
    // Identical world and AI seed on every restart.
    m_rngGameplay.reseed(static_cast<uint64_t>(kWorldSeed) * 7919u + 17u);
    m_rngFx.reseed(static_cast<uint64_t>(kWorldSeed) * 104729u + 3u);
    ++restartCount;

    // The player: Kestrel K-1 on the runway at (0, -690), facing north, engine idling, brakes held.
    Aircraft& p = aircraft[0];
    aircraftReset(p, aircraftSpec(AircraftType::Kestrel), 0, 0);
    aircraftPlaceOnGround(p, *m_world, 0.0f, -690.0f, 0.0f);
    p.input.brake = true;
    // Let the landing gear settle so that the first visible frame is already at rest.
    for (int i = 0; i < 300; ++i) {
        p.input.brake = true;
        aircraftStep(p, *m_world, kPhysicsDt, 0.0f);
    }
    p.events = 0;
    p.vel = Vec3{};
    p.omega = Vec3{};
    p.prevPos = p.pos;
    p.prevRot = p.rot;
    p.airborneTime = 0.0f;
}

bool Sim::enemyAlive(int slot) const {
    if (slot <= 0 || slot >= kMaxAircraft) return false;
    const Aircraft& a = aircraft[static_cast<size_t>(slot)];
    return a.active() && !a.destroyedCounted;
}

bool Sim::enemyCanFly(int slot) const {
    if (!enemyAlive(slot)) return false;
    const Aircraft& a = aircraft[static_cast<size_t>(slot)];
    if (a.state != AircraftState::Flying || a.wrecked) return false;
    // An aircraft without any working engine is going down: ongoing fatal damage.
    bool anyEngine = false;
    for (int e = 0; e < a.spec->engineCount; ++e)
        if (componentHealth(a, a.spec->engines[static_cast<size_t>(e)].component) > 0.0f) anyEngine = true;
    return anyEngine;
}

int Sim::livingEnemies() const {
    int n = 0;
    for (int i = 1; i < kMaxAircraft; ++i)
        if (enemyAlive(i)) ++n;
    return n;
}

void Sim::setEventMessage(const char* text, float seconds) {
    std::snprintf(mission.eventMessage, sizeof(mission.eventMessage), "%s", text);
    mission.eventMessageTime = seconds;
}

void Sim::spawnEnemy(int slot, AircraftType type, AiRole role, Vec3 pos, float heading, float speed) {
    Aircraft& a = aircraft[static_cast<size_t>(slot)];
    aircraftReset(a, aircraftSpec(type), slot, 1);
    aircraftPlaceAirborne(a, pos, heading, speed, 0.7f);
    a.autoTrim = false; // AI pilots trim through their own flight controller
    decalCount[static_cast<size_t>(slot)] = 0;
    aiInit(pilots[static_cast<size_t>(slot)], role, kWorldSeed ^ (static_cast<uint32_t>(slot) * 0x3C6EF373u));
}

void Sim::selectNearestTarget() {
    float best = 1e30f;
    int pick = -1;
    for (int i = 1; i < kMaxAircraft; ++i) {
        if (!enemyAlive(i)) continue;
        float d = distance(aircraft[static_cast<size_t>(i)].pos, aircraft[0].pos);
        if (d < best) { best = d; pick = i; }
    }
    mission.selectedTarget = pick;
}

void Sim::applyPlayerInput(const PlayerInput& input) {
    Aircraft& p = aircraft[0];
    uint32_t bits = input.bits;
    bool ready = mission.phase == MissionPhase::Ready;
    bool over = missionOver();
    bool playing = !ready && !over;

    if (ready && (bits & InStart)) {
        // Enter removes the READY panel, releases the automatic parking brake and starts the mission clock.
        mission.phase = MissionPhase::Takeoff;
        mission.phaseTime = 0.0f;
        mission.clock = 0.0f;
        mission.brakeReleaseTime = 0.0f;
        playing = true;
        ready = false;
    }

    float pitch = ((bits & InPitchUp) ? 1.0f : 0.0f) - ((bits & InPitchDown) ? 1.0f : 0.0f);
    float roll = ((bits & InRollRight) ? 1.0f : 0.0f) - ((bits & InRollLeft) ? 1.0f : 0.0f);
    float yaw = ((bits & InYawRight) ? 1.0f : 0.0f) - ((bits & InYawLeft) ? 1.0f : 0.0f);
    if (playing) {
        // Throttle moves at 35 percentage points per second and stays where it was left.
        float dir = ((bits & InThrottleUp) ? 1.0f : 0.0f) - ((bits & InThrottleDown) ? 1.0f : 0.0f);
        throttleLever = clampf(throttleLever + dir * 0.35f * kPhysicsDt, 0.0f, 1.0f);
    } else if (over) {
        throttleLever = moveToward(throttleLever, 0.0f, 0.5f * kPhysicsDt);
    }
    ControlInput in;
    in.pitch = over ? 0.0f : pitch;
    in.roll = over ? 0.0f : roll;
    in.yaw = over ? 0.0f : yaw;
    in.throttle = throttleLever;
    in.brake = ready || (bits & InBrake) != 0 || (over && mission.phase == MissionPhase::Complete);
    in.fire = playing && (bits & InFire) != 0;
    p.input = in;

    if (!playing || !p.flyable()) return;
    if (bits & InGear) {
        if (p.gearBroken) {
            // nothing to do
        } else if (p.gearDown && p.weightOnWheels) {
            mission.gearBlockedTime = 2.5f; // retraction is blocked with weight on the wheels
        } else {
            p.gearDown = !p.gearDown;
        }
    }
    if (bits & InFlaps) {
        // TAKEOFF -> UP -> LANDING -> TAKEOFF
        p.flapSetting = p.flapSetting == FlapSetting::Takeoff ? FlapSetting::Up
                        : (p.flapSetting == FlapSetting::Up ? FlapSetting::Landing : FlapSetting::Takeoff);
    }
    if (bits & InRocket) {
        if (fireRocket(p)) ++mission.rocketsFired;
    }
    if (bits & InNextTarget) {
        // Cycle through living enemy aircraft.
        int cur = mission.selectedTarget >= 1 ? mission.selectedTarget : 0;
        for (int k = 1; k <= kMaxAircraft - 1; ++k) {
            int cand = cur == 0 ? k : ((cur - 1 + k) % (kMaxAircraft - 1)) + 1;
            if (enemyAlive(cand)) { mission.selectedTarget = cand; break; }
        }
    }
}

void Sim::updateAi(float dt) {
    for (int i = 1; i < kMaxAircraft; ++i) aiUpdate(*this, i, dt);
}

void Sim::handleAircraftEvents(int slot) {
    Aircraft& a = aircraft[static_cast<size_t>(slot)];
    uint32_t ev = a.events;
    if (ev == 0) return;
    Vec3 where = a.eventPos;
    float speed = length(a.vel);
    float distToPlayer = distance(where, aircraft[0].pos);
    if (ev & EvTouchdown) {
        if ((ev & EvTireSmoke) || a.eventSinkRate > 0.8f) {
            for (int k = 0; k < 7; ++k) {
                Particle* p = allocParticle(where + Vec3{m_rngFx.signedUnit() * 0.3f, 0.15f, m_rngFx.signedUnit() * 0.3f});
                if (!p) break;
                p->type = ParticleType::TireSmoke;
                p->vel = a.vel * 0.25f + Vec3{m_rngFx.signedUnit(), 0.8f + m_rngFx.next01(), m_rngFx.signedUnit()};
                p->life = 1.2f + m_rngFx.next01();
                p->size0 = 0.5f; p->size1 = 2.6f;
                p->alpha = 0.45f;
                p->drag = 1.5f; p->gravity = -0.03f;
                p->r = p->g = p->b = 0.78f;
                p->rot = m_rngFx.range(0.0f, kTwoPi);
            }
        }
        if (slot == 0) feedback.shake += clampf(a.eventSinkRate * 0.12f, 0.05f, 0.8f);
    }
    if (ev & EvGearCollapse) {
        if (slot == 0) { setEventMessage("LANDING GEAR COLLAPSED", 3.0f); feedback.shake += 1.0f; }
    }
    if (ev & EvScrape) {
        // Sliding wreck: dust and a few sparks along the ground.
        m_fxAccumulator[slot][3] += kPhysicsDt * 28.0f;
        while (m_fxAccumulator[slot][3] >= 1.0f) {
            m_fxAccumulator[slot][3] -= 1.0f;
            Vec3 at = a.pos + Vec3{m_rngFx.signedUnit() * 2.0f, -0.6f, m_rngFx.signedUnit() * 2.0f};
            at.y = maxf(at.y, m_world->surfaceHeight(at.x, at.z) + 0.2f);
            fxDustPuff(at, 1.0f + speed * 0.03f);
            if (m_world->surfaceAt(at.x, at.z) == SurfaceType::Runway || m_world->surfaceAt(at.x, at.z) == SurfaceType::Paved)
                fxImpactSparks(at, Vec3{0.0f, 1.0f, 0.0f}, a.vel * 0.5f);
        }
        if (slot == 0) feedback.shake += 0.04f;
    }
    if (ev & EvBellyContact) {
        fxDustPuff(where, 3.0f);
        if (slot == 0) feedback.shake += 1.2f;
        a.fire = maxf(a.fire, 0.15f);
        markDestroyed(slot, -1);
    }
    if (ev & EvDitch) {
        fxSplash(where, 1.3f);
        if (slot == 0) feedback.shake += 1.0f;
        markDestroyed(slot, -1);
    }
    if (ev & (EvCrashGround | EvCrashBuilding)) {
        fxGroundImpact(where, a.spec->type == AircraftType::Manta ? 1.6f : 1.0f);
        fxExplosion(where + Vec3{0.0f, 1.5f, 0.0f}, a.vel * 0.15f, a.spec->type == AircraftType::Manta ? 1.5f : 1.0f, false);
        breakUp(slot, Vec3{0.0f, 1.0f, 0.0f});
        feedback.shake += clampf(140.0f / maxf(distToPlayer, 20.0f), 0.0f, 2.5f);
        markDestroyed(slot, -1);
    }
    if (ev & EvCrashWater) {
        fxSplash(where, a.spec->type == AircraftType::Manta ? 3.2f : 2.3f);
        breakUp(slot, Vec3{0.0f, 1.0f, 0.0f});
        feedback.shake += clampf(100.0f / maxf(distToPlayer, 20.0f), 0.0f, 2.0f);
        markDestroyed(slot, -1);
    }
    if ((ev & EvHardLanding) && slot == 0) feedback.shake += 0.7f;
}

void Sim::step(const PlayerInput& input) {
    feedback = SimFeedback{};
    if (!m_world) return;
    if (input.bits & InRestart) {
        resetMission();
        feedback.restarted = true;
        return;
    }
    if (missionOver() && (input.bits & InStart)) {
        resetMission();
        feedback.restarted = true;
        return;
    }
    const float dt = kPhysicsDt;
    applyPlayerInput(input);
    updateAi(dt);

    for (int i = 0; i < kMaxAircraft; ++i) {
        Aircraft& a = aircraft[static_cast<size_t>(i)];
        if (!a.active()) { a.events = 0; continue; }
        aircraftStep(a, *m_world, dt, simTime);
    }
    for (int i = 0; i < kMaxAircraft; ++i) handleAircraftEvents(i);

    stepWeapons(dt);
    stepCollisions();
    for (int i = 0; i < kMaxAircraft; ++i) emitAircraftEffects(i, dt);
    stepDebris(dt);
    stepParticles(dt);
    updateContacts(dt);
    updateMission(dt);

    ++tick;
    simTime += dt;
}

} // namespace bw
