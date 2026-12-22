#pragma once

#include <vector>
#include <cstdint>
#include "core/Math.h"
#include "core/Random.h"
#include "core/World.h"
#include "core/FlightModel.h"

namespace bw {

enum class AIState : uint8_t {
    Patrol = 0,
    Approach,
    Attack,
    Break,
    Evade,
    Extend,
    Regroup,
    TerrainAvoidance,
    Disabled
};

const char* AIStateToString(AIState s);

enum class AIRole : uint8_t {
    Wave1LeadViper = 0,
    Wave1WingmanViper = 1,
    Wave2MantaStrike = 2,
    Wave2EscortViper = 3
};

struct AIController {
    int aircraftId = -1;
    AIRole role = AIRole::Wave1LeadViper;
    AIState state = AIState::Patrol;
    AIState prevNonAvoidState = AIState::Patrol;

    float stateTimerSec = 0.0f;
    float decisionTimerSec = 0.0f;
    float decisionIntervalSec = 0.25f;

    // Visual contact & cloud/terrain occlusion memory
    bool hasVisualOnPlayer = false;
    Vec3 lastKnownPlayerPos{};
    Vec3 lastKnownPlayerVel{};
    Vec3 smoothedAimTargetPos{};
    Vec3 aimErrorOffset{};
    float timeSinceSeenSec = 99.0f;

    // Opening pass & tactical timers
    bool madeContact = false;
    bool completedOpeningPass = false;
    float wingmanDelayRemainingSec = 0.0f;
    float burstTimerSec = 0.0f;
    float burstCooldownSec = 0.0f;
    float breakTurnDir = 1.0f;       // +1 right, -1 left
    float orbitAngleRad = 0.0f;      // For Manta offshore channel orbit
    float lastRecordedHealth = 9999.0f;
};

class AISystem {
public:
    AISystem();
    void Reset();

    void RegisterController(int aircraftId, AIRole role, const AircraftState& initialAc);

    void Step(
        std::vector<AircraftState>& aircraft,
        const World& world,
        float simTimeSec,
        bool playerHasTakenOff,
        float dt);

    const AIController* FindController(int aircraftId) const;
    std::vector<AIController>& MutableControllers() { return m_controllers; }

private:
    void StepSingleAI(
        AIController& ctrl,
        AircraftState& me,
        const AircraftState& player,
        const std::vector<AircraftState>& allAircraft,
        const World& world,
        float simTimeSec,
        bool playerHasTakenOff,
        float dt);

    void SteerAircraftTowardPoint(
        AircraftState& me,
        const Vec3& targetPointWorld,
        float desiredThrottle,
        float maxBankDeg,
        float dt);

    Rng m_rng;
    std::vector<AIController> m_controllers;
};

} // namespace bw
