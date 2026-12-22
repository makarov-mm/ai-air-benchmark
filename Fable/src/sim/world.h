// BREAKWATER - the fixed world: terrain, geography, scenery layout, colliders and the coarse cloud field.
// Everything here is generated deterministically from kWorldSeed and is shared by rendering,
// physics, navigation and AI so that all systems agree on the same geography.
#pragma once

#include <string>
#include <vector>

#include "core/math.h"
#include "core/noise.h"

namespace bw {

// ---- Fixed design constants (east / north / altitude in meters) -------------------------------
constexpr float kRunwayAltitude = 18.0f;
constexpr float kRunwayHalfLength = 800.0f;
constexpr float kRunwayHalfWidth = 22.0f;
constexpr float kPatrolCenterEast = 0.0f;
constexpr float kPatrolCenterNorth = 3500.0f;
constexpr float kPatrolRadius = 12000.0f;
constexpr float kPatrolCeiling = 4000.0f;
constexpr float kPatrolWarnMargin = 1000.0f;
constexpr float kCeilingWarnMargin = 300.0f;
constexpr float kSunAzimuthDeg = 285.0f;
constexpr float kSunElevationDeg = 22.0f;
constexpr float kWindSpeed = 3.0f; // m/s, blowing from the north toward the south

// Unit vector pointing from the scene toward the sun.
Vec3 sunDirection();
// Wind velocity vector in world space (blows toward +Z, i.e. toward the south).
inline constexpr Vec3 windVelocity() { return {0.0f, 0.0f, kWindSpeed}; }
// ISA-like air density at an altitude above sea level.
float airDensity(float altitude);

// ---- Height fields ------------------------------------------------------------------------------
struct HeightField {
    int size = 0;        // samples per side
    float cell = 1.0f;   // meters between samples
    float originX = 0.0f, originZ = 0.0f; // world position of sample (0, 0)
    std::vector<float> data;
    float extent() const { return cell * static_cast<float>(size - 1); }
    bool contains(float x, float z, float margin = 0.0f) const {
        return x >= originX + margin && z >= originZ + margin && x <= originX + extent() - margin &&
               z <= originZ + extent() - margin;
    }
    float at(int ix, int iz) const { return data[static_cast<size_t>(iz) * static_cast<size_t>(size) + static_cast<size_t>(ix)]; }
    float& at(int ix, int iz) { return data[static_cast<size_t>(iz) * static_cast<size_t>(size) + static_cast<size_t>(ix)]; }
    float sample(float x, float z) const; // bilinear, clamped at the borders
};

// Height encoding shared by the CPU maps and the GPU R16 textures.
constexpr float kHeightMin = -128.0f;
constexpr float kHeightRange = 1152.0f; // heights span [-128, 1024]
inline uint16_t encodeHeight(float h) {
    float v = (h - kHeightMin) / kHeightRange;
    return static_cast<uint16_t>(clampf(v, 0.0f, 1.0f) * 65535.0f + 0.5f);
}
inline float decodeHeight(uint16_t v) { return kHeightMin + static_cast<float>(v) * (kHeightRange / 65535.0f); }

// ---- Scenery ------------------------------------------------------------------------------------
enum class SceneryKind : uint8_t {
    Hangar, ControlTower, FuelDrum, FuelTruck, Jeep, Tractor, FencePost, Windsock,
    Lighthouse, KeeperHouse, Warehouse, HarborCrane, Pier, BreakwaterSegment, FishingBoat, CargoShip,
    House, Church, Barn, StoneWall, Jetty, RadioMast, Count
};

struct SceneryItem {
    SceneryKind kind = SceneryKind::House;
    Vec3 pos;          // world position of the base center
    float yaw = 0.0f;  // rotation about +Y (radians); local +Z maps to the heading direction rotated by yaw
    Vec3 size;         // full extents: x = width, y = height, z = depth (local axes)
    uint32_t variant = 0;
};

// Oriented box collider (rotation about +Y only).
struct BoxCollider {
    Vec3 center;
    Vec3 half;
    float sinYaw = 0.0f, cosYaw = 1.0f;
    SceneryKind kind = SceneryKind::House;
};

struct TreeInstance {
    Vec3 pos;
    float scale = 1.0f;
    float yaw = 0.0f;
    uint8_t type = 0; // 0 = broadleaf, 1 = conifer
    uint8_t tint = 128;
};

// Axis-aligned paved rectangle of the home airfield (world X/Z), all at runway altitude.
enum class PavedKind : uint8_t { Runway = 0, Taxiway = 1, Apron = 2 };
struct PavedRect {
    float cx = 0.0f, cz = 0.0f, hx = 0.0f, hz = 0.0f;
    PavedKind kind = PavedKind::Taxiway;
};

enum class SurfaceType : uint8_t { Water, Runway, Paved, Grass, Sand, Rock };

// A single cumulus cell of the coarse cloud layout (before wind advection).
struct CloudCell {
    float x = 0.0f, z = 0.0f; // world position at time zero
    float radius = 1000.0f;   // overall radius of the cumulus cluster
    float base = 780.0f;      // all cumulus share nearly the same condensation level
    float top = 1300.0f;      // top of the tallest lobe
    float density = 1.0f;
};

// Coarse weather map: R = coverage (0..1), G = cloud top, B = cloud base (both normalized).
constexpr int kWeatherSize = 1024;
constexpr float kWeatherExtent = 51200.0f; // meters covered by the (tiling) weather map
constexpr float kCloudBaseMin = 600.0f;
constexpr float kCloudTopMax = 2200.0f;

struct WeatherSample {
    float coverage = 0.0f, base = 750.0f, top = 1500.0f;
};

class World {
public:
    // Generates the complete world. Deterministic for a given seed. 'quality' 1 = full resolution.
    void generate();
    bool generated() const { return m_generated; }

