#pragma once

#include "Math.h"
#include "World.h"
#include "Aircraft.h"
#include <vector>
#include <cstdint>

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

inline const char* AIStateName(AIState s) noexcept {
    switch (s) {
        case AIState::Patrol:           return "PATROL";
        case AIState::Approach:         return "APPROACH";
        case AIState::Attack:           return "ATTACK";
        case AIState::Break:            return "BREAK";
        case AIState::Evade:            return "EVADE";
        case AIState::Extend:           return "EXTEND";
        case AIState::Regroup:          return "REGROUP";
        case AIState::TerrainAvoidance: return "TERRAIN AVOID";
        case AIState::Disabled:         return "DISABLED";
    }
    return "UNKNOWN";
}

enum class AIRole : uint8_t {
    ViperLead = 0,     // Phase 2 lead: crossing attack then climbs away
    ViperWingman,      // Phase 2 wingman: different altitude, ~5 s delayed pass, tries to get behind player
    MantaStrike,       // Phase 3 strike: flies to harbor, circles offshore at ~850 m, banks away under fire
    ViperEscort        // Phase 3 escort: stays near Manta until threatened, then draws player away
};

struct EnemyAIController {
    int aircraftId = -1;
    AIRole role = AIRole::ViperLead;
    AIState state = AIState::Patrol;
    float stateTimer = 0.0f;
    float decisionCooldown = 0.0f;
    float openingDelayTimer = 0.0f; // ~5 s staggered opening delay for wingman
    bool  openingPassDone = false;

    // Vision & cloud occlusion tracking
    bool  hasVisual = false;
    Vec3  lastKnownTargetPos{0.0f};
    Vec3  lastKnownTargetVel{0.0f};
    float timeSinceVisual = 99.0f;

    // Aiming & burst control (limited reaction speed & bounded aim error)
    Vec3  aimOffsetLocal{0.0f};
    float aimErrorTimer = 0.0f;
    float burstTimer = 0.0f;
    float burstCooldown = 0.0f;
    float orbitAngleRad = 0.0f;
    float breakSideSign = 1.0f;

    Rng64 rng{kDefaultSeed};

    void Init(int acId, AIRole role_, uint64_t seed);

    // Produces continuous FlightControls driving the exact same 6-DOF flight model as the player
    void Update(float dt, float simTimeSec, const World& world,
                Aircraft& self, const Aircraft& player,
                const std::vector<Aircraft>& allAircraft);

    // Compute lead aim point for 820 m/s rounds with gravity drop
    static Vec3 ComputeLeadPoint(const Vec3& shooterPos, const Vec3& shooterVel,
                                 const Vec3& targetPos, const Vec3& targetVel,
                                 float muzzleSpeed = 820.0f) noexcept;

private:
    bool CheckVisualContact(const World& world, float simTimeSec,
                            const Aircraft& self, const Aircraft& player) const noexcept;
    bool HasFriendlyInLineOfFire(const Aircraft& self, const std::vector<Aircraft>& allAircraft,
                                 float range) const noexcept;
    void SteerTowardPoint(const Aircraft& self, const Vec3& targetPt, float desiredSpeedMps,
                          float maxBankDeg, FlightControls& outCtl) const noexcept;
};

} // namespace bw
