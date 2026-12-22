#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include "core/Math.h"
#include "core/World.h"
#include "core/FlightModel.h"
#include "core/Combat.h"
#include "core/AI.h"
#include "core/Camera.h"

namespace bw {

enum class MissionPhase : uint8_t {
    Ready = 0,          // Live runway view with READY panel before Enter
    Takeoff,            // Phase 1: Takeoff & climb to channel
    ClearChannel,       // Phase 2: Two Vipers inbound
    InterceptStrike,    // Phase 3: Manta + Escort Viper inbound
    ReturnToBase,       // Phase 4: Area clear, approach & runway stop
    MissionComplete,    // Results screen (victory)
    MissionFailed       // Results screen (aftermath & retry)
};

// Raw digital keyboard state (scan-code independent physical keys)
struct PlayerInputState {
    bool throttleUp = false;     // W
    bool throttleDown = false;   // S
    bool pitchDown = false;      // Up arrow
    bool pitchUp = false;        // Down arrow
    bool rollLeft = false;       // A
    bool rollRight = false;      // D
    bool yawLeft = false;        // Q
    bool yawRight = false;       // E
    bool wheelBrakes = false;    // B
    bool fireGuns = false;       // Space

    // Edge-triggered one-shot actions per tick
    bool pressEnter = false;
    bool pressGear = false;      // G
    bool pressFlaps = false;     // F
    bool pressRocket = false;    // R
    bool pressCycleTarget = false; // Tab
    bool pressToggleCamera = false; // C
    bool holdLookBack = false;   // V

    bool EqualsButtons(const PlayerInputState& o) const {
        return throttleUp == o.throttleUp &&
               throttleDown == o.throttleDown &&
               pitchDown == o.pitchDown &&
               pitchUp == o.pitchUp &&
               rollLeft == o.rollLeft &&
               rollRight == o.rollRight &&
               yawLeft == o.yawLeft &&
               yawRight == o.yawRight &&
               wheelBrakes == o.wheelBrakes &&
               fireGuns == o.fireGuns &&
               pressEnter == o.pressEnter &&
               pressGear == o.pressGear &&
               pressFlaps == o.pressFlaps &&
               pressRocket == o.pressRocket &&
               pressCycleTarget == o.pressCycleTarget &&
               pressToggleCamera == o.pressToggleCamera &&
               holdLookBack == o.holdLookBack;
    }
};

struct RecordedInputEvent {
    uint64_t tick = 0;
    PlayerInputState input{};
};

struct RadarContact {
    int aircraftId = -1;
    AircraftType type = AircraftType::ViperV3;
    Vec3 displayWorldPos{};
    bool isSelected = false;
    bool currentlyVisible = false;
    float uncertaintyFade = 1.0f; // 1.0 when visible, fades to 0 over 12 s when occluded by cloud/mountain
};

class GameSim {
public:
    static constexpr float kFixedDt = 1.0f / 120.0f;
    static constexpr int kMaxSubstepsPerFrame = 12;

    GameSim();

    void SetBestScoreFilePath(const std::string& path);
    void RestartMission();

    // Advance frame by real elapsed wall time (accumulates fixed 1/120 s steps)
    void UpdateFrame(float frameDt, const PlayerInputState& liveInput, float viewportAspect);

    // Advance one exact 1/120 s physics tick directly (used by UpdateFrame, replay, and headless automated tests!)
    void StepFixedTick(const PlayerInputState& tickInput);

    // Pause / Menu controls
    void SetPaused(bool paused);
    bool IsPaused() const { return m_paused; }
    int GetPauseMenuIndex() const { return m_pauseMenuIndex; }
    void SetPauseMenuIndex(int idx) { m_pauseMenuIndex = std::clamp(idx, 0, 2); }

    // Input recording & replay
    void StartRecordingInputs();
    bool SaveRecordedInputs(const std::string& filePath) const;
    bool LoadReplayInputs(const std::string& filePath);
    bool IsReplayingInputs() const { return m_replayingInputs; }

    // Accessors
    const World& GetWorld() const { return m_world; }
    const std::vector<AircraftState>& GetAircraft() const { return m_aircraft; }
    std::vector<AircraftState>& MutableAircraft() { return m_aircraft; }
    const AircraftState& GetPlayer() const { return m_aircraft[0]; }
    AircraftState& MutablePlayer() { return m_aircraft[0]; }
    const CombatSystem& GetCombat() const { return m_combat; }
    CombatSystem& MutableCombat() { return m_combat; }
    const AISystem& GetAI() const { return m_ai; }
    const CameraSystem& GetCamera() const { return m_camera; }
    CameraSystem& MutableCamera() { return m_camera; }

