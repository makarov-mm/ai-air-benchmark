// BREAKWATER - benchmark director: predefined trajectories and staged events for the seven benchmark scenes.
#include "game/bench.h"

#include "core/util.h"

namespace bw {

namespace {
constexpr int kLead = 1, kWing = 2, kManta = 3;
// The strike aircraft flies a straight line toward the south-west until the scripted breakup.
const Vec3 kMantaBreakup = enu(-732.0f, 2442.0f, 150.0f);
constexpr float kMantaHeading = 228.0f * kDegToRad;
constexpr float kMantaSpeed = 80.0f;
constexpr float kBreakupTime = 49.6f;
constexpr float kRocketHitTime = 45.5f;
} // namespace

Vec3 BenchDirector::Path::at(float t) const {
    if (keys.empty()) return {};
    if (t <= keys.front().t) return keys.front().p;
    if (t >= keys.back().t) return keys.back().p;
    size_t i = 0;
    while (i + 2 < keys.size() && t > keys[i + 1].t) ++i;
    const Key& a = keys[i];
    const Key& b = keys[i + 1];
    const Key& p = keys[i > 0 ? i - 1 : i];
    const Key& q = keys[i + 2 < keys.size() ? i + 2 : i + 1];
    float h = b.t - a.t;
    float u = (t - a.t) / h;
    // Cubic Hermite with finite difference tangents.
    Vec3 ma = (b.p - p.p) * (h / maxf(b.t - p.t, 1e-3f));
    Vec3 mb = (q.p - a.p) * (h / maxf(q.t - a.t, 1e-3f));
    float u2 = u * u, u3 = u2 * u;
    return a.p * (2 * u3 - 3 * u2 + 1) + ma * (u3 - 2 * u2 + u) + b.p * (-2 * u3 + 3 * u2) + mb * (u3 - u2);
}

const char* BenchDirector::segmentName() const {
    if (m_time < 10.0f) return "RUNWAY ACCELERATION AND LIFTOFF";
    if (m_time < 20.0f) return "GEAR RETRACTION AND COASTAL PASS";
    if (m_time < 30.0f) return "CROSSING FIGHTERS AND GUN BURST";
    if (m_time < 38.0f) return "COWLING VIEW THROUGH A CLOUD EDGE";
    if (m_time < 48.0f) return "ROCKET ATTACK ON THE STRIKE AIRCRAFT";
    if (m_time < 56.0f) return "BREAKUP AND WATER IMPACT";
    return "BANK AWAY ABOVE THE HARBOR";
}

Vec3 BenchDirector::playerPos(float t) const { return m_player.at(t); }

Vec3 BenchDirector::leadPos(float t) const {
    // The lead fighter crosses ahead, then flies the player's own route 1.3 seconds ahead of the player.
    Vec3 off{7.0f, 5.0f, 0.0f};
    if (t < 28.0f) return m_lead.at(t);
    Vec3 follow = t < 38.5f ? playerPos(t + 1.3f) + off : playerPos(39.8f) + off + normalize(Vec3{0.34f, 0.03f, -0.94f}) * (118.0f * (t - 38.5f));
    if (t < 30.0f) return lerp(m_lead.at(t), follow, smoothstep(28.0f, 30.0f, t));
    return follow;
}

Vec3 BenchDirector::wingPos(float t) const {
    if (t < 26.0f) return m_lead.at(t) + Vec3{-80.0f, 35.0f, 60.0f};
    Vec3 later = m_wing.at(t);
    if (t < 28.0f) return lerp(m_lead.at(t) + Vec3{-80.0f, 35.0f, 60.0f}, later, smoothstep(26.0f, 28.0f, t));
    return later;
}

Vec3 BenchDirector::mantaPos(float t) const {
    Vec3 dir = headingDir(kMantaHeading);
    Vec3 p = kMantaBreakup + dir * (kMantaSpeed * (t - kBreakupTime));
    p.y = 150.0f + maxf(46.0f - t, 0.0f) * 2.5f;
    if (t > kRocketHitTime) {
        // One engine out: the aircraft sags and weaves toward the dead engine.
        float k = t - kRocketHitTime;
        Vec3 right{std::cos(kMantaHeading), 0.0f, std::sin(kMantaHeading)};
        p += right * (-6.0f * (1.0f - std::cos(k * 1.9f)) - 2.2f * k);
        p.y -= 1.8f * k + 1.5f * std::sin(k * 2.6f);
    }
    return p;
}

void BenchDirector::init(Sim* sim) {
    m_sim = sim;
    m_time = 0.0f;
    m_ticks = 0;
    m_stage = 0;
    m_impacts = 0;
    m_rocketA = m_rocketB = m_mantaHit = m_wingOff = m_broken = false;
    for (bool& s : m_started) s = false;
    for (float& b : m_bank) b = 0.0f;
    sim->resetMission();
    sim->testNoEnemyFire = true;
    Aircraft& p = sim->player();
    m_groundY = p.pos.y;
    sim->mission.phase = MissionPhase::Takeoff;
    sim->mission.clock = 0.0f;
    sim->throttleLever = 1.0f;

    // --- Player route (east, north, altitude) ---
    auto key = [](Path& path, float t, float e, float n, float alt) { path.keys.push_back({t, enu(e, n, alt)}); };
    const float accel = 7.6f;
    for (float t : {0.0f, 1.5f, 3.0f, 4.5f, 6.0f, 7.5f, 9.2f}) key(m_player, t, 0.0f, -690.0f + 0.5f * accel * t * t, m_groundY);
    key(m_player, 10.0f, 0.0f, -310.0f, m_groundY + 3.0f);
    key(m_player, 12.0f, 0.0f, -160.0f, 34.0f);
    key(m_player, 14.0f, 0.0f, 5.0f, 46.0f);
    key(m_player, 16.0f, 30.0f, 190.0f, 58.0f);
    key(m_player, 18.0f, 110.0f, 370.0f, 72.0f);
    key(m_player, 20.0f, 240.0f, 520.0f, 100.0f);
    key(m_player, 22.0f, 330.0f, 720.0f, 170.0f);
    key(m_player, 24.0f, 360.0f, 950.0f, 270.0f);
    key(m_player, 26.0f, 380.0f, 1200.0f, 380.0f);
    key(m_player, 28.0f, 480.0f, 1400.0f, 490.0f);
    key(m_player, 30.0f, 610.0f, 1600.0f, 600.0f);
    key(m_player, 32.0f, 560.0f, 1840.0f, 730.0f);
    key(m_player, 34.0f, 440.0f, 2090.0f, 850.0f);
    key(m_player, 36.0f, 330.0f, 2350.0f, 905.0f);
    key(m_player, 38.0f, 262.0f, 2595.0f, 885.0f);
    key(m_player, 39.0f, 250.0f, 2700.0f, 850.0f);
    key(m_player, 40.5f, 167.0f, 2843.0f, 700.0f);
    key(m_player, 42.0f, 24.0f, 2926.0f, 520.0f);
    key(m_player, 43.5f, -142.0f, 2926.0f, 310.0f);
    key(m_player, 45.0f, -273.0f, 2855.0f, 158.0f);
    key(m_player, 46.5f, -350.0f, 2786.0f, 147.0f);
    key(m_player, 48.0f, -420.0f, 2723.0f, 141.0f);
    key(m_player, 49.6f, -487.0f, 2663.0f, 146.0f);
    key(m_player, 52.0f, -618.0f, 2545.0f, 150.0f);
    key(m_player, 54.0f, -728.0f, 2446.0f, 138.0f);
    key(m_player, 55.5f, -812.0f, 2371.0f, 134.0f);
    key(m_player, 56.5f, -900.0f, 2318.0f, 146.0f);
    key(m_player, 57.5f, -1040.0f, 2290.0f, 170.0f);
    key(m_player, 59.0f, -1200.0f, 2330.0f, 200.0f);
    key(m_player, 60.0f, -1290.0f, 2420.0f, 215.0f);
    key(m_player, 62.0f, -1400.0f, 2650.0f, 240.0f);

    // Route the cowling segment through the edge of the nearest real cloud of the world.
    {
        const World& world = sim->world();
        Vec3 nominal = enu(330.0f, 2350.0f, 905.0f);
        float cloudTime = 36.0f;
        float best = 1e30f;
        Vec3 center = nominal;
        for (const CloudCell& cell : world.cloudCells()) {
            Vec3 c{cell.x + windVelocity().x * cloudTime, 0.0f, cell.z + windVelocity().z * cloudTime};
            float d = sqr(c.x - nominal.x) + sqr(c.z - nominal.z);
            if (d < best) { best = d; center = {c.x, clampf(cell.base + 0.16f * (cell.top - cell.base), 700.0f, 1000.0f), c.z}; }
        }
        // Walk from the cloud center toward the nominal point until the coarse density has dropped to a wisp.
        Vec3 dir = normalizeOr(Vec3{nominal.x - center.x, 0.0f, nominal.z - center.z}, Vec3{1.0f, 0.0f, 0.0f});
        Vec3 edge = center;
        for (float r = 0.0f; r < 2500.0f; r += 20.0f) {
            Vec3 q = center + dir * r;
            if (world.cloudDensity(q, cloudTime) < 0.25f) { edge = q - dir * 25.0f; break; }
            edge = q;
        }
        Vec3 offset = edge - nominal;
        float len = length(offset);
        if (len > 320.0f) offset = offset * (320.0f / len);
        for (Key& k : m_player.keys) {
            float w = std::exp(-sqr((k.t - 36.0f) / 2.2f));
            if (k.t > 30.5f && k.t < 39.5f) k.p += offset * w;
        }
        logInfo("Benchmark: cloud pass routed through (%.0f, %.0f, %.0f m), offset %.0f m from the nominal route.", static_cast<double>(edge.x),
                static_cast<double>(-edge.z), static_cast<double>(edge.y), static_cast<double>(len));
    }

    // --- Fighters ---
    key(m_lead, 17.0f, -1060.0f, 1080.0f, 270.0f);
    key(m_lead, 19.0f, -700.0f, 1150.0f, 280.0f);
    key(m_lead, 21.0f, -330.0f, 1220.0f, 300.0f);
    key(m_lead, 23.0f, 40.0f, 1300.0f, 345.0f);
    key(m_lead, 25.0f, 360.0f, 1420.0f, 430.0f);
    key(m_lead, 27.0f, 580.0f, 1580.0f, 540.0f);
    key(m_lead, 29.0f, 640.0f, 1800.0f, 640.0f);
    key(m_lead, 31.0f, 590.0f, 2000.0f, 720.0f);
    key(m_wing, 26.0f, 240.0f, 1430.0f, 520.0f);
    key(m_wing, 28.0f, 300.0f, 1700.0f, 560.0f);
    key(m_wing, 31.0f, -200.0f, 2150.0f, 520.0f);
    key(m_wing, 35.0f, -700.0f, 2300.0f, 450.0f);
    key(m_wing, 40.0f, -1300.0f, 2500.0f, 400.0f);
    key(m_wing, 45.0f, -1700.0f, 2900.0f, 380.0f);
    key(m_wing, 50.0f, -1600.0f, 2600.0f, 320.0f);
    key(m_wing, 54.0f, -1300.0f, 2350.0f, 250.0f);
    key(m_wing, 56.0f, -1150.0f, 2330.0f, 220.0f);
    key(m_wing, 58.0f, -1330.0f, 2450.0f, 240.0f);
    key(m_wing, 60.0f, -1420.0f, 2640.0f, 250.0f);
    key(m_wing, 62.0f, -1430.0f, 2880.0f, 260.0f);
    key(m_wing, 64.0f, -1380.0f, 3100.0f, 270.0f);
}

// Sets the kinematic state of an aircraft from three samples of its route (behind, at and ahead of 'pos').
void BenchDirector::fly(int slot, Vec3 pos, Vec3 posAhead, Vec3 posBehind, float sample, bool first) {
    Aircraft& a = m_sim->aircraft[static_cast<size_t>(slot)];
    Vec3 vel = (posAhead - posBehind) / (2.0f * sample);
    float speed = maxf(length(vel), 0.01f);
    Vec3 v0 = (pos - posBehind) / sample, v1 = (posAhead - pos) / sample;
    float h0 = std::atan2(v0.x, -v0.z), h1 = std::atan2(v1.x, -v1.z);
    float turnRate = speed > 20.0f ? wrapPi(h1 - h0) / sample : 0.0f;
    float bankTarget = clampf(std::atan(speed * turnRate / kGravity), -1.25f, 1.25f);
    float& bank = m_bank[slot];
    bank = first ? bankTarget : bank + (bankTarget - bank) * (1.0f - std::exp(-kPhysicsDt * 4.0f));
    float heading = std::atan2(vel.x, -vel.z);
    float pitch = std::asin(clampf(vel.y / speed, -1.0f, 1.0f)) + 0.035f + 0.045f * absf(bank);
    a.prevPos = first ? pos : a.pos;
    a.prevRot = a.rot;
    a.pos = pos;
    a.rot = quatFromHeadingPitchBank(heading, pitch, bank);
    if (first) a.prevRot = a.rot;
    a.vel = vel;
    a.ias = a.tas = speed;
    a.verticalSpeed = vel.y;
    a.agl = pos.y - m_sim->world().surfaceHeight(pos.x, pos.z);
    a.loadFactor = 1.0f / maxf(std::cos(bank), 0.3f);
    a.aoa = 0.035f + 0.045f * absf(bank);
    a.beta = 0.0f;
    a.stall = 0.0f;
    a.state = AircraftState::Flying;
    a.weightOnWheels = false;
    a.throttle = 1.0f;
    a.aileron = clampf((bankTarget - bank) * 2.2f, -1.0f, 1.0f);
    a.elevator = clampf((a.loadFactor - 1.0f) * 0.35f + 0.05f, -1.0f, 1.0f);
    a.rudder = clampf(turnRate * 0.4f, -0.4f, 0.4f);
    for (int e = 0; e < a.spec->engineCount; ++e) {
        bool dead = componentHealth(a, a.spec->engines[static_cast<size_t>(e)].component) < 0.2f;
        float target = dead ? 260.0f : 2550.0f;
        a.engineRpm[e] = first ? target : a.engineRpm[e] + (target - a.engineRpm[e]) * (1.0f - std::exp(-kPhysicsDt * 1.2f));
        a.enginePower[e] = dead ? 0.0f : a.spec->engines[static_cast<size_t>(e)].maxPower;
        a.propAngle[e] = wrapPi(a.propAngle[e] + a.engineRpm[e] * (kTwoPi / 60.0f) * kPhysicsDt);
    }
}

void BenchDirector::tick() {
    Sim& sim = *m_sim;
    const float dt = kPhysicsDt;
    m_time = static_cast<float>(++m_ticks) * dt;
    float t = m_time;
    sim.feedback = SimFeedback{};
    Aircraft& p = sim.player();
    const float h = 0.06f;

    // ---- Player ----
    if (t < 9.2f) {
        // Ground roll: the wheels stay on the runway while the tail comes up and the nose rotates.
        Vec3 pos = playerPos(t);
        Vec3 vel = (playerPos(t + h) - playerPos(t - h)) / (2.0f * h);
        float speed = length(vel);
        float pitch = lerpf(10.8f, 1.5f, smoothstep(2.6f, 4.6f, t)) + 8.5f * smoothstep(8.3f, 9.2f, t);
        Quat rot = quatFromHeadingPitchBank(0.0f, pitch * kDegToRad, 0.0f);
        const WheelSpec& w = p.spec->wheels[0];
        float comp = lerpf(0.15f, 0.03f, smoothstep(6.0f, 9.2f, t));
        pos.y = kRunwayAltitude - rotate(rot, w.pos).y - comp;
        p.prevPos = m_started[0] ? p.pos : pos;
        p.prevRot = m_started[0] ? p.rot : rot;
        p.pos = pos;
        p.rot = rot;
        p.vel = vel;
        p.ias = p.tas = speed;
        p.verticalSpeed = 0.0f;
        p.agl = pos.y - kRunwayAltitude;
        p.weightOnWheels = true;
        p.state = AircraftState::Flying;
        for (int i = 0; i < 3; ++i) {
            p.wheelContact[i] = i < 2 || t < 3.4f;
            p.wheelComp[i] = i < 2 ? comp : (t < 3.4f ? 0.05f : 0.0f);
            p.wheelAngle[i] = wrapPi(p.wheelAngle[i] + speed / p.spec->wheels[static_cast<size_t>(i)].radius * dt);
        }
        p.elevator = t < 4.6f ? -0.35f : (t > 8.3f ? 0.55f : 0.0f);
        p.aileron = 0.0f;
        p.rudder = 0.12f * std::sin(t * 2.2f);
        p.engineRpm[0] += (2650.0f - p.engineRpm[0]) * (1.0f - std::exp(-dt * 2.5f));
        p.enginePower[0] = p.spec->engines[0].maxPower;
        p.propAngle[0] = wrapPi(p.propAngle[0] + p.engineRpm[0] * (kTwoPi / 60.0f) * dt);
        p.throttle = 1.0f;
        m_bank[0] = 0.0f;
    } else {
        for (int i = 0; i < 3; ++i) { p.wheelContact[i] = false; p.wheelComp[i] = 0.0f; }
        fly(0, playerPos(t), playerPos(t + h), playerPos(t - h), h, !m_started[0]);
    }
    m_started[0] = true;
    // Gear and flaps as a pilot would handle them.
    p.gearDown = t < 10.6f;
    p.gearPos = moveToward(p.gearPos, p.gearDown ? 1.0f : 0.0f, dt / p.spec->gearTravelTime);
    p.flapSetting = t < 14.0f ? FlapSetting::Takeoff : FlapSetting::Up;
    p.flapPos = moveToward(p.flapPos, flapTarget(p.flapSetting), dt / p.spec->flapTravelTime);
    sim.throttleLever = 1.0f;
    for (int c = 0; c < CompCount; ++c) p.integrity[c] = p.spec->integrity[static_cast<size_t>(c)];

    // ---- Hostile aircraft ----
    auto ensure = [&](int slot, AircraftType type, AiRole role, Vec3 pos) {
        if (m_started[slot]) return false;
        sim.spawnEnemy(slot, type, role, pos, 0.0f, 100.0f);
        m_started[slot] = true;
        return true;
    };
    if (t >= 17.0f && t < 47.0f) {
        bool first = ensure(kLead, AircraftType::Viper, AiRole::Lead, leadPos(t));
        Aircraft& a = sim.aircraft[kLead];
        if (a.active()) {
            fly(kLead, leadPos(t), leadPos(t + h), leadPos(t - h), h, first);
            // Staged damage: sound structure, an engine that smokes after the gun burst.
            for (int c = 0; c < CompCount; ++c) a.integrity[c] = a.spec->integrity[static_cast<size_t>(c)];
            if (t > 26.0f) a.integrity[CompEngine0] = a.spec->integrity[CompEngine0] * (t > 29.0f ? 0.20f : 0.45f);
        }
    } else if (t >= 47.0f && sim.aircraft[kLead].active()) {
        sim.aircraft[kLead].state = AircraftState::Inactive;
    }
    if (t >= 17.0f) {
        bool first = ensure(kWing, AircraftType::Viper, AiRole::Wingman, wingPos(t));
        Aircraft& a = sim.aircraft[kWing];
        if (a.active()) {
            fly(kWing, wingPos(t), wingPos(t + h), wingPos(t - h), h, first);
            for (int c = 0; c < CompCount; ++c) a.integrity[c] = a.spec->integrity[static_cast<size_t>(c)];
        }
    }
    if (t >= 30.0f && !m_broken) {
        bool first = ensure(kManta, AircraftType::Manta, AiRole::Strike, mantaPos(t));
        Aircraft& a = sim.aircraft[kManta];
        if (a.active()) {
            fly(kManta, mantaPos(t), mantaPos(t + h), mantaPos(t - h), h, first);
            // The structure is held together until the scripted breakup; the left engine burns after the rocket hit.
            for (int c = 0; c < CompCount; ++c) {
                if (!a.detached[c]) a.integrity[c] = a.spec->integrity[static_cast<size_t>(c)] * 6.0f;
            }
            if (m_mantaHit) {
                a.integrity[CompEngine0] = a.spec->integrity[CompEngine0] * 0.08f;
                a.fire = maxf(a.fire, 0.75f);
                // Asymmetric thrust: the nose swings toward the dead engine and the wing drops.
                float k = t - kRocketHitTime;
                Quat extra = quatAxisAngle({0, 1, 0}, 0.10f + 0.05f * std::sin(k * 1.9f)) * quatAxisAngle({0, 0, 1}, 0.16f + 0.10f * std::sin(k * 2.6f));
                a.rot = a.rot * extra;
            }
        }
    }

    // ---- Staged combat ----
    p.input = ControlInput{};
    p.input.throttle = 1.0f;
    sim.mission.selectedTarget = t < 38.0f ? kLead : (m_broken ? kWing : kManta);
    if (t < 17.0f) sim.mission.selectedTarget = -1;
    // Gun burst at the lead fighter: the nose is held on the firing solution so that the real tracers converge on it.
    if (t > 23.8f && t < 27.4f && sim.aircraft[kLead].active()) {
        Vec3 lead;
        float tof = 0.0f;
        if (sim.computeLead(p, sim.aircraft[kLead], lead, tof)) {
            Quat aim = quatLookRotation(normalize(lead - p.pos), rotate(p.rot, Vec3{0, 1, 0}));
            float w = smoothstep(23.8f, 24.3f, t) * (1.0f - smoothstep(27.0f, 27.4f, t));
            p.rot = nlerp(p.rot, aim, w);
        }
        p.input.fire = t > 24.3f && t < 26.9f;
        // Guaranteed wing impacts while the burst is on target.
        const float impactTimes[5] = {24.8f, 25.1f, 25.4f, 25.9f, 26.4f};
        if (m_impacts < 5 && t >= impactTimes[m_impacts]) {
            Aircraft& v = sim.aircraft[kLead];
            Vec3 local{(m_impacts & 1) ? -2.2f : -3.1f, -0.2f, 0.4f - 0.12f * static_cast<float>(m_impacts)};
            Vec3 world = bodyToWorld(v, local);
            sim.fxImpactSparks(world, normalize(v.pos - p.pos), v.vel);
            sim.addDecal(kLead, CompWingL, local + Vec3{0.0f, 0.12f, 0.0f}, {0.0f, 1.0f, 0.0f}, DecalKind::BulletHole, 0.09f);
            sim.mission.hitMarkerTime = sim.mission.clock;
            ++m_impacts;
        }
    }
    // Rocket attack on the strike aircraft.
    if (t > 43.8f && t < kRocketHitTime && sim.aircraft[kManta].active() && !m_mantaHit) {
        Aircraft& mt = sim.aircraft[kManta];
        Vec3 aimPoint = bodyToWorld(mt, Vec3{-2.9f, 0.1f, -1.0f}) + mt.vel * 0.55f + Vec3{0.0f, 2.0f, 0.0f};
        Quat aim = quatLookRotation(normalize(aimPoint - p.pos), rotate(p.rot, Vec3{0, 1, 0}));
        p.rot = nlerp(p.rot, aim, smoothstep(43.8f, 44.4f, t));
        if (!m_rocketA && t >= 44.6f) { m_rocketA = sim.fireRocket(p); if (m_rocketA) sim.mission.rocketsFired++; }
        if (!m_rocketB && t >= 45.0f) { m_rocketB = sim.fireRocket(p); if (m_rocketB) sim.mission.rocketsFired++; }
    }
    if (!m_mantaHit && sim.aircraft[kManta].active() && t > 44.7f) {
        Aircraft& mt = sim.aircraft[kManta];
        Vec3 engine = bodyToWorld(mt, Vec3{-2.9f, 0.1f, -1.2f});
        for (Rocket& r : sim.rockets) {
            if (!r.active || r.owner != 0) continue;
            // Stage the hit when the rocket reaches the engine, or at the latest moment of the scene.
            if (distance(r.pos, engine) < 28.0f || t > kRocketHitTime - 0.05f) {
                sim.explodeRocket(r, engine, kManta, CompEngine0, false);
                m_mantaHit = true;
                sim.mission.rocketHits++;
                sim.setEventMessage("ROCKET HIT", 2.5f);
                break;
            }
        }
        if (!m_mantaHit && t > kRocketHitTime) {
            sim.fxExplosion(engine, mt.vel, 1.0f, false);
            m_mantaHit = true;
        }
    }
    // Breakup: the burning wing leaves first, then the airframe comes apart above the water.
    if (!m_wingOff && t >= 49.0f && sim.aircraft[kManta].active()) {
        Aircraft& mt = sim.aircraft[kManta];
        sim.fxExplosion(bodyToWorld(mt, Vec3{-2.9f, 0.2f, -0.6f}), mt.vel, 1.2f, false);
        sim.detachComponent(kManta, CompWingL);
        m_wingOff = true;
    }
    if (!m_broken && t >= kBreakupTime && sim.aircraft[kManta].active()) {
        Aircraft& mt = sim.aircraft[kManta];
        sim.fxExplosion(mt.pos, mt.vel, 1.6f, false);
        sim.breakUp(kManta, normalize(Vec3{0.2f, 0.5f, 0.4f}));
        sim.markDestroyed(kManta, 0);
        m_broken = true;
        sim.setEventMessage("STRIKE AIRCRAFT DESTROYED", 3.5f);
    }

    // ---- Normal projectile, effect and debris processing ----
    sim.stepWeapons(dt);
    for (int i = 0; i < kMaxAircraft; ++i) sim.emitAircraftEffects(i, dt);
    sim.stepDebris(dt);
    sim.stepParticles(dt);
    sim.updateContacts(dt);
    Mission& m = sim.mission;
    m.phase = t < 20.0f ? MissionPhase::Takeoff : (t < 38.0f ? MissionPhase::ClearChannel : (t < 56.0f ? MissionPhase::Intercept : MissionPhase::ReturnToBase));
    m.clock = t;
    m.phaseTime += dt;
    m.prompt = Prompt::None;
    m.marker.active = false;
    if (m.eventMessageTime > 0.0f) m.eventMessageTime -= dt;
    ++sim.tick;
    sim.simTime += dt;
}

void BenchDirector::advanceTo(float time) {
    int guard = 0;
    while (static_cast<float>(m_ticks + 1) * kPhysicsDt <= time + 1e-6f && guard++ < 100000) tick();
}

} // namespace bw
