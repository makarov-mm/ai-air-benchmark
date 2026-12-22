#pragma once

#include "Math.h"
#include "World.h"
#include "Aircraft.h"
#include "Combat.h"
#include "EnemyAI.h"
#include "Camera.h"
#include <vector>
#include <string>
#include <cstdint>

namespace bw {

constexpr double kFixedPhysicsDt = 1.0 / 120.0;
constexpr double kMaxFrameAccumSec = 0.10; // Bound accumulator; report dropped steps if exceeded

enum class MissionPhase : uint8_t {
    Ready = 0,         // On runway, engine idling, READY overlay waiting for Enter
    Takeoff,           // Phase 1: Take off & climb toward channel waypoint
    ClearChannel,      // Phase 2: Two Vipers inbound over channel
    InterceptStrike,   // Phase 3: Manta M-2 + Escort Viper heading toward harbor
    ReturnToBase,      // Phase 4: All 4 destroyed -> approach & land on runway
    Complete,          // Mission Complete results screen
    Failed             // Mission Failed aftermath / results screen
};

enum class FailureReason : uint8_t {
    None = 0,
    PlayerDestroyed,
    UnrecoverableCrash,
    PatrolBoundaryTimeout,
    OutOfAmmunition
};

// Raw user input state fed into fixed simulation (also recorded/replayed by tick!)
struct PlayerInputState {
    bool throttleUp   = false; // W
    bool throttleDown = false; // S
    bool pitchDown    = false; // Up Arrow
    bool pitchUp      = false; // Down Arrow
    bool rollLeft     = false; // A
    bool rollRight    = false; // D
    bool yawLeft      = false; // Q
    bool yawRight     = false; // E
    bool brakes       = false; // B
    bool fireGuns     = false; // Space
    // Edge-triggered events (cleared after consumption in tick)
    bool pressEnter   = false;
    bool pressGear    = false; // G
    bool pressFlaps   = false; // F
    bool pressRocket  = false; // R
    bool pressTab     = false; // Tab

    uint32_t PackMask() const noexcept {
        uint32_t m = 0;
        if (throttleUp)   m |= (1u << 0);
        if (throttleDown) m |= (1u << 1);
        if (pitchDown)    m |= (1u << 2);
        if (pitchUp)      m |= (1u << 3);
        if (rollLeft)     m |= (1u << 4);
        if (rollRight)    m |= (1u << 5);
        if (yawLeft)      m |= (1u << 6);
        if (yawRight)     m |= (1u << 7);
        if (brakes)       m |= (1u << 8);
        if (fireGuns)     m |= (1u << 9);
        if (pressEnter)   m |= (1u << 10);
        if (pressGear)    m |= (1u << 11);
        if (pressFlaps)   m |= (1u << 12);
        if (pressRocket)  m |= (1u << 13);
        if (pressTab)     m |= (1u << 14);
        return m;
    }

    static PlayerInputState UnpackMask(uint32_t m) noexcept {
        PlayerInputState s;
        s.throttleUp   = (m & (1u << 0)) != 0;
        s.throttleDown = (m & (1u << 1)) != 0;
        s.pitchDown    = (m & (1u << 2)) != 0;
        s.pitchUp      = (m & (1u << 3)) != 0;
        s.rollLeft     = (m & (1u << 4)) != 0;
        s.rollRight    = (m & (1u << 5)) != 0;
        s.yawLeft      = (m & (1u << 6)) != 0;
        s.yawRight     = (m & (1u << 7)) != 0;
        s.brakes       = (m & (1u << 8)) != 0;
        s.fireGuns     = (m & (1u << 9)) != 0;
        s.pressEnter   = (m & (1u << 10)) != 0;
        s.pressGear    = (m & (1u << 11)) != 0;
        s.pressFlaps   = (m & (1u << 12)) != 0;
        s.pressRocket  = (m & (1u << 13)) != 0;
        s.pressTab     = (m & (1u << 14)) != 0;
        return s;
    }
};

struct RecordedInputEvent {
    uint64_t tick = 0;
    uint32_t mask = 0;
};

struct RadarContact {
    int aircraftId = -1;
    AircraftType type = AircraftType::Viper;
    Vec3 pos{0.0f};
    Vec3 vel{0.0f};
    bool visibleNow = false;
    bool selected = false;
    float uncertainFade = 1.0f; // 1 = live visual, fades toward 0 when lost in cloud/behind hill
};

struct MissionScoreBreakdown {
    int viperKillPoints = 0;      // 1,000 each (max 3,000)
    int mantaKillPoints = 0;      // 2,000 (max 2,000)
    int landingPoints = 0;        // 1,000
    int precisionBonusPoints = 0; // 500
    int totalScore = 0;           // max 6,500
    int bestLocalScore = 0;
    int enemiesDestroyed = 0;
    float elapsedTimeSec = 0.0f;
    float gunAccuracyPct = 0.0f;
    uint32_t rocketsFired = 0;
    uint32_t rocketHits = 0;
    float damageTaken = 0.0f;
};

class GameSimulation {
public:
    GameSimulation();

