#include "core/GameSim.h"
#include <fstream>
#include <sstream>

namespace bw {

GameSim::GameSim() {
    RestartMission();
}

void GameSim::SetBestScoreFilePath(const std::string& path) {
    m_bestScorePath = path;
    LoadBestScore();
}

void GameSim::LoadBestScore() {
    std::ifstream in(m_bestScorePath);
    if (in.is_open()) {
        int val = 0;
        if (in >> val) {
            m_bestScore = std::clamp(val, 0, 6500);
        }
    }
}

void GameSim::SaveBestScore() const {
    std::ofstream out(m_bestScorePath, std::ios::trunc);
    if (out.is_open()) {
        out << m_bestScore << "\n";
    }
}

void GameSim::RestartMission() {
    m_combat.Reset();
    m_ai.Reset();
    m_aircraft.clear();
    m_radarContacts.clear();

    // Initialize Player Kestrel K-1 at (east=0, north=-690, alt=18) facing North (000),
    // engine idling, brakes held, flaps in TAKEOFF, throttle at idle.
    AircraftState player{};
    InitializeAircraft(
        player,
        /*id=*/1,
        AircraftType::KestrelK1,
        /*isPlayer=*/true,
        GeoToWorld(World::kPlayerStartEast, World::kPlayerStartNorth, World::kRunwayAltitude),
        /*headingDeg=*/0.0f,
        /*initialSpeedMps=*/0.0f,
        /*onGroundStart=*/true);
    m_aircraft.push_back(player);

    m_camera.Reset(m_aircraft[0], m_world);

    m_phase = MissionPhase::Ready;
    m_paused = false;
    m_pauseMenuIndex = 0;
    m_accumulatorSec = 0.0f;
    m_interpAlpha = 0.0f;
    m_physicsTick = 0;
    m_droppedSteps = 0;
    m_simTimeSec = 0.0f;
    m_missionTimeSec = 0.0f;

    m_playerHasTakenOff = false;
    m_wave1Spawned = false;
    m_wave2Spawned = false;
    m_enemiesDestroyed = 0;
    m_selectedTargetId = -1;

    m_hasWaypoint = false;
    m_waypointWorld = GeoToWorld(0.0f, 3200.0f, 550.0f);
    m_waypointLabel = "CHANNEL";

    m_objectiveText = "TAKE OFF AND PATROL THE CHANNEL";
    m_contextPromptText.clear();
    m_bannerMessage.clear();
    m_bannerTimerSec = 0.0f;
    m_failureReason.clear();
    m_aftermathTimerSec = 0.0f;
    m_runwayStopHoldSec = 0.0f;
    m_ammoDepletedGraceSec = 0.0f;

    m_nearBoundaryWarning = false;
    m_outsidePatrolArea = false;
    m_boundaryCountdownSec = 20.0f;

    m_score = 0;
    m_landingScore = 0;

    m_smoothedPitchKey = 0.0f;
    m_smoothedRollKey = 0.0f;
    m_smoothedYawKey = 0.0f;

    if (m_recordingInputs) {
        m_recordedEvents.clear();
        m_lastRecordedInput = PlayerInputState{};
    }
    if (m_replayingInputs) {
        m_replayCursor = 0;
        m_currentReplayState = PlayerInputState{};
    }
}

void GameSim::SetPaused(bool paused) {
    m_paused = paused;
    if (paused) {
        m_smoothedPitchKey = 0.0f;
        m_smoothedRollKey = 0.0f;
        m_smoothedYawKey = 0.0f;
        if (!m_aircraft.empty()) {
            m_aircraft[0].controls.fireGuns = false;
        }
    }
}

void GameSim::StartRecordingInputs() {
    m_recordingInputs = true;
    m_replayingInputs = false;
    m_recordedEvents.clear();
    m_lastRecordedInput = PlayerInputState{};
}

bool GameSim::SaveRecordedInputs(const std::string& filePath) const {
    std::ofstream out(filePath, std::ios::trunc);
    if (!out.is_open()) return false;
    out << "BREAKWATER_INPUT_V1 " << kFixedWorldSeed << "\n";
    for (const auto& ev : m_recordedEvents) {
        const auto& i = ev.input;
        out << ev.tick << " "
            << i.throttleUp << " " << i.throttleDown << " "
            << i.pitchDown << " " << i.pitchUp << " "
            << i.rollLeft << " " << i.rollRight << " "
            << i.yawLeft << " " << i.yawRight << " "
            << i.wheelBrakes << " " << i.fireGuns << " "
            << i.pressEnter << " " << i.pressGear << " "
            << i.pressFlaps << " " << i.pressRocket << " "
            << i.pressCycleTarget << " " << i.pressToggleCamera << " "
            << i.holdLookBack << "\n";
    }
    return true;
}

bool GameSim::LoadReplayInputs(const std::string& filePath) {
    std::ifstream in(filePath);
    if (!in.is_open()) return false;
    std::string header;
    uint32_t seed = 0;
    if (!(in >> header >> seed) || header != "BREAKWATER_INPUT_V1") return false;

    m_recordedEvents.clear();
    RecordedInputEvent ev{};
    while (in >> ev.tick
              >> ev.input.throttleUp >> ev.input.throttleDown
              >> ev.input.pitchDown >> ev.input.pitchUp
              >> ev.input.rollLeft >> ev.input.rollRight
              >> ev.input.yawLeft >> ev.input.yawRight
              >> ev.input.wheelBrakes >> ev.input.fireGuns
              >> ev.input.pressEnter >> ev.input.pressGear
              >> ev.input.pressFlaps >> ev.input.pressRocket
              >> ev.input.pressCycleTarget >> ev.input.pressToggleCamera
              >> ev.input.holdLookBack) {
        m_recordedEvents.push_back(ev);
    }

    m_replayingInputs = true;
    m_recordingInputs = false;
    RestartMission();
    return true;
}

void GameSim::UpdateFrame(float frameDt, const PlayerInputState& liveInput, float viewportAspect) {
    if (m_paused) {
        return;
    }

    float safeDt = Clamp(frameDt, 0.0f, 0.5f);
    m_accumulatorSec += safeDt;

    int stepsThisFrame = 0;
    PlayerInputState pendingInput = liveInput;

    while (m_accumulatorSec >= kFixedDt) {
        if (stepsThisFrame >= kMaxSubstepsPerFrame) {
            uint64_t dropped = static_cast<uint64_t>(std::floor(m_accumulatorSec / kFixedDt));
            m_droppedSteps += dropped;
            m_accumulatorSec = std::fmod(m_accumulatorSec, kFixedDt);
            break;
        }

        StepFixedTick(pendingInput);

        // Clear one-shot edge pulses after consuming on the first physics tick of this frame!
        pendingInput.pressEnter = false;
        pendingInput.pressGear = false;
        pendingInput.pressFlaps = false;
        pendingInput.pressRocket = false;
        pendingInput.pressCycleTarget = false;
        pendingInput.pressToggleCamera = false;

        m_accumulatorSec -= kFixedDt;
        stepsThisFrame++;
    }

    m_interpAlpha = Saturate(m_accumulatorSec / kFixedDt);
    m_camera.Update(
        m_aircraft[0],
        m_world,
        viewportAspect,
        m_combat.GetTelemetry().cameraShakeImpulse,
        m_interpAlpha,
        std::max(safeDt, 1e-4f));
}

void GameSim::ApplyPlayerInputToControls(const PlayerInputState& in, float dt) {
    AircraftState& player = m_aircraft[0];

    if (in.pressToggleCamera) {
        m_camera.TogglePrimaryMode();
    }
    m_camera.SetLookBackward(in.holdLookBack);

    if (in.pressCycleTarget) {
        CycleSelectedTarget();
    }

    // Handle Enter on READY or Results screens
    if (m_phase == MissionPhase::Ready) {
        // Engine runs & control surfaces can move for inspection, automatic parking brake holds aircraft!
        player.controls.brakes = true;
        player.controls.throttle = 0.0f;
        player.controls.fireGuns = false;
        player.controls.fireRocketPulse = false;

        float targetPitch = (in.pitchUp ? 1.0f : 0.0f) - (in.pitchDown ? 1.0f : 0.0f);
        float targetRoll  = (in.rollRight ? 1.0f : 0.0f) - (in.rollLeft ? 1.0f : 0.0f);
        float targetYaw   = (in.yawRight ? 1.0f : 0.0f) - (in.yawLeft ? 1.0f : 0.0f);
        m_smoothedPitchKey = Lerp(m_smoothedPitchKey, targetPitch, Saturate(10.0f * dt));
        m_smoothedRollKey  = Lerp(m_smoothedRollKey,  targetRoll,  Saturate(10.0f * dt));
        m_smoothedYawKey   = Lerp(m_smoothedYawKey,   targetYaw,   Saturate(10.0f * dt));
        player.controls.pitchInput = m_smoothedPitchKey;
        player.controls.rollInput  = m_smoothedRollKey;
        player.controls.yawInput   = m_smoothedYawKey;

        if (in.pressEnter) {
            m_phase = MissionPhase::Takeoff;
            player.controls.brakes = false; // Release automatic parking brake!
            m_missionTimeSec = 0.0f;
        }
        return;
    }

    if (m_phase == MissionPhase::MissionComplete || m_phase == MissionPhase::MissionFailed) {
        player.controls.fireGuns = false;
        player.controls.fireRocketPulse = false;
        if (m_phase == MissionPhase::MissionComplete) {
            player.controls.brakes = true;
            player.controls.throttle = 0.0f;
        }
        if (in.pressEnter) {
            RestartMission();
            // Immediately enter active takeoff if player retries with Enter!
            m_phase = MissionPhase::Takeoff;
            m_aircraft[0].controls.brakes = false;
        }
        return;
    }

    // Active Mission Flight Controls:
    // W / S: 35 percentage points per second (0.35 / s), retained on release!
    float throttleDelta = ((in.throttleUp ? 1.0f : 0.0f) - (in.throttleDown ? 1.0f : 0.0f)) * 0.35f * dt;
    player.controls.throttle = Clamp(player.controls.throttle + throttleDelta, 0.0f, 1.0f);

    // Smooth digital pitch, roll, yaw inputs into continuous surface deflections; return toward neutral on release
    float rawPitch = (in.pitchUp ? 1.0f : 0.0f) - (in.pitchDown ? 1.0f : 0.0f);
    float rawRoll  = (in.rollRight ? 1.0f : 0.0f) - (in.rollLeft ? 1.0f : 0.0f);
    float rawYaw   = (in.yawRight ? 1.0f : 0.0f) - (in.yawLeft ? 1.0f : 0.0f);

    float attackRate = 8.5f;
    float returnRate = 10.5f;
    m_smoothedPitchKey = Lerp(m_smoothedPitchKey, rawPitch, Saturate((std::fabs(rawPitch) > 0.01f ? attackRate : returnRate) * dt));
    m_smoothedRollKey  = Lerp(m_smoothedRollKey,  rawRoll,  Saturate((std::fabs(rawRoll)  > 0.01f ? attackRate : returnRate) * dt));
    m_smoothedYawKey   = Lerp(m_smoothedYawKey,   rawYaw,   Saturate((std::fabs(rawYaw)   > 0.01f ? attackRate : returnRate) * dt));

    player.controls.pitchInput = m_smoothedPitchKey;
    player.controls.rollInput  = m_smoothedRollKey;
    player.controls.yawInput   = m_smoothedYawKey;
    player.controls.brakes     = in.wheelBrakes;
    player.controls.fireGuns   = in.fireGuns;
    if (in.pressRocket) {
        player.controls.fireRocketPulse = true;
    }

    // G: Toggle landing gear (FlightModel enforces weight-on-wheels lock)
    if (in.pressGear) {
        if (!player.weightOnWheels) {
            player.gearTargetDown = !player.gearTargetDown;
        }
    }

    // F: Unambiguous flap cycle: TAKEOFF -> UP -> LANDING -> TAKEOFF
    if (in.pressFlaps) {
        switch (player.flapTarget) {
            case FlapMode::Takeoff: player.flapTarget = FlapMode::Up;      break;
            case FlapMode::Up:      player.flapTarget = FlapMode::Landing; break;
            case FlapMode::Landing: player.flapTarget = FlapMode::Takeoff; break;
        }
    }
}

void GameSim::StepFixedTick(const PlayerInputState& rawTickInput) {
    PlayerInputState tickInput = rawTickInput;

    // Input replay or recording by exact physics tick!
    if (m_replayingInputs) {
        // Clear previous tick's one-shot pulses
        m_currentReplayState.pressEnter = false;
        m_currentReplayState.pressGear = false;
        m_currentReplayState.pressFlaps = false;
        m_currentReplayState.pressRocket = false;
        m_currentReplayState.pressCycleTarget = false;
        m_currentReplayState.pressToggleCamera = false;

        while (m_replayCursor < m_recordedEvents.size() &&
               m_recordedEvents[m_replayCursor].tick == m_physicsTick) {
            m_currentReplayState = m_recordedEvents[m_replayCursor].input;
            m_replayCursor++;
        }
        tickInput = m_currentReplayState;
    } else if (m_recordingInputs) {
        if (m_physicsTick == 0 || !tickInput.EqualsButtons(m_lastRecordedInput)) {
            m_recordedEvents.push_back({m_physicsTick, tickInput});
            m_lastRecordedInput = tickInput;
        }
        // Reset recorded edge pulses in m_lastRecordedInput so next tick records release cleanly
        m_lastRecordedInput.pressEnter = false;
        m_lastRecordedInput.pressGear = false;
        m_lastRecordedInput.pressFlaps = false;
        m_lastRecordedInput.pressRocket = false;
        m_lastRecordedInput.pressCycleTarget = false;
        m_lastRecordedInput.pressToggleCamera = false;
    }

    uint64_t prevTick = m_physicsTick;
    ApplyPlayerInputToControls(tickInput, kFixedDt);
    // If ApplyPlayerInputToControls triggered RestartMission() on results screen, don't double-increment tick 0
    if (m_physicsTick == 0 && prevTick != 0) {
        return;
    }

    m_simTimeSec += kFixedDt;
    if (m_phase != MissionPhase::Ready &&
        m_phase != MissionPhase::MissionComplete &&
        m_phase != MissionPhase::MissionFailed) {
        m_missionTimeSec += kFixedDt;
    }
    if (m_phase == MissionPhase::MissionFailed) {
        m_aftermathTimerSec = std::min(4.0f, m_aftermathTimerSec + kFixedDt);
    }

    // 1. Step AI decisions & continuous flight controls
    m_ai.Step(m_aircraft, m_world, m_simTimeSec, m_playerHasTakenOff, kFixedDt);

    // 2. Step 6-DOF Aircraft Physics & Surface Collisions
    for (size_t i = 0; i < m_aircraft.size(); ++i) {
        StepEvents ev{};
        StepAircraftPhysics(m_aircraft[i], m_world, kFixedDt, &ev);

        if (ev.tireTouchdownSmoke) {
            m_combat.SpawnLandImpactEffects(ev.impactPoint, ev.impactNormal, 0.22f);
        }
        if (ev.bellySlide) {
            m_combat.SpawnLandImpactEffects(ev.impactPoint, ev.impactNormal, 0.35f);
        }
        if (ev.hardCrash) {
            if (ev.waterImpact) {
                m_combat.SpawnWaterImpactEffects(ev.impactPoint, 1.25f);
                m_combat.TriggerCatastrophicBreakup(m_aircraft[i], m_world, {0.0f, 1.0f, 0.0f});
            } else {
                m_combat.SpawnLandImpactEffects(ev.impactPoint, ev.impactNormal, 1.15f);
                m_combat.TriggerCatastrophicBreakup(m_aircraft[i], m_world, ev.impactNormal);
            }
        }
    }

    // Mid-air aircraft-to-aircraft collision check
    for (size_t i = 0; i < m_aircraft.size(); ++i) {
        if (!m_aircraft[i].active || m_aircraft[i].crashedOnSurface) continue;
        for (size_t j = i + 1; j < m_aircraft.size(); ++j) {
            if (!m_aircraft[j].active || m_aircraft[j].crashedOnSurface) continue;
            float rSum = (m_aircraft[i].type == AircraftType::MantaM2 ? 7.5f : 4.5f) +
                         (m_aircraft[j].type == AircraftType::MantaM2 ? 7.5f : 4.5f);
            if ((m_aircraft[i].position - m_aircraft[j].position).LengthSq() < rSum * rSum) {
                // Component box overlap check so wingtip gap misses don't falsely collide
                std::array<ComponentCollisionBox, 7> boxesA{}, boxesB{};
                int nA = GetAircraftCollisionBoxes(m_aircraft[i], boxesA);
                int nB = GetAircraftCollisionBoxes(m_aircraft[j], boxesB);
                bool hit = false;
                for (int a = 0; a < nA && !hit; ++a) {
                    Vec3 cA = m_aircraft[i].position + m_aircraft[i].orientation.Rotate(boxesA[a].localCenter);
                    float rA = boxesA[a].localHalfExtents.Length() * 0.72f;
                    for (int b = 0; b < nB; ++b) {
                        OBB obbB{
                            m_aircraft[j].position + m_aircraft[j].orientation.Rotate(boxesB[b].localCenter),
                            boxesB[b].localHalfExtents,
                            m_aircraft[j].orientation
                        };
                        if (IntersectSphereOBB(cA, rA, obbB)) {
                            hit = true;
                            break;
                        }
                    }
                }
                if (hit) {
                    m_combat.TriggerCatastrophicBreakup(m_aircraft[i], m_world, (m_aircraft[i].position - m_aircraft[j].position).Normalized());
                    m_combat.TriggerCatastrophicBreakup(m_aircraft[j], m_world, (m_aircraft[j].position - m_aircraft[i].position).Normalized());
                }
            }
        }
    }

    // 3. Step Weapons, Projectiles, Component Hits, Debris & World-Space Particles
    m_combat.Step(m_aircraft, m_world, kFixedDt);

    // 4. Evaluate Enemy Kills (strictly once per enemy upon breakup, crash, or irreversible wing/tail detachment)
    for (size_t i = 1; i < m_aircraft.size(); ++i) {
        AircraftState& enemy = m_aircraft[i];
        if (!enemy.active || enemy.countedAsDestroyed) continue;

        bool irreversiblyDestroyed = enemy.catastrophicallyDestroyed ||
                                     enemy.crashedOnSurface ||
                                     enemy.leftWingDetached ||
                                     enemy.rightWingDetached ||
                                     enemy.tailDetached;
        if (irreversiblyDestroyed) {
            enemy.countedAsDestroyed = true;
            m_enemiesDestroyed++;
            int pts = (enemy.type == AircraftType::MantaM2) ? 2000 : 1000;
            m_score += pts;

            if (enemy.type == AircraftType::MantaM2) {
                TriggerBanner("STRIKE AIRCRAFT DESTROYED +2000", 3.2f);
            } else {
                TriggerBanner("HOSTILE FIGHTER DESTROYED +1000", 2.8f);
            }

            // Remove destroyed aircraft from targeting immediately while letting wreck fall physically!
            if (m_selectedTargetId == enemy.id) {
                m_selectedTargetId = -1;
                CycleSelectedTarget();
            }
        }
    }

    // 5. Update Mission Phases, Boundaries, Prompts, Radar & Victory/Failure
    UpdateTargetSelectionAndRadar(kFixedDt);
    UpdateMissionLogic(kFixedDt);

    m_physicsTick++;
}

void GameSim::SpawnWave1Vipers() {
    if (m_wave1Spawned) return;
    m_wave1Spawned = true;

    const float speedMps = 320.0f / 3.6f; // ~320 km/h southbound

    AircraftState v1{};
    InitializeAircraft(
        v1, /*id=*/2, AircraftType::ViperV3, false,
        GeoToWorld(-320.0f, 4700.0f, 720.0f),
        /*headingDeg=*/180.0f, speedMps, false);
    m_aircraft.push_back(v1);
    m_ai.RegisterController(v1.id, AIRole::Wave1LeadViper, v1);

    AircraftState v2{};
    InitializeAircraft(
        v2, /*id=*/3, AircraftType::ViperV3, false,
        GeoToWorld(260.0f, 4950.0f, 860.0f),
        /*headingDeg=*/180.0f, speedMps, false);
    m_aircraft.push_back(v2);
    m_ai.RegisterController(v2.id, AIRole::Wave1WingmanViper, v2);

    // Select the closer Viper automatically!
    const Vec3 playerPos = m_aircraft[0].position;
    float d1 = (v1.position - playerPos).LengthSq();
    float d2 = (v2.position - playerPos).LengthSq();
    m_selectedTargetId = (d1 <= d2) ? v1.id : v2.id;

    TriggerBanner("TWO FIGHTERS INBOUND", 4.5f);
}

void GameSim::SpawnWave2StrikeFormation() {
    if (m_wave2Spawned) return;
    m_wave2Spawned = true;

    // Nominal positions: Manta (1900, 9600, 1150), Escort Viper (2180, 9850, 1280), speed 285 km/h southwesterly toward harbor (-1500, 2600)
    Vec2 mantaGeo{1900.0f, 9600.0f};
    Vec2 escortGeo{2180.0f, 9850.0f};
    Vec2 harborGeo{-1500.0f, 2600.0f};
    Vec2 routeInboundDir = (harborGeo - mantaGeo).Normalized(); // Southwesterly
    Vec2 shiftAwayDir = -routeInboundDir;                       // Northeasterly along inbound route

    const Vec3 playerPos = m_aircraft[0].position;

    // If player is within 2 km of either spawn, shift entire formation along inbound route away from player
    // until separation >= 2 km, keeping inside 12 km patrol area and above terrain!
    for (int iter = 0; iter < 24; ++iter) {
        Vec3 mPos = GeoToWorld(mantaGeo.x, mantaGeo.y, 1150.0f);
        Vec3 ePos = GeoToWorld(escortGeo.x, escortGeo.y, 1280.0f);
        float dM = (mPos - playerPos).Length();
        float dE = (ePos - playerPos).Length();
        if (dM >= 2000.0f && dE >= 2000.0f) break;

        // Check if shifting northeast stays inside patrol radius (11.2 km safe margin around (0, 3500))
        Vec2 candM = mantaGeo + shiftAwayDir * 350.0f;
        Vec2 candE = escortGeo + shiftAwayDir * 350.0f;
        float rE = (candE - Vec2{World::kPatrolCenterEast, World::kPatrolCenterNorth}).Length();
        if (rE > World::kPatrolRadius - 800.0f) {
            // Shift forward along inbound route toward harbor instead if player climbed all the way to north boundary!
            shiftAwayDir = routeInboundDir;
            candM = mantaGeo + shiftAwayDir * 350.0f;
            candE = escortGeo + shiftAwayDir * 350.0f;
        }
        mantaGeo = candM;
        escortGeo = candE;
    }

    float mantaAlt = std::max(1150.0f, m_world.GetTerrainHeightGeo(mantaGeo.x, mantaGeo.y) + 380.0f);
    float escortAlt = std::max(1280.0f, mantaAlt + 130.0f);
    float headingDeg = WrapHeadingDeg(std::atan2(routeInboundDir.x, routeInboundDir.y) * kRadToDeg);
    const float speedMps = 285.0f / 3.6f;

    AircraftState manta{};
    InitializeAircraft(
        manta, /*id=*/4, AircraftType::MantaM2, false,
        GeoToWorld(mantaGeo.x, mantaGeo.y, mantaAlt),
        headingDeg, speedMps, false);
    m_aircraft.push_back(manta);
    m_ai.RegisterController(manta.id, AIRole::Wave2MantaStrike, manta);

    AircraftState escort{};
    InitializeAircraft(
        escort, /*id=*/5, AircraftType::ViperV3, false,
        GeoToWorld(escortGeo.x, escortGeo.y, escortAlt),
        headingDeg, speedMps, false);
    m_aircraft.push_back(escort);
    m_ai.RegisterController(escort.id, AIRole::Wave2EscortViper, escort);

    m_selectedTargetId = manta.id;
    TriggerBanner("INTERCEPT THE STRIKE AIRCRAFT", 4.8f);
}

void GameSim::CycleSelectedTarget() {
    std::vector<int> livingIds;
    for (size_t i = 1; i < m_aircraft.size(); ++i) {
        if (m_aircraft[i].active && !m_aircraft[i].countedAsDestroyed) {
            livingIds.push_back(m_aircraft[i].id);
        }
    }
    if (livingIds.empty()) {
        m_selectedTargetId = -1;
        return;
    }
    for (size_t idx = 0; idx < livingIds.size(); ++idx) {
        if (livingIds[idx] == m_selectedTargetId) {
            m_selectedTargetId = livingIds[(idx + 1) % livingIds.size()];
            return;
        }
    }
    m_selectedTargetId = livingIds[0];
}

const AircraftState* GameSim::GetSelectedTarget() const {
    if (m_selectedTargetId < 0) return nullptr;
    for (size_t i = 1; i < m_aircraft.size(); ++i) {
        if (m_aircraft[i].id == m_selectedTargetId && m_aircraft[i].active && !m_aircraft[i].countedAsDestroyed) {
            return &m_aircraft[i];
        }
    }
    return nullptr;
}

bool GameSim::IsTargetCurrentlyVisibleToPlayer(const AircraftState& target) const {
    const AircraftState& player = m_aircraft[0];
    if (!m_world.HasTerrainLineOfSight(player.position, target.position)) return false;
    float cloudTrans = m_world.ComputeCloudTransmittance(player.position, target.position, m_simTimeSec, 14);
    float playerCloud = m_world.SampleCloudDensity(player.position, m_simTimeSec);
    float dist = (target.position - player.position).Length();
    if (playerCloud > 0.55f && dist > 180.0f) return false;
    return cloudTrans > 0.22f;
}

void GameSim::UpdateTargetSelectionAndRadar(float dt) {
    if (m_selectedTargetId >= 0 && GetSelectedTarget() == nullptr) {
        CycleSelectedTarget();
    } else if (m_selectedTargetId < 0) {
        CycleSelectedTarget();
    }

    // Update radar contacts with last-known uncertain fading when sight is lost behind mountains or clouds!
    for (size_t i = 1; i < m_aircraft.size(); ++i) {
        const AircraftState& enemy = m_aircraft[i];
        RadarContact* existing = nullptr;
        for (auto& rc : m_radarContacts) {
            if (rc.aircraftId == enemy.id) {
                existing = &rc;
                break;
            }
        }
        if (enemy.countedAsDestroyed || !enemy.active) {
            if (existing) existing->uncertaintyFade = 0.0f;
            continue;
        }
        if (!existing) {
            m_radarContacts.push_back({enemy.id, enemy.type, enemy.position, false, true, 1.0f});
            existing = &m_radarContacts.back();
        }

        bool vis = IsTargetCurrentlyVisibleToPlayer(enemy);
        existing->currentlyVisible = vis;
        existing->isSelected = (enemy.id == m_selectedTargetId);
        if (vis) {
            existing->displayWorldPos = enemy.position;
            existing->uncertaintyFade = 1.0f;
        } else {
            // Keep last-known position frozen and fade out gently!
            existing->uncertaintyFade = std::max(0.15f, existing->uncertaintyFade - dt * 0.09f);
        }
    }
}

Vec3 GameSim::GetReturnToPatrolDirectionWorld() const {
    const AircraftState& player = m_aircraft[0];
    Vec3 safePoint = GeoToWorld(
        World::kPatrolCenterEast,
        World::kPatrolCenterNorth,
        std::min(player.position.y, 2600.0f));
    return (safePoint - player.position).Normalized({0.0f, 0.0f, -1.0f});
}

void GameSim::TriggerBanner(const std::string& msg, float durationSec) {
    m_bannerMessage = msg;
    m_bannerTimerSec = durationSec;
}

void GameSim::DeclareMissionFailure(const std::string& reason) {
    if (m_phase == MissionPhase::MissionFailed || m_phase == MissionPhase::MissionComplete) return;
    m_phase = MissionPhase::MissionFailed;
    m_failureReason = reason;
    m_aftermathTimerSec = 0.0f;
    m_contextPromptText = "PRESS ENTER TO RETRY";
}

void GameSim::UpdateMissionLogic(float dt) {
    if (m_bannerTimerSec > 0.0f) {
        m_bannerTimerSec = std::max(0.0f, m_bannerTimerSec - dt);
    }

    if (m_phase == MissionPhase::Ready ||
        m_phase == MissionPhase::MissionComplete ||
        m_phase == MissionPhase::MissionFailed) {
        return;
    }

    const AircraftState& player = m_aircraft[0];
    GeoPos pGeo = WorldToGeo(player.position);
    float iasKmh = player.indicatedAirspeedMps * 3.6f;

    // 1. Check Player Destruction / Unrecoverable Crash
    if (player.catastrophicallyDestroyed) {
        DeclareMissionFailure("AIRCRAFT DESTROYED");
        return;
    }
    if (player.crashedOnSurface) {
        DeclareMissionFailure("CRASH LANDED OFF GEAR");
        return;
    }
    if (player.leftWingDetached || player.rightWingDetached || player.tailDetached) {
        // Let the player see the violent aerodynamic tumble until impact or 3.5s
        if (player.heightAboveGroundM < 5.0f) {
            DeclareMissionFailure("CATASTROPHIC STRUCTURAL FAILURE");
            return;
        }
    }

    // 2. Check Patrol Boundary & Ceiling (Radius 12 km around (0, 3500), Ceiling 4000 m)
    float lateralDist = (Vec2{pGeo.east - World::kPatrolCenterEast, pGeo.north - World::kPatrolCenterNorth}).Length();
    m_nearBoundaryWarning = (lateralDist >= World::kPatrolWarnRadius) || (player.altitudeM >= World::kCeilingWarnAltitude);
    m_outsidePatrolArea = (lateralDist > World::kPatrolRadius) || (player.altitudeM > World::kCeilingAltitude);

    if (m_outsidePatrolArea) {
        m_boundaryCountdownSec -= dt;
        if (m_boundaryCountdownSec <= 0.0f) {
            m_boundaryCountdownSec = 0.0f;
            DeclareMissionFailure("PATROL BOUNDARY TIMEOUT");
            return;
        }
    } else {
        // Cancel countdown immediately on return!
        m_boundaryCountdownSec = 20.0f;
    }

    // 3. Check Out-of-Ammunition Failure Condition (allowing in-flight projectiles & ongoing fatal enemy damage to resolve!)
    if (m_enemiesDestroyed < 4 && (m_wave1Spawned || m_wave2Spawned) &&
        player.gunAmmoRemaining <= 0 && player.rocketsRemaining <= 0) {
        bool playerProjectilesInFlight = false;
        for (const auto& proj : m_combat.GetProjectiles()) {
            if (proj.active && proj.ownerIsPlayer) {
                playerProjectilesInFlight = true;
                break;
            }
        }

        bool enemyDyingOrAllSpawned = true;
        bool anyEnemyCapableOfSustainedFlight = false;
        for (size_t i = 1; i < m_aircraft.size(); ++i) {
            const AircraftState& e = m_aircraft[i];
            if (!e.active || e.countedAsDestroyed) continue;
            // Check if enemy has fatal ongoing damage (all engines failed or burning < 20% and losing altitude)
            bool allEnginesFailed = (e.type == AircraftType::MantaM2)
                ? (e.engines[0].failed && e.engines[1].failed)
                : e.engines[0].failed;
            bool fatallyBurning = (e.engines[0].IntegrityFraction() < 0.20f) &&
                                  (e.type != AircraftType::MantaM2 || e.engines[1].IntegrityFraction() < 0.20f);
            if (!allEnginesFailed && !fatallyBurning) {
                anyEnemyCapableOfSustainedFlight = true;
            }
        }
        // Also if Wave 2 hasn't even spawned yet and Wave 1 is dead, Wave 2 will have capable enemies
        if (!m_wave2Spawned && m_enemiesDestroyed == 2) {
            anyEnemyCapableOfSustainedFlight = true;
        }
        (void)enemyDyingOrAllSpawned;

        if (!playerProjectilesInFlight && anyEnemyCapableOfSustainedFlight) {
            m_ammoDepletedGraceSec += dt;
            if (m_ammoDepletedGraceSec >= 2.5f) {
                DeclareMissionFailure("OUT OF AMMUNITION");
                return;
            }
        } else {
            m_ammoDepletedGraceSec = 0.0f;
        }
    } else {
        m_ammoDepletedGraceSec = 0.0f;
    }

    // 4. Phase Progression & Contextual Prompts
    m_contextPromptText.clear();

    if (!player.weightOnWheels && player.heightAboveGroundM > 4.5f) {
        m_playerHasTakenOff = true;
    }

    switch (m_phase) {
        case MissionPhase::Takeoff: {
            m_objectiveText = m_playerHasTakenOff ? "PROCEED TO CHANNEL PATROL POINT" : "TAKE OFF FROM RUNWAY 36";

            if (!m_playerHasTakenOff) {
                m_hasWaypoint = false;
                if (player.controls.throttle < 0.65f) {
                    m_contextPromptText = "W - INCREASE THROTTLE";
                } else if (iasKmh >= 152.0f) {
                    m_contextPromptText = "DOWN - PULL UP";
                }
            } else {
                // Once airborne, show navigation marker over the channel at (0, 3200, 550)!
                m_hasWaypoint = true;
                m_waypointWorld = GeoToWorld(0.0f, 3200.0f, 550.0f);
                m_waypointLabel = "CHANNEL";

                if (player.gearTargetDown && player.heightAboveGroundM > 14.0f && player.verticalSpeedMps > 1.5f) {
                    m_contextPromptText = "G - RETRACT GEAR";
                } else if (player.flapTarget != FlapMode::Up && iasKmh > 190.0f) {
                    m_contextPromptText = "F - SET FLAPS UP";
                }

                // Phase 2 trigger: airborne and first crosses north 1,000 m!
                if (pGeo.north >= 1000.0f) {
                    m_phase = MissionPhase::ClearChannel;
                    SpawnWave1Vipers();
                }
            }
            break;
        }

        case MissionPhase::ClearChannel: {
            m_objectiveText = "DESTROY INBOUND FIGHTERS";
            // Keep channel marker & guidance if player strays away from channel
            float distChannel = (Vec2{pGeo.east, pGeo.north - 3200.0f}).Length();
            m_hasWaypoint = (distChannel > 2600.0f);
            m_waypointWorld = GeoToWorld(0.0f, 3200.0f, 550.0f);
            m_waypointLabel = "CHANNEL";

            if (m_hasWaypoint) {
                m_contextPromptText = "RETURN TOWARD CHANNEL PATROL ROUTE";
            } else if (player.gearTargetDown && player.heightAboveGroundM > 40.0f) {
                m_contextPromptText = "G - RETRACT GEAR";
            } else if (player.flapTarget != FlapMode::Up && iasKmh > 210.0f) {
                m_contextPromptText = "F - SET FLAPS UP";
            }

            if (m_enemiesDestroyed >= 2) {
                m_phase = MissionPhase::InterceptStrike;
                SpawnWave2StrikeFormation();
            }
            break;
        }

        case MissionPhase::InterceptStrike: {
            m_objectiveText = "INTERCEPT THE STRIKE AIRCRAFT";
            m_hasWaypoint = false;

            if (m_enemiesDestroyed >= 4) {
                m_phase = MissionPhase::ReturnToBase;
                TriggerBanner("AREA CLEAR - RETURN TO BASE", 5.0f);
            }
            break;
        }

        case MissionPhase::ReturnToBase: {
            m_objectiveText = "AREA CLEAR - LAND ON RUNWAY 36 OR 18";
            // Approach marker 2,500 m south of runway 36 threshold (-800 - 2500 = -3300 north) at 160 m above runway (178 m ASL)!
            Vec3 approachMarker = GeoToWorld(0.0f, -3300.0f, World::kRunwayAltitude + 160.0f);
            float distToRunwayCenter = (Vec2{pGeo.east, pGeo.north}).Length();

            if (pGeo.north < -1100.0f && distToRunwayCenter > 1300.0f) {
                m_hasWaypoint = true;
                m_waypointWorld = approachMarker;
                m_waypointLabel = "APPROACH 36";
            } else {
                m_hasWaypoint = true;
                m_waypointWorld = GeoToWorld(0.0f, 0.0f, World::kRunwayAltitude + 4.0f);
                m_waypointLabel = (pGeo.north >= 0.0f) ? "RUNWAY 18" : "RUNWAY 36";
            }

            // Runway heading, distance, gear and flap reminders
            if (!player.weightOnWheels) {
                const char* rwyHdg = (pGeo.north > 400.0f) ? "RWY 18 HDG 180" : "RWY 36 HDG 000";
                if (!player.gearTargetDown && distToRunwayCenter < 3800.0f) {
                    m_contextPromptText = std::string(rwyHdg) + " - PRESS G TO LOWER GEAR";
                } else if (player.flapTarget != FlapMode::Landing && distToRunwayCenter < 2800.0f && iasKmh < 260.0f) {
                    m_contextPromptText = std::string(rwyHdg) + " - PRESS F FOR LANDING FLAPS";
                } else {
                    int distM = static_cast<int>(std::round(distToRunwayCenter));
                    m_contextPromptText = std::string(rwyHdg) + " - DIST " + std::to_string(distM) + " M";
                }
            } else if (player.mainWheelsOnRunway) {
                m_contextPromptText = "HOLD B - BRAKE TO STOP ON RUNWAY";
            } else {
                m_contextPromptText = "TAXI ONTO ASPHALT RUNWAY TO COMPLETE";
            }

            // Victory Check: all 4 enemies destroyed, player alive, gear fully down, main wheels on runway,
            // and speed < 25 km/h (6.9444 m/s) for 3.0 continuous seconds!
            bool nearRunwaySurface = m_world.IsOnRunway(player.position.x, player.position.z, 0.5f) &&
                                     (player.heightAboveGroundM < 2.25f);
            bool validStop = (m_enemiesDestroyed >= 4) &&
                             !player.catastrophicallyDestroyed &&
                             !player.crashedOnSurface &&
                             (player.gearExtension >= 0.99f) &&
                             (player.mainWheelsOnRunway || (nearRunwaySurface && player.weightOnWheels)) &&
                             (player.groundSpeedMps < (25.0f / 3.6f));
            if (validStop) {
                m_runwayStopHoldSec += dt;
                if (m_runwayStopHoldSec >= 3.0f) {
                    // Award landing score + precision landing bonus strictly once!
                    m_landingScore = 1000;
                    if (player.recordedFirstRunwayTouchdown &&
                        player.firstTouchdownCenterlineOffsetM <= 5.0f &&
                        player.firstTouchdownSinkRateMps <= 2.0f &&
                        !player.bouncedAfterTouchdown) {
                        m_landingScore += 500;
                    }
                    m_score = std::min(6500, m_score + m_landingScore);
                    if (m_score > m_bestScore) {
                        m_bestScore = m_score;
                        SaveBestScore();
                    }
                    m_phase = MissionPhase::MissionComplete;
                    m_hasWaypoint = false;
                    m_contextPromptText = "PRESS ENTER TO FLY AGAIN";
                }
            } else {
                m_runwayStopHoldSec = 0.0f;
            }
            break;
        }

        case MissionPhase::Ready:
        case MissionPhase::MissionComplete:
        case MissionPhase::MissionFailed:
            break;
    }
}

} // namespace bw
