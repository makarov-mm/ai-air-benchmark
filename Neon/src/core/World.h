#pragma once

#include "Math.h"
#include <vector>
#include <string>
#include <cstdint>

namespace bw {

// World constants matching specification
constexpr float kRunwayLength        = 1600.0f;
constexpr float kRunwayWidth         = 44.0f;
constexpr float kRunwayElevation     = 18.0f;
constexpr float kRunwayHalfLen       = kRunwayLength * 0.5f;  // 800 m (north in [-800, +800])
constexpr float kRunwayHalfWidth     = kRunwayWidth * 0.5f;   // 22 m (east in [-22, +22])
constexpr float kSunAzimuthDeg       = 285.0f;
constexpr float kSunElevationDeg     = 22.0f;
constexpr float kWindSpeedMps        = 3.0f;  // From North -> blowing South (+Z world)
constexpr float kPatrolCenterEast    = 0.0f;
constexpr float kPatrolCenterNorth   = 3500.0f;
constexpr float kPatrolRadius        = 12000.0f;
constexpr float kPatrolWarnRadius    = 11000.0f; // Warn 1 km before lateral boundary
constexpr float kPatrolCeiling       = 4000.0f;
constexpr float kPatrolWarnCeiling   = 3700.0f;  // Warn 300 m below ceiling
constexpr float kPatrolTimeoutSec    = 20.0f;

// Standard Atmosphere (ISA) air density in kg/m^3 at altitude y (meters ASL)
inline float AirDensityAtAltitude(float altMeters) noexcept {
    float h = Clamp(altMeters, 0.0f, 11000.0f);
    // Troposphere model: T = 288.15 - 0.0065*h, rho = 1.225 * (T/288.15)^4.256
    float ratio = 1.0f - 2.25577e-5f * h;
    return 1.225f * std::pow(ratio, 4.25588f);
}

inline Vec3 GetSunDirection() noexcept {
    return DirFromAzElDeg(kSunAzimuthDeg, kSunElevationDeg);
}

inline Vec3 GetWindVelocityWorld() noexcept {
    // 3 m/s wind FROM North -> blowing South -> ENU (0, -3, 0) -> World (0, 0, +3)
    return FromENU(0.0f, -kWindSpeedMps, 0.0f);
}

// Surface type under a ground point
enum class SurfaceType : uint8_t {
    Water = 0,
    RunwayAsphalt,
    ConcreteApron,
    BeachSand,
    Grass,
    ForestFloor,
    RockCliff,
    RoadDirt
};

// Static scenery structure for rendering + collision
enum class PropKind : uint8_t {
    Hangar,
    ControlTower,
    FuelDrumCluster,
    ServiceTruck,
    FenceSegment,
    WindsockPole,
    Lighthouse,
    KeepersHouse,
    BreakwaterWall,
    Pier,
    Warehouse,
    HarborCrane,
    FishingBoat,
    CargoShip,
    VillageHouse,
    ChurchSteeple,
    StoneWall,
    TreePine,
    TreeBroadleaf,
    RockBoulder
};

struct WorldProp {
    PropKind kind = PropKind::Hangar;
    Vec3 position{0.0f};      // World position (base on ground or sea level)
    float yawRad = 0.0f;      // Rotation around +Y
    Vec3 scale{1.0f};         // Scale in meters or multiplier
    Vec3 colorTint{1.0f};     // Per-instance color variation
    AABB worldBounds{};       // Solid collision box (for aircraft / projectile collision)
    bool hasCollision = true;
    uint32_t variant = 0;
};

// Structured volumetric cumulus cloud cell (shared between CPU AI visibility and GPU raymarcher!)
struct CloudCell {
    Vec3 center{0.0f};   // World center (x=east, y=mid-altitude, z=-north) at t=0
    float radiusXZ = 500.0f;
    float baseY = 700.0f;
    float topY = 1700.0f;
    float density = 1.0f;
    float seed = 0.0f;
};

class World {
public:
    World();

    void Build(uint64_t seed = kDefaultSeed);

    // Continuous deterministic terrain elevation in meters ASL (negative = seabed below sea level)
    float GetTerrainHeight(float worldX, float worldZ) const noexcept;