    // --- Terrain queries (world X/Z) ---
    float height(float x, float z) const;                 // terrain height (may be below sea level)
    float surfaceHeight(float x, float z) const { return maxf(height(x, z), 0.0f); } // ground or sea surface
    Vec3 normal(float x, float z) const;
    SurfaceType surfaceAt(float x, float z) const;
    bool onRunway(float x, float z) const;
    // First intersection of the segment with the terrain or sea surface. t is the fraction along the segment.
    bool segmentHitsSurface(Vec3 p0, Vec3 p1, float& t, bool& water) const;
    // True when the straight line between a and b is not blocked by terrain.
    bool terrainLineOfSight(Vec3 a, Vec3 b) const;
    // Highest terrain along a horizontal line (used by AI terrain avoidance).
    float maxHeightAlong(Vec3 from, Vec3 dir, float distance, int steps) const;

    // --- Static colliders ---
    bool segmentHitsCollider(Vec3 p0, Vec3 p1, float& t, Vec3& normal, const BoxCollider** hit = nullptr) const;
    bool pointInsideCollider(Vec3 p, const BoxCollider** hit = nullptr) const;

    // --- Clouds (coarse field shared by rendering and AI visibility) ---
    WeatherSample weatherAt(float x, float z, float time) const;
    float cloudDensity(Vec3 p, float time) const;
    // Optical depth along a segment (dimensionless; about 3 means "hidden").
    float cloudOpticalDepth(Vec3 a, Vec3 b, float time) const;
    // Combined terrain and cloud visibility test.
    bool canSee(Vec3 a, Vec3 b, float time, float maxOpticalDepth = 2.5f) const;

    // --- Data access for the renderer ---
    const HeightField& fine() const { return m_fine; }
    const HeightField& coarse() const { return m_coarse; }
    const std::vector<uint8_t>& featureMap() const { return m_feature; } // RGBA8, same grid as the fine map
    const std::vector<float>& fineShadow() const { return m_fineShadow; }
    const std::vector<float>& coarseShadow() const { return m_coarseShadow; }
    const std::vector<uint8_t>& weatherMap() const { return m_weather; } // RGBA8, kWeatherSize^2
    const std::vector<SceneryItem>& scenery() const { return m_scenery; }
    const std::vector<BoxCollider>& colliders() const { return m_colliders; }
    const std::vector<TreeInstance>& trees() const { return m_trees; }
    const std::vector<PavedRect>& paved() const { return m_paved; }
    const std::vector<CloudCell>& cloudCells() const { return m_cloudCells; }
    float generationSeconds() const { return m_generationSeconds; }
    float northIslandPeak() const { return m_northIslandPeak; }

    // Design-space helper used by generation code and tests: analytic terrain height before sampling.
    static float designHeight(float east, float north, int detailOctaves);

private:
    void buildHeightFields();
    void buildFeatureMap();
    void buildShadowMaps();
    void buildScenery();
    void buildTrees();
    void buildClouds();
    void addCollider(const SceneryItem& item, Vec3 localCenter, Vec3 half);
    void buildColliderGrid();

    bool m_generated = false;
    HeightField m_fine, m_coarse;
    std::vector<uint8_t> m_feature;
    std::vector<float> m_fineShadow, m_coarseShadow;
    std::vector<uint8_t> m_weather;
    std::vector<SceneryItem> m_scenery;
    std::vector<BoxCollider> m_colliders;
    std::vector<TreeInstance> m_trees;
    std::vector<PavedRect> m_paved;
    std::vector<CloudCell> m_cloudCells;
    // Uniform grid over the collider set.
    float m_gridOriginX = 0.0f, m_gridOriginZ = 0.0f, m_gridCell = 128.0f;
    int m_gridW = 0, m_gridH = 0;
    std::vector<std::vector<uint16_t>> m_gridCells;
    float m_generationSeconds = 0.0f;
    float m_northIslandPeak = 0.0f;
};

// Fine map layout constants (also used by shaders through uniforms).
constexpr int kFineSize = 3072;
constexpr float kFineCell = 4.0f;
constexpr float kFineCenterEast = 0.0f;
constexpr float kFineCenterNorth = 3000.0f;
constexpr int kCoarseSize = 2048;
constexpr float kCoarseCell = 32.0f;

} // namespace bw
