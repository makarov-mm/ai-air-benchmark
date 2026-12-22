// Opponent pilots. They see the world with limited range, delay and accuracy, and they fly through
// the same controls, aerodynamics and weapons as the player.
#pragma once

#include <array>
#include <span>

#include "core/random.h"
#include "sim/autopilot.h"
#include "sim/entities.h"

namespace bw {

struct World;

enum class AiState : uint8_t { Patrol, Approach, Attack, Break, Evade, Extend, Regroup, TerrainAvoidance, Disabled };
const char* AiStateName(AiState state);

enum class AiRole : uint8_t { Leader, Wingman, Escort, Strike };

/// Coordination between the pilots of one flight.
struct FlightCoordination {
    int attacker{-1};            ///< Aircraft currently allowed to press an attack
    double attackerSince{};
    double contactTime{-1.0};    ///< Moment the formation first engaged
};

struct AiContext {
    const World& world;
    std::span<const Aircraft> aircraft;
    FlightCoordination& coordination;
    double time{};
    uint32_t tick{};
    int leader{-1};              ///< Formation leader, or -1
    bool playerAirborne{};
};

class AiPilot {
public:
    // Behavior limits, identical for every opponent fighter
    static constexpr double kReactionDelay = 0.30;
    static constexpr double kSightRange = 6500.0;
    static constexpr double kFireRange = 470.0;
    static constexpr double kMinimumFireRange = 95.0;
    static constexpr double kAimError = 0.017;           ///< Radians at the start of an attack
    static constexpr double kAttackLoad = 3.9;
    static constexpr double kEvadeLoad = 3.8;
    static constexpr double kNoticeTime = 1.8;           ///< Seconds before a pilot reacts to an aircraft on its tail
    static constexpr double kEvadeRest = 8.0;            ///< Pause between two evasive maneuvers
    static constexpr double kMaximumAttackTime = 7.0;    ///< Seconds inside the firing range before the pilot leaves for another pass
    static constexpr double kMaximumChaseTime = 24.0;
    static constexpr double kCombatSpeed = 400.0 / 3.6;  ///< Usual speed in a turning fight
    static constexpr double kWingmanDelay = 5.0;
    static constexpr double kPatrolLimit = 8600.0;       ///< Distance from the patrol center

    void Reset(AiRole role, int id, uint32_t seed);
    /// Produces the controls for one tick and sets the trigger of the aircraft.
    FlightControls Update(const AiContext& context, Aircraft& self);

    AiState State() const { return state_; }
    AiRole Role() const { return role_; }
    bool SeesTarget() const { return visible_; }
    double TimeInState() const { return stateTime_; }

private:
    struct Sighting {
        Vec3d position, velocity, acceleration;
        double time{-1.0};
    };

    void Enter(AiState state);
    void Observe(const AiContext& context, const Aircraft& self);
    void Decide(const AiContext& context, const Aircraft& self);
    bool TerrainConflict(const AiContext& context, const Aircraft& self) const;
    /// Steers out of a predicted midair collision. Returns false when every path is clear.
    bool AvoidCollision(const AiContext& context, const Aircraft& self, SteeringGoal& goal) const;
    SteeringGoal FighterGoal(const AiContext& context, Aircraft& self);
    SteeringGoal StrikeGoal(const AiContext& context, const Aircraft& self);
    SteeringGoal FormationGoal(const AiContext& context, const Aircraft& self, const Aircraft& leader, Vec3d offset) const;
    void AimAndFire(const AiContext& context, Aircraft& self, SteeringGoal& goal);
    void KeepInsideArea(const Aircraft& self, SteeringGoal& goal) const;
    bool Threatened(const Aircraft& self, const Aircraft& player) const;

    AiRole role_{};
    int id_{};
    AiState state_{AiState::Patrol};
    AiState resume_{AiState::Patrol};
    double stateTime_{};
    double stateLimit_{};
    Random random_;
    Autopilot autopilot_;

    std::array<Sighting, 8> history_{};
    int historyHead_{};
    Sighting known_;             ///< Delayed and extrapolated knowledge about the player
    bool visible_{};
    double lastSeen_{-1000.0};
    double visibleTime_{};

    double inRange_{};           ///< Time spent inside the firing range during the current attack
    Vec2d aimError_, aimErrorTarget_;
    Vec3d lastLead_, leadRate_;  ///< Motion of the aim point, the pilot follows it instead of trailing behind
    double burst_{}, burstPause_{};
    int maneuver_{};
    double side_{1.0};
    int passes_{};
    double sinceHit_{100.0};
    double threatTime_{};
    double sinceEvade_{100.0};
    double orbitAngle_{};
};

}  // namespace bw
