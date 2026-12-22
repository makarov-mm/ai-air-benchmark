#include "Mission.h"
#include <fstream>
#include <sstream>
#include <cmath>
#include <algorithm>

namespace bw {

GameSimulation::GameSimulation() {
    ResetMission(kDefaultSeed);
}

void GameSimulation::LoadBestScore() {
    std::ifstream f(m_bestScorePath);
    if (f.is_open()) {
        int val = 0;
        if (f >> val && val >= 0 && val <= 6500) {
            m_score.bestLocalScore = val;
        }
    }
}

void GameSimulation::SaveBestScore() const {
    std::ofstream f(m_bestScorePath, std::ios::trunc);
    if (f.is_open()) {
        f << m_score.bestLocalScore << "\n";
    }
}

void GameSimulation::ResetMission(uint64_t seed) {
    m_seed = seed;
    m_world.Build(seed);
    m_combat.Reset(seed);
    m_aircraft.clear();
    m_ai.clear();
    m_radarContacts.clear();

    m_tickCount = 0;
    m_accumulator = 0.0;
    m_renderAlpha = 1.0f;
    m_lastFrameSteps = 0;
    m_droppedSteps = 0;
    m_paused = false;
    m_benchmarkMode = false;

    m_phase = MissionPhase::Ready;
    m_failureReason = FailureReason::None;
    m_missionClockSec = 0.0f;
    m_aftermathTimer = 0.0f;
    m_outOfAmmoGraceTimer = 0.0f;
    m_phase2Spawned = false;
    m_phase3Spawned = false;
    m_selectedTargetId = -1;
    m_patrolWarning = false;
    m_outOfPatrolArea = false;
    m_patrolCountdown = kPatrolTimeoutSec;
    m_eventBanner.clear();
    m_eventBannerTimer = 0.0f;
    m_contextPrompt.clear();

    int prevBest = m_score.bestLocalScore;
    m_score = MissionScoreBreakdown{};
    m_score.bestLocalScore = prevBest;
    LoadBestScore();

    // Place player Kestrel K-1 at (0, -690, 18) facing North (000 deg), idling, brakes held, TAKEOFF flaps
    Aircraft player;
    player.InitOnRunway(0, AircraftType::Kestrel, World::PlayerStartPos(), 0.0f, true);
    m_aircraft.push_back(player);

    m_aftermathFocus = player.pos;
    m_camera.Reset(player, 16.0f / 9.0f);

    if (m_replayingInput) {
        m_replayCursor = 0;
        m_currentReplayMask = 0;
    }
}

void GameSimulation::StartInputRecording(const std::string& path) {
    m_recordingInput = true;
    m_recordFilePath = path;
    m_recordedEvents.clear();
    m_lastRecordedMask = 0xFFFFFFFFu;
}

void GameSimulation::StopInputRecording() {
    if (!m_recordingInput) return;
    m_recordingInput = false;
    std::ofstream f(m_recordFilePath, std::ios::trunc);
    if (!f.is_open()) return;
    f << "BREAKWATER_INPUT_V1 " << m_seed << "\n";
    for (const auto& ev : m_recordedEvents) {
        f << ev.tick << " " << ev.mask << "\n";
    }
}

bool GameSimulation::LoadInputReplay(const std::string& path) {
    std::ifstream f(path);
    if (!f.is_open()) return false;
    std::string header;
    uint64_t seed = kDefaultSeed;
    if (!(f >> header >> seed) || header != "BREAKWATER_INPUT_V1") return false;

    m_replayEvents.clear();
    uint64_t tick = 0;
    uint32_t mask = 0;
    while (f >> tick >> mask) {
        m_replayEvents.push_back({tick, mask});
    }
    m_replayingInput = true;
    m_replayCursor = 0;
    m_currentReplayMask = 0;
    ResetMission(seed);
    return true;
}

const char* GameSimulation::FailureReasonText() const noexcept {
    switch (m_failureReason) {
        case FailureReason::PlayerDestroyed:       return "AIRCRAFT DESTROYED";
        case FailureReason::UnrecoverableCrash:    return "UNRECOVERABLE CRASH";
        case FailureReason::PatrolBoundaryTimeout: return "LEFT PATROL AREA - COUNTDOWN EXPIRED";
        case FailureReason::OutOfAmmunition:       return "OUT OF AMMUNITION WITH HOSTILES REMAINING";
        default:                                   return "";
    }
}

const char* GameSimulation::CurrentObjectiveText() const noexcept {
    switch (m_phase) {
        case MissionPhase::Ready:           return "TAKE OFF AND PATROL THE CHANNEL";
        case MissionPhase::Takeoff:         return "CLIMB OUT TOWARD THE CHANNEL";
        case MissionPhase::ClearChannel:    return "DESTROY INBOUND FIGHTERS";
        case MissionPhase::InterceptStrike: return "INTERCEPT STRIKE AIRCRAFT AND ESCORT";
        case MissionPhase::ReturnToBase:    return "RETURN TO BASE AND LAND ON RUNWAY";
        case MissionPhase::Complete:        return "MISSION COMPLETE";
        case MissionPhase::Failed:          return "MISSION FAILED";
    }
    return "";
}

const Aircraft* GameSimulation::SelectedTarget() const noexcept {
    if (m_selectedTargetId <= 0) return nullptr;
    for (const auto& ac : m_aircraft) {
        if (ac.id == m_selectedTargetId && ac.active && ac.alive && !ac.destroyedCounted) {
            return &ac;
        }
    }
    return nullptr;
}

bool GameSimulation::IsTargetVisibleToPlayer(int targetId) const noexcept {
    for (const auto& rc : m_radarContacts) {
        if (rc.aircraftId == targetId) return rc.visibleNow;
    }
    return false;
}

AIState GameSimulation::SelectedTargetAIState() const noexcept {
    for (const auto& ai : m_ai) {
        if (ai.aircraftId == m_selectedTargetId) return ai.state;
    }
    return AIState::Patrol;
}

bool GameSimulation::HasActiveWaypoint() const noexcept {
    return m_phase == MissionPhase::Takeoff ||
           m_phase == MissionPhase::ReturnToBase ||
           (m_phase == MissionPhase::ClearChannel && !m_phase2Spawned);
}

Vec3 GameSimulation::ActiveWaypointPos() const noexcept {
    if (m_phase == MissionPhase::ReturnToBase) return World::ApproachMarkerPos();
    return World::ChannelWaypointPos();
}

const char* GameSimulation::ActiveWaypointLabel() const noexcept {
    if (m_phase == MissionPhase::ReturnToBase) return "RUNWAY APPROACH";
    return "CHANNEL PATROL";
}

void GameSimulation::SetBanner(const std::string& text, float durationSec) {
    m_eventBanner = text;
    m_eventBannerTimer = durationSec;
}

void GameSimulation::CycleSelectedTarget() {
    std::vector<int> livingIds;
    for (const auto& ac : m_aircraft) {
        if (!ac.isPlayer && ac.active && ac.alive && !ac.destroyedCounted) {
            livingIds.push_back(ac.id);
        }
    }
    if (livingIds.empty()) {
        m_selectedTargetId = -1;
        return;
    }
    auto it = std::find(livingIds.begin(), livingIds.end(), m_selectedTargetId);
    if (it == livingIds.end() || (it + 1) == livingIds.end()) {
        m_selectedTargetId = livingIds.front();
    } else {
        m_selectedTargetId = *(it + 1);
    }
}

void GameSimulation::SpawnPhase2Wave() {
    if (m_phase2Spawned) return;
    m_phase2Spawned = true;
    m_phase = MissionPhase::ClearChannel;

    // Two Vipers at (-320, 4700, 720) and (260, 4950, 860), flying south at ~320 km/h (88.89 m/s)
    constexpr float kSpeed320 = 320.0f / 3.6f;

    Aircraft v1;
    v1.InitAirborne(1, AircraftType::Viper, FromENU(-320.0f, 4700.0f, 720.0f), 180.0f, kSpeed320, false);
    m_aircraft.push_back(v1);

    EnemyAIController ai1;
    ai1.Init(1, AIRole::ViperLead, m_seed);
    m_ai.push_back(ai1);

    Aircraft v2;
    v2.InitAirborne(2, AircraftType::Viper, FromENU(260.0f, 4950.0f, 860.0f), 180.0f, kSpeed320, false);
    m_aircraft.push_back(v2);

    EnemyAIController ai2;
    ai2.Init(2, AIRole::ViperWingman, m_seed);
    m_ai.push_back(ai2);

    // Select the closer Viper
    float d1 = Distance(Player().pos, v1.pos);
    float d2 = Distance(Player().pos, v2.pos);
    m_selectedTargetId = (d1 <= d2) ? 1 : 2;

    SetBanner("TWO FIGHTERS INBOUND", 5.0f);
}

void GameSimulation::SpawnPhase3Wave() {
    if (m_phase3Spawned) return;
    m_phase3Spawned = true;
    m_phase = MissionPhase::InterceptStrike;

    // Nominal starting positions: Manta (1900, 9600, 1150), Escort Viper (2180, 9850, 1280)
    // Heading SW toward Harbor (-1500, 2600) at 285 km/h (79.17 m/s)
    constexpr float kSpeed285 = 285.0f / 3.6f;
    Vec3 mantaPos = FromENU(1900.0f, 9600.0f, 1150.0f);
    Vec3 escortPos = FromENU(2180.0f, 9850.0f, 1280.0f);
    Vec3 harborTarget = FromENU(-1500.0f, 2600.0f, 850.0f);
    Vec3 inboundDir = Normalize(harborTarget - mantaPos);
    float headingSW = HeadingDegFromDir(inboundDir);

    // If player is within 2,000 m of either spawn, shift entire formation backward along inbound route
    // away from player until min separation >= 2,000 m, keeping inside patrol radius & above terrain!
    const Vec3 pPos = Player().pos;
    Vec3 shiftDir = -inboundDir;
    shiftDir.y = 0.0f;
    shiftDir = NormalizeOr(shiftDir, FromENU(0.5f, 0.866f, 0.0f));

    for (int step = 0; step < 30; ++step) {
        float dM = Distance(pPos, mantaPos);
        float dE = Distance(pPos, escortPos);
        if (dM >= 2000.0f && dE >= 2000.0f) break;
        Vec3 candM = mantaPos + shiftDir * 250.0f;
        Vec3 candE = escortPos + shiftDir * 250.0f;
        // Keep inside 12 km patrol radius (leave 500 m margin)
        if (m_world.DistanceFromPatrolCenter(candM) > kPatrolRadius - 600.0f ||
            m_world.DistanceFromPatrolCenter(candE) > kPatrolRadius - 600.0f) {
            // Shift tangentially away from player instead if near northern edge
            Vec3 away = NormalizeOr(mantaPos - pPos, {1.0f, 0.0f, 0.0f});
            away.y = 0.0f;
            Vec3 tang = NormalizeOr(Cross(away, {0.0f, 1.0f, 0.0f}), {1.0f, 0.0f, 0.0f});
            candM = mantaPos + tang * 250.0f;
            candE = escortPos + tang * 250.0f;
            if (m_world.DistanceFromPatrolCenter(candM) > kPatrolRadius - 600.0f) {
                candM = mantaPos - tang * 250.0f;
                candE = escortPos - tang * 250.0f;
            }
        }
        mantaPos = candM;
        escortPos = candE;
    }

    // Guarantee safe altitude above terrain
    mantaPos.y  = std::max(mantaPos.y,  m_world.GetSurfaceHeight(mantaPos.x,  mantaPos.z) + 380.0f);
    escortPos.y = std::max(escortPos.y, m_world.GetSurfaceHeight(escortPos.x, escortPos.z) + 420.0f);

    Aircraft manta;
    manta.InitAirborne(3, AircraftType::Manta, mantaPos, headingSW, kSpeed285, false);
    m_aircraft.push_back(manta);
    EnemyAIController aiManta;
    aiManta.Init(3, AIRole::MantaStrike, m_seed);
    m_ai.push_back(aiManta);

    Aircraft escort;
    escort.InitAirborne(4, AircraftType::Viper, escortPos, headingSW, kSpeed285 + 8.0f, false);
    m_aircraft.push_back(escort);
    EnemyAIController aiEscort;
    aiEscort.Init(4, AIRole::ViperEscort, m_seed);
    m_ai.push_back(aiEscort);

    m_selectedTargetId = 3; // Highlight Manta M-2
    SetBanner("INTERCEPT THE STRIKE AIRCRAFT", 5.0f);
}

void GameSimulation::ForcePhaseForTest(MissionPhase phase) {
    m_phase = phase;
    if (phase == MissionPhase::Takeoff) {
        PlayerMut().controls.parkingBrake = false;
    }
}

void GameSimulation::ApplyPlayerInputToControls(const PlayerInputState& in, float dt) {
    Aircraft& p = PlayerMut();
    if (m_phase == MissionPhase::Ready) {
        if (in.pressEnter) {
            m_phase = MissionPhase::Takeoff;
            p.controls.parkingBrake = false;
            SetBanner("HARBOR PATROL - CLEARED FOR TAKEOFF", 4.0f);
        } else {
            p.controls.throttle = 0.0f;
            p.controls.parkingBrake = true;
            p.controls.fireGuns = false;
            p.controls.fireRocket = false;
            return;
        }
    }

    if (m_phase == MissionPhase::Complete || m_phase == MissionPhase::Failed) {
        p.controls.fireGuns = false;
        p.controls.fireRocket = false;
        return;
    }

    // W / S throttle at 35 percentage points per second; retain on release!
    if (in.throttleUp)   p.controls.throttle = Clamp(p.controls.throttle + 0.35f * dt, 0.0f, 1.0f);
    if (in.throttleDown) p.controls.throttle = Clamp(p.controls.throttle - 0.35f * dt, 0.0f, 1.0f);

    // Up arrow = pitch nose down (-1), Down arrow = pull nose up (+1)
    p.controls.pitchInput = (in.pitchUp ? 1.0f : 0.0f) - (in.pitchDown ? 1.0f : 0.0f);
    // A = roll left (-1), D = roll right (+1)
    p.controls.rollInput  = (in.rollRight ? 1.0f : 0.0f) - (in.rollLeft ? 1.0f : 0.0f);
    // Q = yaw left (-1), E = yaw right (+1)
    p.controls.yawInput   = (in.yawRight ? 1.0f : 0.0f) - (in.yawLeft ? 1.0f : 0.0f);

    p.controls.wheelBrakes = in.brakes;
    p.controls.fireGuns = in.fireGuns;
    if (in.pressRocket) p.controls.fireRocket = true;

    if (in.pressGear) {
        if (p.controls.gearDownCmd) {
            if (!p.WeightOnWheels()) {
                p.controls.gearDownCmd = false;
            }
        } else {
            p.controls.gearDownCmd = true;
        }
    }

    // Flap cycle unambiguous: TAKEOFF -> UP -> LANDING -> TAKEOFF (one press from TAKEOFF selects UP, next selects LANDING!)
    if (in.pressFlaps) {
        switch (p.controls.flapCmd) {
            case FlapSetting::Takeoff: p.controls.flapCmd = FlapSetting::Up; break;
            case FlapSetting::Up:      p.controls.flapCmd = FlapSetting::Landing; break;
            case FlapSetting::Landing: p.controls.flapCmd = FlapSetting::Takeoff; break;
        }
    }

    if (in.pressTab) {
        CycleSelectedTarget();
    }
}

void GameSimulation::RegisterEnemyKill(Aircraft& enemy) {
    if (enemy.isPlayer || enemy.destroyedCounted) return;
    enemy.destroyedCounted = true;
    enemy.alive = false;
    m_score.enemiesDestroyed++;

    if (enemy.type == AircraftType::Manta) {
        m_score.mantaKillPoints += 2000;
        SetBanner("STRIKE AIRCRAFT DESTROYED  +2000", 3.5f);
    } else {
        m_score.viperKillPoints += 1000;
        SetBanner("HOSTILE FIGHTER DESTROYED  +1000", 3.0f);
    }
    m_score.totalScore = m_score.viperKillPoints + m_score.mantaKillPoints +
                         m_score.landingPoints + m_score.precisionBonusPoints;

    // Remove destroyed aircraft from targeting immediately & select next living hostile
    if (m_selectedTargetId == enemy.id) {
        m_selectedTargetId = -1;
        CycleSelectedTarget();
    }
}

void GameSimulation::HandleHitCallbacks(const std::vector<HitCallbackInfo>& hits) {
    for (const auto& h : hits) {
        if (!h.causedKill) continue;
        for (auto& ac : m_aircraft) {
            if (ac.id == h.victimId) {
                if (ac.isPlayer) {
                    TriggerFailure(FailureReason::PlayerDestroyed);
                } else {
                    RegisterEnemyKill(ac);
                }
                break;
            }
        }
    }
}

void GameSimulation::TriggerFailure(FailureReason reason) {
    if (m_phase == MissionPhase::Complete || m_phase == MissionPhase::Failed) return;
    m_phase = MissionPhase::Failed;
    m_failureReason = reason;
    m_aftermathTimer = 0.0f;
    m_aftermathFocus = Player().pos;
    m_score.elapsedTimeSec = m_missionClockSec;
    m_score.damageTaken = Player().totalDamageTaken;
    m_score.rocketsFired = m_combat.Stats().playerRocketsFired;
    m_score.rocketHits = m_combat.Stats().playerRocketHits;
    uint32_t shots = m_combat.Stats().playerGunShotsFired;
    m_score.gunAccuracyPct = (shots > 0) ? (100.0f * static_cast<float>(m_combat.Stats().playerGunHits) / static_cast<float>(shots)) : 0.0f;
    SetBanner(FailureReasonText(), 5.0f);
}

void GameSimulation::TriggerVictory() {
    if (m_phase == MissionPhase::Complete || m_phase == MissionPhase::Failed) return;
    m_phase = MissionPhase::Complete;

    const Aircraft& p = Player();
    m_score.landingPoints = 1000;
    // Precision landing bonus: first main-wheel touchdown on runway, within 5 m of centerline,
    // sink rate <= 2.0 m/s, and no subsequent bounce!
    bool precision = p.firstTouchdownRecorded &&
                     p.firstTouchdownOnRunway &&
                     p.firstTouchdownCenterErr <= 5.0f &&
                     p.firstTouchdownSinkRate <= 2.0f &&
                     !p.bouncedAfterTouchdown;
    m_score.precisionBonusPoints = precision ? 500 : 0;
    m_score.totalScore = m_score.viperKillPoints + m_score.mantaKillPoints +
                         m_score.landingPoints + m_score.precisionBonusPoints;
    m_score.elapsedTimeSec = m_missionClockSec;
    m_score.damageTaken = p.totalDamageTaken;
    m_score.rocketsFired = m_combat.Stats().playerRocketsFired;
    m_score.rocketHits = m_combat.Stats().playerRocketHits;
    uint32_t shots = m_combat.Stats().playerGunShotsFired;
    m_score.gunAccuracyPct = (shots > 0) ? (100.0f * static_cast<float>(m_combat.Stats().playerGunHits) / static_cast<float>(shots)) : 0.0f;

    if (m_score.totalScore > m_score.bestLocalScore) {
        m_score.bestLocalScore = m_score.totalScore;
        SaveBestScore();
    }
    SetBanner("MISSION COMPLETE", 6.0f);
}

void GameSimulation::UpdateMissionLogic(float dt) {
    if (m_eventBannerTimer > 0.0f) {
        m_eventBannerTimer = std::max(0.0f, m_eventBannerTimer - dt);
    }

    if (m_phase == MissionPhase::Ready || m_phase == MissionPhase::Complete) {
        m_contextPrompt.clear();
        return;
    }

    if (m_phase == MissionPhase::Failed) {
        m_aftermathTimer += dt;
        m_contextPrompt.clear();
        return;
    }

    m_missionClockSec += dt;
    const Aircraft& p = Player();

    // Patrol boundary check (12 km radius around (0, 3500), 4,000 m ceiling; warn at 11 km / 3,700 m)
    m_patrolWarning = m_world.IsNearPatrolBoundary(p.pos);
    m_outOfPatrolArea = m_world.IsOutsidePatrolBoundary(p.pos);
    if (m_outOfPatrolArea) {
        m_patrolCountdown -= dt;
        if (m_patrolCountdown <= 0.0f) {
            m_patrolCountdown = 0.0f;
            TriggerFailure(FailureReason::PatrolBoundaryTimeout);
            return;
        }
    } else {
        m_patrolCountdown = kPatrolTimeoutSec; // Cancel countdown immediately on return
    }

    // Contextual takeoff & landing prompts
    m_contextPrompt.clear();
    if (m_phase == MissionPhase::Takeoff) {
        float iasKmh = p.indicatedAirspeed * 3.6f;
        if (p.WeightOnWheels()) {
            if (p.controls.throttle < 0.70f) {
                m_contextPrompt = "W - INCREASE THROTTLE";
            } else if (iasKmh >= 140.0f) {
                m_contextPrompt = "DOWN - PULL UP";
            }
        } else {
            if (p.controls.gearDownCmd && p.verticalSpeed > 1.5f && p.heightAGL > 12.0f) {
                m_contextPrompt = "G - RETRACT GEAR";
            } else if (p.controls.flapCmd != FlapSetting::Up && p.heightAGL > 40.0f && iasKmh > 210.0f) {
                m_contextPrompt = "F - SET FLAPS UP";
            }
        }

        // Phase 2 trigger: player airborne and first crosses north 1,000 m (world z <= -1000)
        float playerNorth = -p.pos.z;
        if (p.hasTakenOff && !p.WeightOnWheels() && playerNorth >= 1000.0f) {
            SpawnPhase2Wave();
        }
    } else if (m_phase == MissionPhase::ClearChannel) {
        if (m_score.enemiesDestroyed >= 2) {
            SpawnPhase3Wave();
        }
    } else if (m_phase == MissionPhase::InterceptStrike) {
        if (m_score.enemiesDestroyed >= 4) {
            m_phase = MissionPhase::ReturnToBase;
            m_selectedTargetId = -1;
            SetBanner("AREA CLEAR - RETURN TO BASE", 5.5f);
        }
    } else if (m_phase == MissionPhase::ReturnToBase) {
        float distHome = Distance({p.pos.x, 0.0f, p.pos.z}, {0.0f, 0.0f, 0.0f});
        if (!p.WeightOnWheels() && distHome < 3200.0f) {
            if (!p.controls.gearDownCmd) {
                m_contextPrompt = "G - LOWER LANDING GEAR";
            } else if (p.controls.flapCmd != FlapSetting::Landing && p.indicatedAirspeed * 3.6f < 260.0f) {
                m_contextPrompt = "F - SET LANDING FLAPS";
            }
        } else if (p.MainWheelsOnGround() && p.onRunway && p.groundSpeed * 3.6f >= 25.0f) {
            m_contextPrompt = "B - HOLD BRAKES TO STOP";
        }

        // Mission success check: all 4 destroyed, alive, gear down, main wheels on runway, speed < 25 km/h for 3 s
        if (m_score.enemiesDestroyed >= 4 && p.alive && p.stoppedOnRunwayTimer >= 3.0f) {
            TriggerVictory();
            return;
        }
    }

    // Check out-of-ammunition failure: all guns == 0 && rockets == 0 while a live enemy remains capable of flight,
    // allowing already-fired projectiles & ongoing fatal breakup to resolve first!
    if (m_phase == MissionPhase::ClearChannel || m_phase == MissionPhase::InterceptStrike) {
        bool anyHostileCapable = false;
        for (const auto& ac : m_aircraft) {
            if (!ac.isPlayer && ac.active && ac.CanFly() && !ac.destroyedCounted) {
                anyHostileCapable = true;
                break;
            }
        }
        if (anyHostileCapable && p.TotalGunAmmo() == 0 && p.rocketsRemaining == 0) {
            if (!m_combat.HasActivePlayerOrdnance()) {
                m_outOfAmmoGraceTimer += dt;
                if (m_outOfAmmoGraceTimer >= 2.5f) {
                    TriggerFailure(FailureReason::OutOfAmmunition);
                    return;
                }
            }
        } else {
            m_outOfAmmoGraceTimer = 0.0f;
        }
    }
}

void GameSimulation::UpdateRadarAndVisibility(float dt) {
    const Aircraft& p = Player();
    float simT = SimTimeSec();

    // Update or create radar entries for living enemies; remove destroyed ones immediately
    std::vector<RadarContact> next;
    for (const auto& ac : m_aircraft) {
        if (ac.isPlayer || !ac.active || !ac.alive || ac.destroyedCounted) continue;

        bool terrainLOS = m_world.HasTerrainLineOfSight(p.pos, ac.pos);
        float cloudTrans = m_world.ComputeCloudTransmittance(p.pos, ac.pos, simT, 14);
        bool visible = terrainLOS && (cloudTrans >= 0.28f);

        RadarContact prev{};
        bool hadPrev = false;
        for (const auto& old : m_radarContacts) {
            if (old.aircraftId == ac.id) { prev = old; hadPrev = true; break; }
        }

        RadarContact rc;
        rc.aircraftId = ac.id;
        rc.type = ac.type;
        rc.selected = (ac.id == m_selectedTargetId);
        rc.visibleNow = visible;

        if (visible) {
            rc.pos = ac.pos;
            rc.vel = ac.vel;
            rc.uncertainFade = 1.0f;
        } else if (hadPrev) {
            // Keep fading uncertain mark at last known position (do NOT reveal exact pos through dense clouds/hills!)
            rc.pos = prev.pos;
            rc.vel = prev.vel;
            rc.uncertainFade = std::max(0.0f, prev.uncertainFade - dt * 0.14f);
        } else {
            // Newly spawned hostile over channel/far north gets initial bearing hint if not yet hidden
            rc.pos = ac.pos;
            rc.vel = ac.vel;
            rc.uncertainFade = 0.45f;
        }
        if (rc.visibleNow || rc.uncertainFade > 0.02f) {
            next.push_back(rc);
        }
    }
    m_radarContacts = std::move(next);

    // Ensure selected target is always a living enemy if any exist
    if (SelectedTarget() == nullptr) {
        CycleSelectedTarget();
    }
}

void GameSimulation::StepFixedTick(const PlayerInputState& rawInput) {
    float dt = static_cast<float>(kFixedPhysicsDt);
    float simT = static_cast<float>(m_tickCount * kFixedPhysicsDt);

    // Resolve input recording or deterministic tick replay
    PlayerInputState in = rawInput;
    if (m_replayingInput) {
        while (m_replayCursor < m_replayEvents.size() && m_replayEvents[m_replayCursor].tick <= m_tickCount) {
            m_currentReplayMask = m_replayEvents[m_replayCursor].mask;
            m_replayCursor++;
        }
        in = PlayerInputState::UnpackMask(m_currentReplayMask);
        // Clear edge flags after single tick consumption in replay stream
        m_currentReplayMask &= ~((1u << 10) | (1u << 11) | (1u << 12) | (1u << 13) | (1u << 14));
    } else if (m_recordingInput) {
        uint32_t mask = in.PackMask();
        if (mask != m_lastRecordedMask) {
            m_recordedEvents.push_back({m_tickCount, mask});
            m_lastRecordedMask = mask;
        }
    }

    // 1. Player controls
    ApplyPlayerInputToControls(in, dt);

    // 2. Enemy AI controllers (same flight physics & limits as player!)
    for (auto& ai : m_ai) {
        for (auto& ac : m_aircraft) {
            if (ac.id == ai.aircraftId) {
                ai.Update(dt, simT, m_world, ac, Player(), m_aircraft);
                break;
            }
        }
    }

    // 3. Step 6-DOF rigid-body physics for all aircraft
    for (auto& ac : m_aircraft) {
        if (!ac.active) continue;
        FlightStepEvents ev{};
        bool assist = ac.isPlayer && !m_benchmarkMode;
        ac.StepPhysics(dt, m_world, simT, ev, assist);

        if (ev.hardTouchdown) {
            m_combat.SpawnTireSmoke(ev.touchdownPos, ev.touchdownSinkRate);
            if (ac.isPlayer) {
                m_camera.AddTrauma(Clamp(ev.touchdownSinkRate * 0.08f, 0.08f, 0.35f));
            }
        }
        if (ev.crashed) {
            m_combat.TriggerSurfaceImpact(ac, ev.crashPos, ev.crashNormal, ev.hitWater, ev.crashEnergy);
            if (ac.isPlayer) {
                m_camera.AddTrauma(0.85f);
                TriggerFailure(FailureReason::UnrecoverableCrash);
            } else {
                RegisterEnemyKill(ac);
            }
        }
    }

    // 4. Process aircraft weapons (guns & rockets)
    for (auto& ac : m_aircraft) {
        if (!ac.active || !ac.alive) continue;
        m_combat.ProcessAircraftWeapons(ac, dt);
    }

    // 5. Step projectiles, swept collisions, damage, debris, smoke & explosions
    m_combat.Step(dt, simT, m_world, m_aircraft, m_camera.Position(), m_stepHits);
    HandleHitCallbacks(m_stepHits);
    if (m_combat.Stats().cameraTraumaImpulse > 0.0f) {
        m_camera.AddTrauma(m_combat.Stats().cameraTraumaImpulse);
    }

    // 6. Mission progression & radar contact visibility
    UpdateMissionLogic(dt);
    UpdateRadarAndVisibility(dt);

    m_tickCount++;
}

void GameSimulation::UpdateFrame(double frameDtSec, PlayerInputState& input, float cameraAspect) {
    if (m_paused) {
        m_lastFrameSteps = 0;
        return;
    }

    double dt = std::max(0.0, frameDtSec);
    if (dt > kMaxFrameAccumSec) {
        uint32_t lost = static_cast<uint32_t>((dt - kMaxFrameAccumSec) / kFixedPhysicsDt);
        m_droppedSteps += lost;
        dt = kMaxFrameAccumSec;
    }

    m_accumulator += dt;
    uint32_t steps = 0;
    PlayerInputState tickInput = input;

    while (m_accumulator >= kFixedPhysicsDt) {
        StepFixedTick(tickInput);
        // Edge-triggered inputs fire only on the first tick of this frame
        tickInput.pressEnter = false;
        tickInput.pressGear = false;
        tickInput.pressFlaps = false;
        tickInput.pressRocket = false;
        tickInput.pressTab = false;
        m_accumulator -= kFixedPhysicsDt;
        steps++;
    }

    // Clear edge flags on caller's input struct
    input.pressEnter = false;
    input.pressGear = false;
    input.pressFlaps = false;
    input.pressRocket = false;
    input.pressTab = false;

    m_lastFrameSteps = steps;
    m_renderAlpha = static_cast<float>(ClampD(m_accumulator / kFixedPhysicsDt, 0.0, 1.0));

    // Update camera smoothly at display rate using interpolated aircraft pose
    m_camera.Update(static_cast<float>(dt), SimTimeSec(), m_world, Player(),
                    m_renderAlpha, cameraAspect, IsAftermathActive(), m_aftermathFocus);
}

// ============================================================================
// Standardized 60-Second Graphics Benchmark & Capture Scene
// Strictly separated from normal playable mission (Section 13).
//   0-10 s : Full-power runway acceleration, tail lift, rotation & liftoff
//  10-20 s : Gear retraction, low coastal pass, lighthouse on right, bank to channel
//  20-30 s : Two Vipers cross ahead, pursuit turn, gun burst with tracers & wing hits
//  30-38 s : Cowling camera following smoking Viper through cloud edge into sun
//  38-48 s : Return to chase view, approach twin-engine Manta, 2 rockets, engine fire
//  48-56 s : Major breakup with detached wing, tumbling engine, smoke & water impact
//  56-60 s : Bank away above harbor with surviving aircraft, drifting smoke & shore
// ============================================================================
void GameSimulation::StartBenchmarkScene(bool captureMode) {
    (void)captureMode;
    ResetMission(kDefaultSeed);
    m_benchmarkMode = true;
    m_phase = MissionPhase::Takeoff;
    m_benchFiredGuns = false;
    m_benchFiredRocket1 = false;
    m_benchFiredRocket2 = false;
    m_benchMantaBreakup = false;
    m_benchWaterImpact = false;
    m_benchPrevTime = 0.0;

    // Pre-populate all 4 benchmark opponents (staged positions updated during benchmark timeline)
    Aircraft v1, v2, manta, v3;
    v1.InitAirborne(1, AircraftType::Viper, FromENU(-500, 4200, 600), 180.0f, 92.0f, false);
    v2.InitAirborne(2, AircraftType::Viper, FromENU( 500, 4500, 680), 180.0f, 92.0f, false);
    manta.InitAirborne(3, AircraftType::Manta, FromENU(600, 6800, 780), 215.0f, 82.0f, false);
    v3.InitAirborne(4, AircraftType::Viper, FromENU(-1400, 2900, 650), 110.0f, 88.0f, false);
    v1.active = false;
    v2.active = false;
    manta.active = false;
    v3.active = false;
    m_aircraft.push_back(v1);
    m_aircraft.push_back(v2);
    m_aircraft.push_back(manta);
    m_aircraft.push_back(v3);

    PlayerMut().controls.parkingBrake = false;
    PlayerMut().controls.throttle = 1.0f;
}

void GameSimulation::UpdateBenchmarkFrame(double elapsedMeasuredSec, double frameDtSec, float cameraAspect) {
    double t = ClampD(elapsedMeasuredSec, 0.0, 60.5);
    double dt = ClampD(frameDtSec, 0.001, 0.05);
    m_benchPrevTime = t;

    Aircraft& p = m_aircraft[0];
    Aircraft& v1 = m_aircraft[1];
    Aircraft& v2 = m_aircraft[2];
    Aircraft& manta = m_aircraft[3];
    Aircraft& v3 = m_aircraft[4];

    // Smooth helper to pose aircraft along benchmark keyframes with real velocities & prop/control animations
    auto PoseAircraft = [&](Aircraft& ac, const Vec3& posNow, const Vec3& velNow,
                            float headingDeg, float pitchDeg, float bankDeg, float thr, float gear, float flaps) {
        ac.active = true;
        ac.prevPos = ac.pos;
        ac.prevRot = ac.rot;
        ac.pos = posNow;
        ac.vel = velNow;
        ac.rot = Quat::FromHeadingPitchBank(headingDeg, pitchDeg, bankDeg);
        ac.trueAirspeed = velNow.Length();
        ac.indicatedAirspeed = ac.trueAirspeed * std::sqrt(AirDensityAtAltitude(posNow.y) / 1.225f);
        ac.groundSpeed = std::sqrt(velNow.x * velNow.x + velNow.z * velNow.z);
        ac.verticalSpeed = velNow.y;
        ac.altitudeASL = posNow.y;
        ac.heightAGL = std::max(0.0f, posNow.y - m_world.GetSurfaceHeight(posNow.x, posNow.z));
        ac.gearDeploy = gear;
        ac.flapDeploy = flaps;
        ac.controls.throttle = thr;
        ac.controls.gearDownCmd = (gear > 0.5f);
        ac.controls.flapCmd = (flaps > 0.7f) ? FlapSetting::Landing : ((flaps > 0.2f) ? FlapSetting::Takeoff : FlapSetting::Up);
        ac.hasTakenOff = (ac.heightAGL > 3.0f);
        ac.leftWheelOnGround = ac.rightWheelOnGround = (ac.heightAGL < 2.2f && gear > 0.9f);
        ac.tailWheelOnGround = (ac.leftWheelOnGround && pitchDeg > 5.0f);
        ac.onRunway = m_world.IsOnRunway(posNow.x, posNow.z, 2.0f);
        const AircraftSpec& s = ac.Spec();
        for (int e = 0; e < s.engineCount; ++e) {
            bool aliveE = ac.IsEngineAlive(e);
            ac.engineRpm[e] = aliveE ? Lerp(s.idleRpm, s.maxRpm, thr) : 260.0f;
            ac.propAngleRad[e] = std::fmod(ac.propAngleRad[e] + (ac.engineRpm[e] * kTwoPi / 60.0f) * static_cast<float>(dt), kTwoPi);
        }
        ac.aileronDefl = Clamp(bankDeg / 55.0f, -1.0f, 1.0f);
        ac.elevatorDefl = Clamp(pitchDeg / 22.0f, -1.0f, 1.0f);
        // Decrement weapon/hit flash timers in benchmark mode so flashes never stick across segments!
        ac.recentHitFlash = std::max(0.0f, ac.recentHitFlash - static_cast<float>(dt) * 3.5f);
        ac.rocketCooldown = std::max(0.0f, ac.rocketCooldown - static_cast<float>(dt));
        for (int g = 0; g < 4; ++g) {
            ac.gunCooldown[g] = std::max(0.0f, ac.gunCooldown[g] - static_cast<float>(dt));
            ac.muzzleFlashTimer[g] = std::max(0.0f, ac.muzzleFlashTimer[g] - static_cast<float>(dt));
        }
        if (ac.leftWheelOnGround) {
            ac.wheelSpinRad = std::fmod(ac.wheelSpinRad + (ac.groundSpeed / s.wheelRadius) * static_cast<float>(dt), kTwoPi);
        }
    };

    float tf = static_cast<float>(t);

    if (t < 10.0) {
        // 0-10 s: Full-power runway acceleration, tail lift (~4-7 s), rotation & liftoff (~8-10 s)
        m_phase = MissionPhase::Takeoff;
        m_camera.SetMode(CameraMode::Chase);
        float u = tf / 10.0f;
        float speed = Lerp(8.0f, 58.0f, std::pow(u, 1.25f));
        float north = -690.0f + 560.0f * std::pow(u, 1.75f);
        float alt = kRunwayElevation + 1.85f;
        float pitch = 10.5f;
        if (tf < 4.0f) {
            pitch = Lerp(10.5f, 8.0f, tf / 4.0f);
        } else if (tf < 7.2f) {
            // Tail lifts smoothly off runway!
            pitch = Lerp(8.0f, 1.2f, (tf - 4.0f) / 3.2f);
            alt = kRunwayElevation + Lerp(1.85f, 2.02f, (tf - 4.0f) / 3.2f);
        } else {
            // Rotation & liftoff!
            float lr = (tf - 7.2f) / 2.8f;
            pitch = Lerp(1.2f, 11.5f, SmoothStep(0.0f, 1.0f, lr));
            alt = kRunwayElevation + 2.02f + 26.0f * std::pow(SmoothStep(0.18f, 1.0f, lr), 1.8f);
        }
        PoseAircraft(p, FromENU(0.0f, north, alt), FromENU(0.0f, speed, (tf > 7.8f) ? 14.0f : 0.0f),
                     0.0f, pitch, 0.0f, 1.0f, 1.0f, 0.45f);
        m_selectedTargetId = -1;
    } else if (t < 20.0) {
        // 10-20 s: Gear retraction (10-13 s), low coastal pass over north shore with East Head lighthouse prominently to the right, then bank to channel!
        m_phase = MissionPhase::Takeoff;
        m_camera.SetMode(CameraMode::Chase);
        float u = (tf - 10.0f) / 10.0f;
        float gear = 1.0f - Saturate((tf - 10.2f) / 3.0f);
        float flaps = 0.45f * (1.0f - Saturate((tf - 12.2f) / 1.8f));
        // At t=16 s (u=0.6): player at east=360, north=840, alt=115 heading 026 deg -> East Head lighthouse (1150, 1450, 62..98) stands right ahead-right over the rocky cliffs & sunlit sea!
        float east  = Lerp(0.0f, 440.0f, SmoothStep(0.0f, 0.72f, u)) - 180.0f * SmoothStep(0.72f, 1.0f, u);
        float north = Lerp(-130.0f, 1520.0f, u);
        float alt   = Lerp(46.0f, 118.0f, SmoothStep(0.0f, 0.65f, u)) + 70.0f * SmoothStep(0.65f, 1.0f, u);
        float hdg   = Lerp(16.0f, 28.0f, SmoothStep(0.0f, 0.62f, u)) - 52.0f * SmoothStep(0.66f, 1.0f, u);
        float bank  = Lerp(8.0f, 12.0f, SmoothStep(0.0f, 0.58f, u)) - 44.0f * SmoothStep(0.66f, 0.96f, u);
        float spd   = Lerp(64.0f, 118.0f, u);
        Vec3 dir = Quat::FromHeadingPitchBank(hdg, 3.5f, 0.0f).Forward();
        PoseAircraft(p, FromENU(east, north, alt), dir * spd, hdg, 3.5f, bank, 1.0f, gear, flaps);
    } else if (t < 30.0) {
        // 20-30 s: Two Vipers cross ahead, player banks in pursuit and fires gun bursts with visible tracers & wing impacts!
        m_phase = MissionPhase::ClearChannel;
        m_camera.SetMode(CameraMode::Chase);
        float u = (tf - 20.0f) / 10.0f;
        float east = Lerp(-140.0f, -340.0f, u);
        float north = Lerp(1780.0f, 2980.0f, u);
        float alt = Lerp(220.0f, 640.0f, SmoothStep(0.0f, 1.0f, u));
        float hdg = Lerp(-22.0f, -14.0f, u);
        float bank = Lerp(-34.0f, -18.0f, SmoothStep(0.0f, 0.7f, u));
        Vec3 pPos = FromENU(east, north, alt);
        Vec3 pFwd = Quat::FromHeadingPitchBank(hdg, 9.0f, 0.0f).Forward();
        PoseAircraft(p, pPos, pFwd * 124.0f, hdg, 9.0f, bank, 0.95f, 0.0f, 0.0f);

        // Lead Viper crossing left-to-right into gun convergence (~220 m ahead)
        Vec3 v1Pos = pPos + pFwd * Lerp(310.0f, 210.0f, u) + p.rot.Right() * Lerp(-85.0f, 6.0f, SmoothStep(0.0f, 0.65f, u)) + Vec3{0, Lerp(30.0f, 4.0f, u), 0};
        PoseAircraft(v1, v1Pos, pFwd * 112.0f, hdg + 14.0f, 6.0f, 24.0f, 0.9f, 0.0f, 0.0f);

        // Wingman Viper higher & off to starboard
        Vec3 v2Pos = pPos + pFwd * Lerp(420.0f, 290.0f, u) + p.rot.Right() * Lerp(130.0f, 75.0f, u) + Vec3{0, 68.0f, 0};
        PoseAircraft(v2, v2Pos, pFwd * 115.0f, hdg - 12.0f, 8.0f, -28.0f, 0.9f, 0.0f, 0.0f);

        m_selectedTargetId = 1;
        // Fire visible gun bursts between 23.8 s and 28.8 s with wing hits & smoke developing!
        p.controls.fireGuns = (tf >= 23.8f && tf <= 28.8f);
        if (tf >= 25.0f && !m_benchFiredGuns) {
            m_benchFiredGuns = true;
            std::vector<HitCallbackInfo> dummy;
            m_combat.ApplyComponentDamage(v1, DamageComponent::RightWing, 28.0f, v1.LocalToWorld({2.6f, 0.0f, -0.3f}), {0, 1, 0}, false, 0, true, false, dummy);
            m_combat.ApplyComponentDamage(v1, DamageComponent::Engine0, 26.0f, v1.LocalToWorld({0.0f, 0.2f, -2.5f}), {0, 1, 0}, false, 0, true, false, dummy);
        }
    } else if (t < 38.0) {
        // 30-38 s: Cowling camera following smoking Viper through edge of west-channel cloud bank into bright sun!
        m_phase = MissionPhase::ClearChannel;
        m_camera.SetMode(CameraMode::Cowling);
        p.controls.fireGuns = (tf >= 33.5f && tf <= 35.2f);
        float u = (tf - 30.0f) / 8.0f;
        // Skim straight through the cloud edge around (-720, 4450, 820) and emerge into sun at (-1050, 5150, 900)
        Vec3 pPos = FromENU(Lerp(-520.0f, -1080.0f, u), Lerp(4050.0f, 5180.0f, u), Lerp(790.0f, 890.0f, u));
        Vec3 pFwd = Normalize(FromENU(-1080.0f, 5180.0f, 890.0f) - FromENU(-520.0f, 4050.0f, 790.0f));
        float hdg = HeadingDegFromDir(pFwd);
        PoseAircraft(p, pPos, pFwd * 128.0f, hdg, 4.5f, -14.0f * std::sin(u * kPi), 0.95f, 0.0f, 0.0f);

        // Smoking Viper right in front of cowling gunsight (~170 m ahead)
        Vec3 v1Pos = pPos + pFwd * 165.0f + Vec3{std::sin(u * 3.5f) * 18.0f, 4.0f, 0.0f};
        PoseAircraft(v1, v1Pos, pFwd * 120.0f, hdg + 5.0f, 3.0f, -22.0f, 0.7f, 0.0f, 0.0f);
        v1.integrity[static_cast<int>(DamageComponent::Engine0)] = 10.0f; // Heavy smoke & occasional flame!
        v2.active = false;
        m_selectedTargetId = 1;
    } else if (t < 48.0) {
        // 38-48 s: Return to chase view, approach twin-engine Manta, fire 2 rockets -> direct hit, engine fire, asymmetric roll!
        m_phase = MissionPhase::InterceptStrike;
        m_camera.SetMode(CameraMode::Chase);
        p.controls.fireGuns = false;
        v1.active = false;
        v2.active = false;
        float u = (tf - 38.0f) / 10.0f;

        // Over channel south of North Island, heading SW toward harbor with bright sunlight on Manta!
        Vec3 pPos = FromENU(Lerp(680.0f, -220.0f, u), Lerp(4450.0f, 3650.0f, u), Lerp(520.0f, 430.0f, u));
        Vec3 pFwd = Normalize(FromENU(-220.0f, 3650.0f, 430.0f) - FromENU(680.0f, 4450.0f, 520.0f));
        float hdg = HeadingDegFromDir(pFwd);
        PoseAircraft(p, pPos, pFwd * 116.0f, hdg, -3.5f, 10.0f * std::sin(u * kPi), 0.92f, 0.0f, 0.0f);

        // Manta ahead ~210 m closing to 125 m; after rocket hit at 44.5 s it burns on left engine & rolls asymmetrically!
        float asymBank = (tf > 44.5f) ? Lerp(0.0f, -34.0f, Saturate((tf - 44.5f) / 3.0f)) : -8.0f;
        float asymDrop = (tf > 44.5f) ? Lerp(0.0f, -55.0f, Saturate((tf - 44.5f) / 3.5f)) : 0.0f;
        Vec3 mPos = pPos + pFwd * Lerp(225.0f, 130.0f, u) + Vec3{0.0f, 8.0f + asymDrop * 0.4f, 0.0f};
        PoseAircraft(manta, mPos, pFwd * 92.0f + Vec3{0, (tf > 44.5f) ? -14.0f : 0.0f, 0},
                     hdg + ((tf > 44.5f) ? -12.0f : 4.0f), (tf > 44.5f) ? -9.0f : -2.0f, asymBank, 0.85f, 0.0f, 0.0f);
        m_selectedTargetId = 3;

        if (tf >= 40.6f && !m_benchFiredRocket1) {
            m_benchFiredRocket1 = true;
            p.controls.fireRocket = true;
        }
        if (tf >= 41.3f && !m_benchFiredRocket2) {
            m_benchFiredRocket2 = true;
            p.controls.fireRocket = true;
        }
        if (tf >= 44.5f && manta.IntegrityFrac(DamageComponent::Engine0) > 0.2f) {
            // Left engine knocked out & burning visibly (asymmetric motion!)
            std::vector<HitCallbackInfo> dummy;
            m_combat.ApplyComponentDamage(manta, DamageComponent::Engine0, 65.0f,
                                          manta.LocalToWorld(manta.Spec().enginePos[0]), {0, 1, 0},
                                          true, 0, true, true, dummy);
            m_combat.SpawnMajorExplosion(manta.LocalToWorld(manta.Spec().enginePos[0]), 1.1f, false);
        }
    } else if (t < 56.0) {
        // 48-56 s: Major Manta breakup (50.3 s) right in front of chase camera (detached wing, tumbling engine, fiery smoke)
        //          followed by towering water impact splash (54.2 s) framed cleanly in the same shot at 55 s!
        m_phase = MissionPhase::InterceptStrike;
        m_camera.SetMode(CameraMode::Chase);
        float u = (tf - 48.0f) / 8.0f;

        Vec3 pPos = FromENU(Lerp(-220.0f, -680.0f, u), Lerp(3650.0f, 3080.0f, u), Lerp(245.0f, 168.0f, u));
        Vec3 pFwd = Normalize(FromENU(-680.0f, 3080.0f, 168.0f) - FromENU(-220.0f, 3650.0f, 245.0f));
        float hdg = HeadingDegFromDir(pFwd);
        PoseAircraft(p, pPos, pFwd * 92.0f, hdg, -7.0f, 10.0f, 0.82f, 0.0f, 0.0f);

        if (tf < 50.2f) {
            // Burning Manta rolling steeply right ahead before catastrophic mid-air breakup
            Vec3 mPos = pPos + pFwd * 130.0f + Vec3{0.0f, 6.0f, 0.0f};
            PoseAircraft(manta, mPos, pFwd * 84.0f + Vec3{0, -14.0f, 0}, hdg - 18.0f, -12.0f, -52.0f, 0.35f, 0.0f, 0.0f);
        } else if (!m_benchMantaBreakup) {
            m_benchMantaBreakup = true;
            // Place breakup directly in front of player's line of sight so detached wing, engine & fiery blast fill frame at 51 s!
            Vec3 breakPos = pPos + pFwd * 125.0f + Vec3{0.0f, 12.0f, 0.0f};
            manta.pos = breakPos;
            manta.prevPos = breakPos;
            manta.vel = pFwd * 88.0f + Vec3{0.0f, -22.0f, 0.0f};
            m_combat.TriggerCatastrophicBreakup(manta, {0.0f, 1.0f, 0.0f});
            m_combat.SpawnMajorExplosion(breakPos, 1.85f, false);
        }

        // Let Manta wreck & detached wing/engine tumble visibly ahead of player into the sea!
        if (m_benchMantaBreakup && manta.active) {
            manta.prevPos = manta.pos;
            manta.prevRot = manta.rot;
            manta.vel.y -= kGravity * static_cast<float>(dt) * 1.1f;
            manta.pos += manta.vel * static_cast<float>(dt);
            manta.rot = IntegrateQuatBody(manta.rot, manta.omegaBody, static_cast<float>(dt));
            if (manta.pos.y <= 1.0f && !m_benchWaterImpact) {
                m_benchWaterImpact = true;
                m_combat.TriggerSurfaceImpact(manta, {manta.pos.x, 0.0f, manta.pos.z}, {0, 1, 0}, true, 6.0e7f);
            }
        }
        // Frame dramatic water impact column & expanding foam rings cleanly in mid-frame at 54.2 s -> iconic 55 s capture!
        if (tf >= 54.15f && !m_benchWaterImpact) {
            m_benchWaterImpact = true;
            manta.active = false; // Wreck impacts sea and sinks under the spray column
            Vec3 horizFwd = NormalizeOr({pFwd.x, 0.0f, pFwd.z}, {0, 0, -1});
            Vec3 impactPt = {pPos.x + horizFwd.x * 380.0f, 0.0f, pPos.z + horizFwd.z * 380.0f};
            m_combat.SpawnWaterSplash(impactPt, 2.8f);
            m_combat.SpawnMajorExplosion(impactPt + Vec3{0.0f, 10.0f, 0.0f}, 1.45f, true);
        }
        m_selectedTargetId = -1;
    } else {
        // 56-60 s: Bank away above the Harbor with surviving escort Viper, drifting smoke & shoreline/cargo ship in view!
        m_phase = MissionPhase::ReturnToBase;
        m_camera.SetMode(CameraMode::Chase);
        float u = (tf - 56.0f) / 4.0f;
        Vec3 pPos = FromENU(Lerp(-860.0f, -1240.0f, u), Lerp(2950.0f, 2580.0f, u), Lerp(310.0f, 235.0f, u));
        float hdg = Lerp(235.0f, 275.0f, u);
        float bank = Lerp(24.0f, 44.0f, u);
        Vec3 pFwd = Quat::FromHeadingPitchBank(hdg, -3.0f, 0.0f).Forward();
        PoseAircraft(p, pPos, pFwd * 114.0f, hdg, -3.0f, bank, 0.85f, 0.0f, 0.0f);

        // Surviving Viper banking over harbor breakwaters & cargo ship in background
        Vec3 v3Pos = FromENU(-1480.0f, 2640.0f, 210.0f) + Vec3{u * 140.0f, 15.0f * u, -u * 80.0f};
        PoseAircraft(v3, v3Pos, FromENU(60.0f, 40.0f, 8.0f), 55.0f, 5.0f, 32.0f, 0.9f, 0.0f, 0.0f);
        m_selectedTargetId = 4;
    }

    // Process weapons, particles, debris & explosions with fixed substeps for silky particle trajectories
    m_accumulator += dt;
    while (m_accumulator >= kFixedPhysicsDt) {
        float fdt = static_cast<float>(kFixedPhysicsDt);
        m_combat.ProcessAircraftWeapons(p, fdt);
        m_combat.Step(fdt, SimTimeSec(), m_world, m_aircraft, m_camera.Position(), m_stepHits);
        m_accumulator -= kFixedPhysicsDt;
        m_tickCount++;
    }
    m_renderAlpha = 1.0f;
    m_missionClockSec = tf;

    UpdateRadarAndVisibility(static_cast<float>(dt));
    m_camera.Update(static_cast<float>(dt), SimTimeSec(), m_world, p, 1.0f, cameraAspect, false, p.pos);
}

} // namespace bw