    void SetRecordPath(const std::string& bestScoreFilePath) { m_bestScorePath = bestScoreFilePath; LoadBestScore(); }

    // Reset entire mission to initial identical seed (19440817)
    void ResetMission(uint64_t seed = kDefaultSeed);

    // Pause / resume (freezes physics, AI, weapons, effects and mission clock)
    void SetPaused(bool paused) noexcept { m_paused = paused; }
    bool IsPaused() const noexcept { return m_paused; }

    // Advance simulation by real frame delta seconds using fixed 1/120 s steps & bounded accumulator
    void UpdateFrame(double frameDtSec, PlayerInputState& input, float cameraAspect);

    // Direct fixed-step entry point (used by deterministic headless tests)
    void StepFixedTick(const PlayerInputState& input);

    // Input recording & replay (stores inputs only by physics tick, never poses!)
    void StartInputRecording(const std::string& path);
    bool LoadInputReplay(const std::string& path);
    void StopInputRecording();
    bool IsReplayingInput() const noexcept { return m_replayingInput; }

    // Standardized 60-second graphics benchmark / capture mode (strictly separate from playable mission!)
    void StartBenchmarkScene(bool captureMode);
    void UpdateBenchmarkFrame(double elapsedMeasuredSec, double frameDtSec, float cameraAspect);
    bool IsBenchmarkMode() const noexcept { return m_benchmarkMode; }

    // Read-only state accessors for renderer & HUD
    const World& GetWorld() const noexcept { return m_world; }
    const CombatSystem& GetCombat() const noexcept { return m_combat; }
    const CameraController& GetCamera() const noexcept { return m_camera; }
    CameraController& GetCameraMut() noexcept { return m_camera; }
    const std::vector<Aircraft>& GetAircraft() const noexcept { return m_aircraft; }
    const Aircraft& Player() const noexcept { return m_aircraft[0]; }
    Aircraft& PlayerMut() noexcept { return m_aircraft[0]; }
    const std::vector<EnemyAIController>& GetEnemyAI() const noexcept { return m_ai; }
    const std::vector<RadarContact>& GetRadarContacts() const noexcept { return m_radarContacts; }

    MissionPhase Phase() const noexcept { return m_phase; }
    FailureReason GetFailureReason() const noexcept { return m_failureReason; }
    const char* FailureReasonText() const noexcept;
    const char* CurrentObjectiveText() const noexcept;
    const std::string& EventBannerText() const noexcept { return m_eventBanner; }
    float EventBannerTimer() const noexcept { return m_eventBannerTimer; }
    const std::string& ContextPromptText() const noexcept { return m_contextPrompt; }

    int SelectedTargetId() const noexcept { return m_selectedTargetId; }
    const Aircraft* SelectedTarget() const noexcept;
    bool IsTargetVisibleToPlayer(int targetId) const noexcept;
    AIState SelectedTargetAIState() const noexcept;

    bool HasActiveWaypoint() const noexcept;
    Vec3 ActiveWaypointPos() const noexcept;
    const char* ActiveWaypointLabel() const noexcept;

