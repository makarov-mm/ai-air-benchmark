// BREAKWATER - the Harbor Patrol mission: phases, wave triggers, objectives, patrol area limits,
// landing evaluation, failure conditions, scoring and best-score persistence.
#include <cstdio>
#include <cstdlib>

#include "core/util.h"
#include "sim/ai.h"
#include "sim/sim.h"

namespace bw {

const char* missionPhaseName(MissionPhase p) {
    switch (p) {
        case MissionPhase::Ready: return "READY";
        case MissionPhase::Takeoff: return "TAKEOFF";
        case MissionPhase::ClearChannel: return "CLEAR_CHANNEL";
        case MissionPhase::Intercept: return "INTERCEPT";
        case MissionPhase::ReturnToBase: return "RETURN_TO_BASE";
        case MissionPhase::Complete: return "COMPLETE";
        case MissionPhase::Failed: return "FAILED";
        default: return "?";
    }
}

const char* missionObjective(const Mission& m) {
    switch (m.phase) {
        case MissionPhase::Ready:
        case MissionPhase::Takeoff: return "TAKE OFF AND CLIMB TO THE CHANNEL";
        case MissionPhase::ClearChannel: return "DESTROY THE TWO FIGHTERS";
        case MissionPhase::Intercept: return "INTERCEPT THE STRIKE AIRCRAFT";
        case MissionPhase::ReturnToBase: return "RETURN TO BASE AND LAND";
        case MissionPhase::Complete: return "MISSION COMPLETE";
        default: return "MISSION FAILED";
    }
}

const char* failReasonText(FailReason r) {
    switch (r) {
        case FailReason::Destroyed: return "AIRCRAFT DESTROYED";
        case FailReason::Crashed: return "AIRCRAFT CRASHED";
        case FailReason::Ditched: return "DITCHED AT SEA";
        case FailReason::BoundaryTimeout: return "LEFT THE PATROL AREA";
        case FailReason::OutOfAmmunition: return "OUT OF AMMUNITION";
        default: return "";
    }
}

const char* promptText(Prompt p) {
    switch (p) {
        case Prompt::IncreaseThrottle: return "W \xE2\x80\x94 INCREASE THROTTLE";
        case Prompt::PullUp: return "DOWN \xE2\x80\x94 PULL UP";
        case Prompt::RetractGear: return "G \xE2\x80\x94 RETRACT GEAR";
        case Prompt::FlapsUp: return "F \xE2\x80\x94 SET FLAPS UP";
        case Prompt::GearBlocked: return "GEAR LOCKED ON THE GROUND";
        default: return "";
    }
}

int loadBestScore(const std::string& path) {
    std::string text;
    if (!readFileText(path, text)) return 0;
    // Format: "BREAKWATER BEST SCORE <number>"
    size_t pos = text.find_last_of(' ');
    if (pos == std::string::npos) return 0;
    int v = std::atoi(text.c_str() + pos + 1);
    return v < 0 ? 0 : (v > 6500 ? 6500 : v);
}

bool saveBestScore(const std::string& path, int score) {
    return writeFileText(path, formatString("BREAKWATER BEST SCORE %d\n", score));
}

void Sim::spawnWave1() {
    // Two Vipers flying south at about 320 km/h.
    float heading = kPi;
    float speed = 320.0f * kKmhToMs;
    spawnEnemy(1, AircraftType::Viper, AiRole::Lead, enu(-320.0f, 4700.0f, 720.0f), heading, speed);
    spawnEnemy(2, AircraftType::Viper, AiRole::Wingman, enu(260.0f, 4950.0f, 860.0f), heading, speed);
    mission.wave1Spawned = true;
    setEventMessage("TWO FIGHTERS INBOUND", 5.0f);
    selectNearestTarget();
}

void Sim::spawnWave2() {
    Vec3 strikePos = enu(1900.0f, 9600.0f, 1150.0f);
    Vec3 escortPos = enu(2180.0f, 9850.0f, 1280.0f);
    Vec3 route = strikeRouteDirection();
    const Vec3 playerPos = aircraft[0].pos;
    // If the player is within 2 km of either spawn, shift the whole formation along the inbound
    // route away from the player until the separation is at least 2 km, staying inside the patrol
    // area and above the terrain.
    auto separation = [&](Vec3 shift) {
        return minf(distance(strikePos + shift, playerPos), distance(escortPos + shift, playerPos));
    };
    auto valid = [&](Vec3 shift) {
        for (Vec3 p : {strikePos + shift, escortPos + shift}) {
            float east = p.x - kPatrolCenterEast, north = -p.z - kPatrolCenterNorth;
            if (std::sqrt(east * east + north * north) > kPatrolRadius - 600.0f) return false;
            if (p.y < m_world->surfaceHeight(p.x, p.z) + 350.0f) return false;
        }
        return true;
    };
    Vec3 shift{};
    if (separation(shift) < 2000.0f) {
        // Prefer the direction along the route that opens the distance; fall back to the other one.
        float side = dot(strikePos - playerPos, route) >= 0.0f ? 1.0f : -1.0f;
        for (int attempt = 0; attempt < 2 && separation(shift) < 2000.0f; ++attempt) {
            Vec3 dir = route * (attempt == 0 ? side : -side);
            Vec3 candidate{};
            for (int step = 1; step <= 90; ++step) {
                Vec3 s = dir * (100.0f * static_cast<float>(step));
                if (!valid(s)) break;
                candidate = s;
                if (separation(s) >= 2000.0f) break;
            }
            if (separation(candidate) > separation(shift)) shift = candidate;
        }
    }
    float heading = headingOf(route);
    float speed = 285.0f * kKmhToMs;
    spawnEnemy(3, AircraftType::Manta, AiRole::Strike, strikePos + shift, heading, speed);
    spawnEnemy(4, AircraftType::Viper, AiRole::Escort, escortPos + shift, heading, speed);
    pilots[4].state = AiState::Regroup;
    mission.wave2Spawned = true;
    setEventMessage("INTERCEPT THE STRIKE AIRCRAFT", 5.0f);
    selectNearestTarget();
}

void Sim::failMission(FailReason reason) {
    if (missionOver()) return;
    mission.phase = MissionPhase::Failed;
    mission.failReason = reason;
    mission.endClock = mission.clock;
    mission.aftermath = 0.0f;
    mission.marker.active = false;
    mission.prompt = Prompt::None;
}

void Sim::completeMission() {
    if (missionOver()) return;
    mission.landed = true;
    mission.landingScore = 1000;
    mission.precision = mission.attemptActive && mission.touchOnRunway && mission.touchCentered &&
                        mission.touchSink <= 2.0f && mission.bounces == 0;
    if (mission.precision) mission.landingScore += 500;
    mission.score += mission.landingScore;
    mission.phase = MissionPhase::Complete;
    mission.endClock = mission.clock;
    mission.aftermath = 0.0f;
    mission.marker.active = false;
    mission.prompt = Prompt::None;
    if (mission.score > mission.bestScore) {
        mission.bestScore = mission.score;
        mission.newBest = true;
        if (!bestScorePath.empty()) saveBestScore(bestScorePath, mission.bestScore);
    }
}

void Sim::updateContacts(float dt) {
    mission.contactTimer -= dt;
    if (mission.contactTimer > 0.0f) return;
    mission.contactTimer = 0.2f;
    const Aircraft& p = aircraft[0];
    for (int i = 1; i < kMaxAircraft; ++i) {
        const Aircraft& e = aircraft[static_cast<size_t>(i)];
        bool visible = false;
        if (enemyAlive(i) && distance(p.pos, e.pos) < 9000.0f) visible = m_world->canSee(p.pos, e.pos, simTime, 2.5f);
        mission.contactVisible[static_cast<size_t>(i)] = visible;
        if (visible) {
            mission.contactLastSeen[static_cast<size_t>(i)] = simTime;
            mission.contactLastPos[static_cast<size_t>(i)] = e.pos;
        }
    }
}

void Sim::updateMission(float dt) {
    Mission& m = mission;
    Aircraft& p = aircraft[0];
    if (m.eventMessageTime > 0.0f) m.eventMessageTime -= dt;
    if (m.gearBlockedTime > 0.0f) m.gearBlockedTime -= dt;
    if (m.phase == MissionPhase::Ready) {
        m.marker.active = false;
        m.prompt = Prompt::None;
        return;
    }
    if (missionOver()) {
        m.aftermath += dt;
        return;
    }
    m.clock += dt;
    m.phaseTime += dt;

    // ---- Player loss ----
    if (p.events & (EvCrashGround | EvCrashBuilding | EvCrashWater | EvBellyContact)) { failMission(FailReason::Crashed); return; }
    if (p.events & EvDitch) { failMission(FailReason::Ditched); return; }
    if (p.state == AircraftState::Falling || p.state == AircraftState::Gone) { failMission(FailReason::Destroyed); return; }
    if (p.state == AircraftState::Wreck || p.wrecked) { failMission(FailReason::Crashed); return; }

    // ---- Airborne tracking ----
    bool mainsOff = !p.wheelContact[0] && !p.wheelContact[1];
    if (!m.airborne && mainsOff && p.agl > 4.0f && p.airborneTime > 1.0f) m.airborne = true;

    // ---- Landing attempt tracking ----
    if (p.events & EvTouchdown) {
        if (!m.attemptActive || m.airTimeSinceTouch > 3.0f) {
            m.attemptActive = true;
            m.touchPos = p.eventPos;
            m.touchSink = p.eventSinkRate;
            m.touchOnRunway = m_world->onRunway(p.eventPos.x, p.eventPos.z);
            m.touchCentered = absf(p.eventPos.x) <= 5.0f;
            m.bounces = 0;
        } else {
            ++m.bounces; // the main wheels left the ground and came down again
        }
    }
    if (mainsOff) {
        m.airTimeSinceTouch += dt;
        if (m.airTimeSinceTouch > 3.0f) m.attemptActive = false; // went around: the next touchdown starts a new attempt
    } else {
        m.airTimeSinceTouch = 0.0f;
    }

    // ---- Patrol area ----
    {
        float east = p.pos.x - kPatrolCenterEast, north = -p.pos.z - kPatrolCenterNorth;
        float r = std::sqrt(east * east + north * north);
        bool out = r > kPatrolRadius || p.pos.y > kPatrolCeiling;
        m.boundaryWarning = !out && r > kPatrolRadius - kPatrolWarnMargin;
        m.ceilingWarning = !out && p.pos.y > kPatrolCeiling - kCeilingWarnMargin;
        m.outside = out;
        if (out) {
            m.boundaryCountdown -= dt;
            if (m.boundaryCountdown <= 0.0f) { failMission(FailReason::BoundaryTimeout); return; }
        } else {
            m.boundaryCountdown = 20.0f; // the countdown is cancelled on return
        }
    }

    // ---- Ammunition ----
    {
        int total = p.rocketsLeft;
        for (int g = 0; g < p.spec->gunCount; ++g) total += p.ammo[g];
        bool projectilesInFlight = false;
        if (total == 0) {
            for (const Bullet& b : bullets)
                if (b.active && b.owner == 0) { projectilesInFlight = true; break; }
            for (const Rocket& r : rockets)
                if (r.active && r.owner == 0) projectilesInFlight = true;
        }
        if (total == 0 && !projectilesInFlight && m.kills < 4) {
            // Enemies that are already going down count as resolved once they hit; wait for them.
            int capable = 0, doomed = 0;
            for (int i = 1; i < kMaxAircraft; ++i) {
                if (enemyCanFly(i)) ++capable;
                else if (enemyAlive(i)) ++doomed;
            }
            int unspawned = (m.wave1Spawned ? 0 : 2) + (m.wave2Spawned ? 0 : 2);
            if (capable > 0 || (doomed == 0 && unspawned > 0)) {
                m.dryTimer += dt;
                if (m.dryTimer > 1.5f) { failMission(FailReason::OutOfAmmunition); return; }
            } else {
                m.dryTimer = 0.0f;
            }
        } else {
            m.dryTimer = 0.0f;
        }
    }

    // ---- Contextual prompts (takeoff sequence) ----
    Prompt prompt = Prompt::None;
    if (m.gearBlockedTime > 0.0f) {
        prompt = Prompt::GearBlocked;
    } else if (!m.airborne) {
        if (throttleLever < 0.6f && p.tas < 20.0f) prompt = Prompt::IncreaseThrottle;
        else if (p.ias * kMsToKmh >= 150.0f) prompt = Prompt::PullUp;
    } else if (!m.gearPromptDone) {
        if (!p.gearDown) m.gearPromptDone = true;
        else if (p.agl > 10.0f && p.verticalSpeed > 0.8f) prompt = Prompt::RetractGear; // positive climb
        if (m.clock > 240.0f) m.gearPromptDone = true;
    } else if (!m.flapPromptDone) {
        if (p.flapSetting == FlapSetting::Up) m.flapPromptDone = true;
        else if (p.agl > 50.0f && p.ias * kMsToKmh > 195.0f) prompt = Prompt::FlapsUp; // when safe
        if (m.clock > 300.0f) m.flapPromptDone = true;
    }
    m.prompt = prompt;

    // ---- Phases ----
    switch (m.phase) {
        case MissionPhase::Takeoff: {
            if (m.airborne) {
                m.marker.active = true;
                m.marker.pos = enu(0.0f, 3200.0f, 550.0f);
                m.marker.label = "CHANNEL";
            }
            // Phase 2 trigger: airborne and first crossing of north 1,000 m.
            if (m.airborne && -p.pos.z >= 1000.0f) {
                spawnWave1();
                m.phase = MissionPhase::ClearChannel;
                m.phaseTime = 0.0f;
            }
            break;
        }
        case MissionPhase::ClearChannel: {
            m.marker.active = true;
            m.marker.pos = enu(0.0f, 3200.0f, 550.0f);
            m.marker.label = "CHANNEL";
            if (aircraft[1].destroyedCounted && aircraft[2].destroyedCounted) {
                spawnWave2();
                m.phase = MissionPhase::Intercept;
                m.phaseTime = 0.0f;
                m.marker.active = false;
            }
            break;
        }
        case MissionPhase::Intercept: {
            m.marker.active = false;
            if (m.kills >= 4) {
                m.phase = MissionPhase::ReturnToBase;
                m.phaseTime = 0.0f;
                setEventMessage("AREA CLEAR \xE2\x80\x94 RETURN TO BASE", 6.0f);
                // Approach marker 2,500 m south of the runway threshold, 160 m above runway elevation.
                m.marker.active = true;
                m.marker.pos = enu(0.0f, -kRunwayHalfLength - 2500.0f, kRunwayAltitude + 160.0f);
                m.marker.label = "APPROACH";
                m.slowTimer = 0.0f;
            }
            break;
        }
        case MissionPhase::ReturnToBase: {
            // Success: gear fully down, main wheels on the runway, below 25 km/h for 3 continuous seconds.
            Vec3 w0 = bodyToWorld(p, p.spec->wheels[0].pos), w1 = bodyToWorld(p, p.spec->wheels[1].pos);
            bool onRunway = p.wheelContact[0] && p.wheelContact[1] && m_world->onRunway(w0.x, w0.z) && m_world->onRunway(w1.x, w1.z);
            bool slow = length(p.vel) * kMsToKmh < 25.0f;
            if (p.flyable() && p.gearPos >= 0.99f && !p.gearBroken && onRunway && slow) {
                m.slowTimer += dt;
                if (m.slowTimer >= 3.0f) completeMission();
            } else {
                m.slowTimer = 0.0f;
            }
            // The marker is guidance only; hide it once the aircraft is on the ground.
            m.marker.active = !p.weightOnWheels;
            break;
        }
        default: break;
    }
}

} // namespace bw
