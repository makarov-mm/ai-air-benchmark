#pragma once

#include <vector>
#include <cstdint>
#include "core/Math.h"

namespace bw {

enum class SurfaceType : uint8_t {
    Ocean = 0,
    RunwayAsphalt,
    TaxiwayConcrete,
    Grass,
    Field,
    SandBeach,
    CliffRock,
    Road,
    BreakwaterStone,
    RidgeHeather
};

enum class SceneryKind : uint8_t {
    Hangar = 0,
    ControlTower,
    FuelDrumCluster,
    ServiceTruck,
    PerimeterFence,
    WindsockMast,
    Lighthouse,
    KeeperHouse,
    Pier,
    Warehouse,
    HarborCrane,
    FishingBoat,
    CargoShip,
    VillageHouse,
    VillageHall,
    StoneWall
};

struct SceneryObject {
    SceneryKind kind = SceneryKind::Hangar;
    Vec3 position{};          // World space base center (x=east, y=alt, z=-north)
    Quat orientation = Quat::Identity();
    Vec3 scale{1.0f, 1.0f, 1.0f};
    OBB collider{};
    bool collidable = true;
};

struct TreeInstance {
    Vec3 position{};
    float scale = 1.0f;
    float rotationY = 0.0f;
    float colorTint = 0.5f;
};

struct TerrainSample {
    float height = 0.0f;      // Meters above sea level (< 0 underwater bathymetry)
    Vec3 normal{0.0f, 1.0f, 0.0f};
    SurfaceType surface = SurfaceType::Ocean;
    float roadMask = 0.0f;
    float fieldMask = 0.0f;
};

class World {
public:
    // Fixed constants from specification
    static constexpr float kRunwayLength = 1600.0f;
    static constexpr float kRunwayWidth = 44.0f;
    static constexpr float kRunwayAltitude = 18.0f;
    static constexpr float kPlayerStartEast = 0.0f;
    static constexpr float kPlayerStartNorth = -690.0f;

    static constexpr float kPatrolCenterEast = 0.0f;
    static constexpr float kPatrolCenterNorth = 3500.0f;
    static constexpr float kPatrolRadius = 12000.0f;
    static constexpr float kPatrolWarnRadius = 11000.0f;
    static constexpr float kCeilingAltitude = 4000.0f;
    static constexpr float kCeilingWarnAltitude = 3700.0f;

    // Sun: azimuth 285 deg, elevation 22 deg
    static constexpr float kSunAzimuthDeg = 285.0f;
    static constexpr float kSunElevationDeg = 22.0f;

    // Wind: 3 m/s from the north (blowing southward: east=0, north=-3 -> world +Z = +3)
    static constexpr float kWindSpeedFromNorth = 3.0f;

    World();
    void Initialize();

    static Vec3 GetSunDirection();
    static Vec3 GetWindVelocityWorld(); // (0, 0, +3.0f)

    // Terrain & surface queries (east, north in meters; world pos x=east, z=-north)
    float GetTerrainHeightGeo(float east, float north) const;
    float GetTerrainHeightWorld(float worldX, float worldZ) const {
        return GetTerrainHeightGeo(worldX, -worldZ);
    }
    // Ground or sea surface height (max(0.0f, terrainHeight))
    float GetSurfaceHeightWorld(float worldX, float worldZ) const {
        return std::max(0.0f, GetTerrainHeightWorld(worldX, worldZ));
    }
    Vec3 GetTerrainNormalWorld(float worldX, float worldZ, float step = 2.0f) const;
    TerrainSample SampleTerrainGeo(float east, float north) const;
    bool IsOnRunway(float worldX, float worldZ, float margin = 0.0f) const;
    bool IsOnPavedAirfield(float worldX, float worldZ) const;

    // Wave elevation at ocean surface for visual/splash alignment
    float GetWaveHeightWorld(float worldX, float worldZ, float timeSec) const;

    // 3D Cloud density [0, 1] shared with AI visibility, HUD occlusion, lens flare & shader parameters
    float SampleCloudDensity(const Vec3& worldPos, float timeSec) const;
    float ComputeCloudTransmittance(const Vec3& worldP0, const Vec3& worldP1, float timeSec, int steps = 16) const;

    // Ray/segment vs terrain + water + solid scenery
    bool RaycastTerrainAndWater(
        const Vec3& worldP0,
        const Vec3& worldP1,
        Vec3* outHitPos,
        Vec3* outHitNormal,
        bool* outHitWater) const;

    bool RaycastScenery(
        const Vec3& worldP0,
        const Vec3& worldP1,
        SegmentHit* outHit,
        const SceneryObject** outObject = nullptr) const;

    // Check line of sight between two points (false if blocked by terrain or dense scenery)
    bool HasTerrainLineOfSight(const Vec3& worldP0, const Vec3& worldP1) const;

    const std::vector<SceneryObject>& GetScenery() const { return m_scenery; }
    const std::vector<TreeInstance>& GetTrees() const { return m_trees; }

private:
    void PopulateScenery();
    void PopulateTrees();

    std::vector<SceneryObject> m_scenery;
    std::vector<TreeInstance> m_trees;
};

} // namespace bw
