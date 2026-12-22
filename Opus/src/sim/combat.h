// Projectiles, rockets, explosions, component damage, structural failure and debris.
#pragma once

#include <array>
#include <span>
#include <vector>

#include "core/random.h"
#include "sim/entities.h"

namespace bw {

struct World;

// Weapon parameters shared by every aircraft
inline constexpr double kMuzzleSpeed = 820.0;
inline constexpr int kGunIntervalTicks = kTicksPerSecond / 12;
inline constexpr int kTracerInterval = 5;
inline constexpr double kRoundLifetime = 2.6;
inline constexpr double kRoundDamage = 8.0;
inline constexpr double kRoundDispersion = 0.0016;
inline constexpr double kRoundDrag = 0.00032;
inline constexpr double kRocketBoostTime = 1.2;
inline constexpr double kRocketBoostSpeed = 420.0;
inline constexpr double kRocketLifetime = 8.0;
inline constexpr int kRocketIntervalTicks = static_cast<int>(0.35 * kTicksPerSecond);
inline constexpr double kRocketSafeTime = 0.18;
inline constexpr double kRocketDirectDamage = 110.0;
inline constexpr double kBlastDamage = 45.0;
inline constexpr double kBlastRadius = 14.0;

struct CombatStats {
    int roundsFired{}, roundsHit{};
    int rocketsFired{}, rocketsHit{};
    double damageTaken{};
};

/// Point in body space where the gun lines meet.
Vec3d ConvergencePoint(const AircraftSpec& spec);
/// Initial direction of a round in body space, raised slightly to compensate the drop at the convergence range.
Vec3d MuzzleDirection(const AircraftSpec& spec, const Vec3d& muzzle);

/// Thrust direction of a rocket in body space. The rails are inclined just enough to carry the weight of the rocket, so
/// under power it flies straight along the line of the gunsight.
Vec3d RocketDirection(const AircraftSpec& spec, const Vec3d& rail);

/// Direction in which the guns must point so that a round meets a moving target. Returns false when out of reach.
bool SolveLead(const Vec3d& shooter, const Vec3d& shooterVelocity, const Vec3d& target, const Vec3d& targetVelocity, Vec3d& direction,
               double& flightTime);

/// Earliest intersection of a body-space segment with the hit volumes that are still attached.
struct VolumeHit {
    double t{1.0};
    const HitVolume* volume{};
    Vec3d normal;
};
bool IntersectVolumes(const Aircraft& aircraft, const Vec3d& a, const Vec3d& b, VolumeHit& hit, double inflate = 0.0);

class Combat {
public:
    static constexpr int kMaxRounds = 1024;
    static constexpr int kMaxRockets = 16;
    static constexpr int kMaxDebris = 448;

    void Reset(uint32_t seed);

    /// Fires the guns of an aircraft while its trigger is held.
    void StepGuns(Aircraft& aircraft);
    /// Launches the next rocket. Returns false when none is available or the interval has not elapsed.
    bool LaunchRocket(Aircraft& aircraft);
    void StepProjectiles(const World& world, std::span<Aircraft> aircraft);
    void StepDebris(const World& world);

    void DamagePart(Aircraft& aircraft, Part part, double points, const Vec3d& at, int attacker);
    void Explode(const World& world, std::span<Aircraft> aircraft, const Vec3d& center, int owner, int directTarget, EventType type);
    /// Splits the remaining airframe into recognizable sections and fragments.
    void BreakUp(Aircraft& aircraft, double violence);
    void DetachSection(Aircraft& aircraft, Part part);
    void SpawnShards(const Aircraft& aircraft, const Vec3d& local, int count, double speed, float size);
    void MarkDestroyed(Aircraft& aircraft, int attacker);

    const std::array<Round, kMaxRounds>& Rounds() const { return rounds_; }
    const std::array<Rocket, kMaxRockets>& Rockets() const { return rockets_; }
    const std::array<Debris, kMaxDebris>& DebrisPieces() const { return debris_; }
    int LiveRounds() const;
    int LiveRounds(int owner) const;
    int LiveRockets() const;
    int LiveDebris() const;

    CombatStats& Stats(int id) { return stats_[static_cast<size_t>(id)]; }
    const CombatStats& Stats(int id) const { return stats_[static_cast<size_t>(id)]; }

    std::vector<SimEvent> events;
    Random random;

private:
    Debris& AllocateDebris(bool major);
    void SpawnSection(const Aircraft& aircraft, Section section, double impulse);
    void AddMark(Aircraft& aircraft, const Vec3d& local, const Vec3d& normal, float radius, MarkKind kind, Part part);
    void StepRound(const World& world, std::span<Aircraft> aircraft, Round& round);
    void StepRocket(const World& world, std::span<Aircraft> aircraft, Rocket& rocket);

    std::array<Round, kMaxRounds> rounds_{};
    std::array<Rocket, kMaxRockets> rockets_{};
    std::array<Debris, kMaxDebris> debris_{};
    std::array<CombatStats, kAircraftCount> stats_{};
    std::array<int, kAircraftCount> shotCounter_{};
    int nextRound_{};
};

}  // namespace bw
