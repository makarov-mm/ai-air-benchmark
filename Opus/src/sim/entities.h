// Dynamic objects of the simulation and the events they emit for effects and the HUD.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "sim/aircraft_spec.h"
#include "sim/flight.h"

namespace bw {

inline constexpr int kPlayer = 0;
inline constexpr int kAircraftCount = 5;   ///< Player, two channel Vipers, the Manta and its escort.
inline constexpr int kMaxMarks = 72;

enum class LifeState : uint8_t {
    Inactive,   ///< Not part of the mission yet
    Flying,     ///< Structurally intact, counts as a live target
    Falling,    ///< Irreversible structural failure, the wreck follows its physical trajectory
    Down,       ///< Broken up, sunk or at rest
};

enum class MarkKind : uint8_t { BulletHole, Chip, Scorch };

/// Persistent damage decal in aircraft-local coordinates.
struct DamageMark {
    Vec3 position;
    Vec3 normal;
    float radius{};
    MarkKind kind{};
    Part part{};
};

struct GunState {
    int rounds{};
    int cooldown{};
};

struct Aircraft {
    const AircraftSpec* spec{};
    int id{};
    LifeState life{LifeState::Inactive};
    FlightState flight;
    Pose previousPose;
    FlightControls controls;
    std::array<double, kPartCount> integrity{};
    std::array<double, 7> surfaceDamage{};   ///< Hits per control surface, indexed by Surface
    std::array<DamageMark, kMaxMarks> marks{};
    int markCount{};                         ///< Total marks ever added, the storage wraps around
    std::vector<GunState> guns;
    std::array<bool, 8> rocketOnRail{};
    int rocketCooldown{};
    bool trigger{};
    bool bodyIntact{};                       ///< False once the airframe has turned into debris
    bool counted{};                          ///< Destruction already credited
    double fallTime{};
    double hitFlash{};                       ///< Seconds since the last hit, used for effects and AI reactions
    int lastHitBy{-1};

    bool Alive() const { return life == LifeState::Flying; }
    bool Present() const { return life != LifeState::Inactive && bodyIntact; }
    double Fraction(Part p) const {
        const double full = spec->integrity[Index(p)];
        return full > 0.0 ? integrity[Index(p)] / full : 0.0;
    }
    int RoundsLeft() const {
        int sum = 0;
        for (const GunState& gun : guns) sum += gun.rounds;
        return sum;
    }
    int RocketsLeft() const {
        int sum = 0;
        for (const bool on : rocketOnRail) sum += on ? 1 : 0;
        return sum;
    }
    Vec3d Position() const { return flight.pose.position; }
    Vec3d Velocity() const { return flight.velocity; }
    /// World velocity of a point fixed to the airframe.
    Vec3d PointVelocity(const Vec3d& local) const {
        return flight.velocity + flight.pose.orientation.Rotate(Cross(flight.omega, local));
    }
};

struct Round {
    Vec3d position, previous, velocity;
    float age{};
    int8_t owner{-1};
    bool tracer{};
    bool alive{};
};

struct Rocket {
    Vec3d position, previous, velocity;
    Quatd orientation;
    Vec3d thrustDirection;
    float age{};
    int8_t owner{-1};
    bool alive{};
};

/// Recognizable sections produced by structural failure. The renderer maps them to mesh nodes.
enum class Section : uint8_t { WingLeft, WingRight, Tail, Nose, Center, Propeller, PropellerRight, Canopy, CowlPanel, EngineLeft, EngineRight, Shard, Count };

struct Debris {
    bool alive{};
    Section section{};
    int source{-1};                 ///< Aircraft that shed the piece
    Pose pose, previousPose;
    Vec3d velocity;
    Vec3d omega;                    ///< Body rates
    Vec3d pivot;                    ///< Center of mass in the coordinates of the source aircraft
    Vec3 half;                      ///< Half extents used for drag, contact and shard rendering
    double mass{};
    double flatness{};              ///< 0 compact block, 1 thin plate that flutters
    double age{}, life{};
    double heat{};                  ///< Burning intensity, 0..1
    bool settled{}, inWater{};
    uint32_t seed{};
};

enum class EventType : uint8_t {
    Muzzle, Casing, RoundHit, RoundGround, RoundWater, RoundStructure, RocketLaunch, Explosion, GroundExplosion, WaterExplosion,
    SectionLost, Breakup, WreckGround, WreckWater, DebrisGround, DebrisWater, TireSmoke, Scrape, EngineOut, Destroyed, TreeStrike
};

struct SimEvent {
    EventType type{};
    Vec3d position;
    Vec3d velocity;
    Vec3 normal{0, 1, 0};
    float magnitude{1.0f};
    int aircraft{-1};               ///< Aircraft affected or emitting
    int other{-1};                  ///< Shooter or partner
    Part part{Part::Count};
    Vec3 local;                     ///< Position in aircraft coordinates when applicable
};

}  // namespace bw