    MissionPhase GetPhase() const { return m_phase; }
    float GetMissionTimeSec() const { return m_missionTimeSec; }
    float GetSimTimeSec() const { return m_simTimeSec; }
    float GetInterpAlpha() const { return m_interpAlpha; }
    uint64_t GetPhysicsTickCount() const { return m_physicsTick; }
    uint64_t GetDroppedStepsCount() const { return m_droppedSteps; }

    int GetEnemiesDestroyed() const { return m_enemiesDestroyed; }
    int GetSelectedTargetId() const { return m_selectedTargetId; }
    const AircraftState* GetSelectedTarget() const;
    bool IsTargetCurrentlyVisibleToPlayer(const AircraftState& target) const;
    const std::vector<RadarContact>& GetRadarContacts() const { return m_radarContacts; }

    bool HasActiveWaypoint() const { return m_hasWaypoint; }
    const Vec3& GetWaypointWorld() const { return m_waypointWorld; }
    const char* GetWaypointLabel() const { return m_waypointLabel.c_str(); }

    const std::string& GetObjectiveText() const { return m_objectiveText; }
    const std::string& GetContextPromptText() const { return m_contextPromptText; }
    const std::string& GetBannerMessage() const { return m_bannerMessage; }
    float GetBannerTimerSec() const { return m_bannerTimerSec; }
    const std::string& GetFailureReason() const { return m_failureReason; }
    float GetAftermathTimerSec() const { return m_aftermathTimerSec; }

    bool IsNearBoundaryWarning() const { return m_nearBoundaryWarning; }
    bool IsOutsidePatrolArea() const { return m_outsidePatrolArea; }
    float GetBoundaryCountdownSec() const { return m_boundaryCountdownSec; }
    Vec3 GetReturnToPatrolDirectionWorld() const;

    int GetScore() const { return m_score; }
    int GetLandingScore() const { return m_landingScore; }
    int GetBestScore() const { return m_bestScore; }

    void LoadBestScore();
    void SaveBestScore() const;

private:
    void ApplyPlayerInputToControls(const PlayerInputState& in, float dt);
    void UpdateMissionLogic(float dt);
    void UpdateTargetSelectionAndRadar(float dt);
    void SpawnWave1Vipers();
    void SpawnWave2StrikeFormation();
    void CycleSelectedTarget();
    void TriggerBanner(const std::string& msg, float durationSec = 4.2f);
    void DeclareMissionFailure(const std::string& reason);

    World m_world;
    std::vector<AircraftState> m_aircraft;
    CombatSystem m_combat;
    AISystem m_ai;
    CameraSystem m_camera;

    MissionPhase m_phase = MissionPhase::Ready;
    bool m_paused = false;
    int m_pauseMenuIndex = 0; // 0: Resume, 1: Restart Mission, 2: Exit

    float m_accumulatorSec = 0.0f;
    float m_interpAlpha = 0.0f;
    uint64_t m_physicsTick = 0;
    uint64_t m_droppedSteps = 0;
    float m_simTimeSec = 0.0f;
    float m_missionTimeSec = 0.0f;

    bool m_playerHasTakenOff = false;
    bool m_wave1Spawned = false;
    bool m_wave2Spawned = false;
    int m_enemiesDestroyed = 0;
    int m_selectedTargetId = -1;
    std::vector<RadarContact> m_radarContacts;

    bool m_hasWaypoint = false;
    Vec3 m_waypointWorld{};
    std::string m_waypointLabel;

    std::string m_objectiveText;
    std::string m_contextPromptText;
    std::string m_bannerMessage;
    float m_bannerTimerSec = 0.0f;
    std::string m_failureReason;
    float m_aftermathTimerSec = 0.0f;
    float m_runwayStopHoldSec = 0.0f;
    float m_ammoDepletedGraceSec = 0.0f;

    bool m_nearBoundaryWarning = false;
    bool m_outsidePatrolArea = false;
    float m_boundaryCountdownSec = 20.0f;

    int m_score = 0;
    int m_landingScore = 0;
    int m_bestScore = 0;
    std::string m_bestScorePath = "best_score.txt";

    // Smoothed digital stick inputs
    float m_smoothedPitchKey = 0.0f;
    float m_smoothedRollKey = 0.0f;
    float m_smoothedYawKey = 0.0f;

    // Input recording & replay
    bool m_recordingInputs = false;
    bool m_replayingInputs = false;
    PlayerInputState m_lastRecordedInput{};
    PlayerInputState m_currentReplayState{};
    size_t m_replayCursor = 0;
    std::vector<RecordedInputEvent> m_recordedEvents;
};

} // namespace bw