    bool IsPatrolWarning() const noexcept { return m_patrolWarning; }
    bool IsOutOfPatrolArea() const noexcept { return m_outOfPatrolArea; }
    float PatrolCountdownSec() const noexcept { return m_patrolCountdown; }
    bool IsAftermathActive() const noexcept { return m_phase == MissionPhase::Failed && m_aftermathTimer < 4.0f; }

    const MissionScoreBreakdown& Score() const noexcept { return m_score; }
    float MissionClockSec() const noexcept { return m_missionClockSec; }
    float SimTimeSec() const noexcept { return static_cast<float>(m_tickCount * kFixedPhysicsDt); }
    uint64_t TickCount() const noexcept { return m_tickCount; }
    float RenderAlpha() const noexcept { return m_renderAlpha; }
    uint32_t LastFramePhysicsSteps() const noexcept { return m_lastFrameSteps; }
    uint32_t TotalDroppedSteps() const noexcept { return m_droppedSteps; }
    uint64_t Seed() const noexcept { return m_seed; }

    // Test helpers (explicitly for automated verification fixtures)
    void ForcePhaseForTest(MissionPhase phase);
    void SpawnPhase2Wave();
    void SpawnPhase3Wave();
    void CycleSelectedTarget();
    void LoadBestScore();
    void SaveBestScore() const;

private:
    void ApplyPlayerInputToControls(const PlayerInputState& in, float dt);
    void UpdateMissionLogic(float dt);
    void UpdateRadarAndVisibility(float dt);
    void HandleHitCallbacks(const std::vector<HitCallbackInfo>& hits);
    void RegisterEnemyKill(Aircraft& enemy);
    void TriggerFailure(FailureReason reason);
    void TriggerVictory();
    void SetBanner(const std::string& text, float durationSec = 4.5f);

    World m_world;
    CombatSystem m_combat;
    CameraController m_camera;

    std::vector<Aircraft> m_aircraft;
    std::vector<EnemyAIController> m_ai;
    std::vector<RadarContact> m_radarContacts;
    std::vector<HitCallbackInfo> m_stepHits;

    uint64_t m_seed = kDefaultSeed;
    uint64_t m_tickCount = 0;
    double m_accumulator = 0.0;
    float m_renderAlpha = 1.0f;
    uint32_t m_lastFrameSteps = 0;
    uint32_t m_droppedSteps = 0;
    bool m_paused = false;

    MissionPhase m_phase = MissionPhase::Ready;
    FailureReason m_failureReason = FailureReason::None;
    float m_missionClockSec = 0.0f;
    float m_aftermathTimer = 0.0f;
    Vec3  m_aftermathFocus{0.0f};
    float m_outOfAmmoGraceTimer = 0.0f;

    bool m_phase2Spawned = false;
    bool m_phase3Spawned = false;
    int  m_selectedTargetId = -1;

    bool  m_patrolWarning = false;
    bool  m_outOfPatrolArea = false;
    float m_patrolCountdown = kPatrolTimeoutSec;

    std::string m_eventBanner;
    float m_eventBannerTimer = 0.0f;
    std::string m_contextPrompt;
    MissionScoreBreakdown m_score{};
    std::string m_bestScorePath = "breakwater_records.txt";

    // Input recording / deterministic tick replay
    bool m_recordingInput = false;
    std::string m_recordFilePath;
    uint32_t m_lastRecordedMask = 0xFFFFFFFFu;
    std::vector<RecordedInputEvent> m_recordedEvents;

    bool m_replayingInput = false;
    size_t m_replayCursor = 0;
    uint32_t m_currentReplayMask = 0;
    std::vector<RecordedInputEvent> m_replayEvents;

    // Standardized 60-second benchmark state (never used in playable mission!)
    bool m_benchmarkMode = false;
    bool m_benchFiredGuns = false;
    bool m_benchFiredRocket1 = false;
    bool m_benchFiredRocket2 = false;
    bool m_benchMantaBreakup = false;
    bool m_benchWaterImpact = false;
    double m_benchPrevTime = 0.0;
};

} // namespace bw