    // Ground height clamped to sea level (max(0, terrainHeight))
    float GetSurfaceHeight(float worldX, float worldZ) const noexcept {
        return std::max(0.0f, GetTerrainHeight(worldX, worldZ));
    }

    // Continuous terrain normal via finite differences
    Vec3 GetTerrainNormal(float worldX, float worldZ) const noexcept;

    // Surface classification for ground physics and terrain shading
    SurfaceType GetSurfaceType(float worldX, float worldZ) const noexcept;

    // Is point on the main asphalt runway? (east in [-22, 22], north in [-800, 800])
    bool IsOnRunway(float worldX, float worldZ, float margin = 0.0f) const noexcept;

    // Is point on concrete apron/taxiways west of runway?
    bool IsOnApron(float worldX, float worldZ) const noexcept;

    // Road mask [0, 1] for East Head winding road & North Island village roads
    float GetRoadMask(float worldX, float worldZ) const noexcept;

    // Continuous patrol boundary queries
    float DistanceFromPatrolCenter(const Vec3& worldPos) const noexcept;
    bool IsNearPatrolBoundary(const Vec3& worldPos) const noexcept;
    bool IsOutsidePatrolBoundary(const Vec3& worldPos) const noexcept;
    Vec3 DirectionToPatrolCenter(const Vec3& worldPos) const noexcept;

    // Terrain & scenery ray/segment collision (continuous check for projectiles, aircraft, camera)
    bool RaycastTerrain(const Vec3& p0, const Vec3& p1, float& outT, Vec3& outPos, Vec3& outNormal) const noexcept;
    bool RaycastScenery(const Vec3& p0, const Vec3& p1, float& outT, Vec3& outPos, Vec3& outNormal, PropKind* outKind = nullptr) const noexcept;
    bool HasTerrainLineOfSight(const Vec3& a, const Vec3& b) const noexcept;

    // Shared 3D volumetric cloud field (advected by 3 m/s north wind)
    float SampleCloudDensity(const Vec3& worldPos, float timeSec) const noexcept;
    // Returns optical depth integral along segment [a, b] (transmittance = exp(-opticalDepth))
    float ComputeCloudOpticalDepth(const Vec3& a, const Vec3& b, float timeSec, int steps = 16) const noexcept;
    // Transmittance in [0, 1] between a and b through clouds
    float ComputeCloudTransmittance(const Vec3& a, const Vec3& b, float timeSec, int steps = 16) const noexcept;
    // Cloud shadow factor [0.35, 1.0] cast onto a ground/water point from the sun
    float SampleCloudShadow(const Vec3& worldPos, float timeSec) const noexcept;

    const std::vector<WorldProp>& GetProps() const noexcept { return m_props; }
    const std::vector<WorldProp>& GetSolidProps() const noexcept { return m_solidProps; }
    const std::vector<CloudCell>& GetCloudCells() const noexcept { return m_clouds; }

    // Key mission landmarks in World coordinates
    static Vec3 PlayerStartPos() noexcept { return FromENU(0.0f, -690.0f, kRunwayElevation); }
    static Vec3 ChannelWaypointPos() noexcept { return FromENU(0.0f, 3200.0f, 550.0f); }
    static Vec3 LighthousePos() noexcept { return FromENU(1150.0f, 1450.0f, 62.0f); }
    static Vec3 HarborCenterPos() noexcept { return FromENU(-1500.0f, 2600.0f, 0.0f); }
    static Vec3 NorthIslandCenterPos() noexcept { return FromENU(350.0f, 6300.0f, 0.0f); }
    static Vec3 ApproachMarkerPos() noexcept {
        // 2,500 m south of runway threshold (north = -800 - 2500 = -3300), 160 m above runway elevation (178 m ASL)
        return FromENU(0.0f, -3300.0f, kRunwayElevation + 160.0f);
    }

private:
    void BuildClouds(Rng64& rng);
    void BuildProps(Rng64& rng);
    void AddProp(const WorldProp& p);

    std::vector<WorldProp> m_props;
    std::vector<WorldProp> m_solidProps;
    std::vector<CloudCell> m_clouds;
};

} // namespace bw
