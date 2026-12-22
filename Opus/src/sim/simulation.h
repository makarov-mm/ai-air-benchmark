// Complete deterministic game state. One call to Step advances everything by 1/120 s.
#pragma once

#include <array>
#include <cstdint>
#include <functional>

#include "sim/ai.h"
#include "sim/combat.h"
#include "sim/mission.h"
#include "sim/pilot_input.h"

namespace bw {

struct World;

class Simulation {
public:
    explicit Simulation(const World& world);

    /// Restores the initial state. Every restart begins with identical aircraft, seeds and mission data.
    void Reset();
    void Step(const PilotKeys& keys);

    const World& Environment() const { return world_; }
    uint32_t Tick() const { return tick_; }
    double Time() const { return tick_ * kTick; }

    std::array<Aircraft, kAircraftCount>& AllAircraft() { return aircraft_; }
    const std::array<Aircraft, kAircraftCount>& AllAircraft() const { return aircraft_; }
    Aircraft& Player() { return aircraft_[kPlayer]; }
    const Aircraft& Player() const { return aircraft_[kPlayer]; }
    Combat& Weapons() { return combat_; }
    const Combat& Weapons() const { return combat_; }
    Mission& MissionState() { return mission_; }
    const Mission& MissionState() const { return mission_; }
    const AiPilot& Pilot(int id) const { return pilots_[static_cast<size_t>(id)]; }
    const PlayerControls& Controls() const { return controls_; }
    PlayerControls& Controls() { return controls_; }

    int SelectedTarget() const { return selected_; }
    void SelectNextTarget();

    /// Places an aircraft into the mission. Used by the mission script and by test fixtures.
    void Spawn(int id, AircraftType type, const FlightState& state);
    void SpawnChannelFlight();
    void SpawnStrikeFlight();
    /// Direction and separation used when the strike formation had to be shifted.
    static std::array<Vec3d, 2> StrikeSpawnPositions(const Vec3d& player);

    /// Advances a staged scene of the graphics benchmark. Living aircraft are placed by the callback, while rounds, rockets,
    /// damage, wrecks and debris follow the normal rules. Never used in the mission or in tests of flying.
    void StepStaged(const std::function<void(Aircraft&)>& place);
    void SelectTarget(int id) { selected_ = id; }

    /// 64-bit digest of the physical state for replay comparisons.
    uint64_t Digest() const;

private:
    void Move(Aircraft& aircraft);
    void StepWeapons();
    void ResolveContacts(Aircraft& aircraft);
    void ResolveScenery(Aircraft& aircraft);
    void ResolveAirCollisions();
    void StepFires(Aircraft& aircraft);
    void CrashInto(Aircraft& aircraft, bool water, const Vec3d& at, const Vec3d& normal);
    void UpdateSelection();

    const World& world_;
    std::array<Aircraft, kAircraftCount> aircraft_;
    std::array<AiPilot, kAircraftCount> pilots_;
    std::array<FlightCoordination, 2> coordination_{};
    std::array<double, kAircraftCount> impactCooldown_{};
    Combat combat_;
    Mission mission_;
    PlayerControls controls_;
    uint32_t tick_{};
    int selected_{-1};
    double smokeTimer_{};
};

}  // namespace bw
