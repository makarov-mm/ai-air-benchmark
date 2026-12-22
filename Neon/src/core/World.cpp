#include "World.h"
#include <cmath>
#include <algorithm>

namespace bw {

namespace {

inline float DistToSegment2D(float px, float py, float ax, float ay, float bx, float by) noexcept {
    float abx = bx - ax;
    float aby = by - ay;
    float apx = px - ax;
    float apy = py - ay;
    float lenSq = abx * abx + aby * aby;
    float t = (lenSq > 1e-6f) ? Saturate((apx * abx + apy * aby) / lenSq) : 0.0f;
    float cx = ax + abx * t - px;
    float cy = ay + aby * t - py;
    return std::sqrt(cx * cx + cy * cy);
}

// Smooth radial hill contribution (Gaussian-like with compact smooth falloff)
inline float RadialHill(float east, float north, float ce, float cn,
                        float rx, float rz, float height, float power = 1.6f) noexcept {
    float dx = (east - ce) / rx;
    float dz = (north - cn) / rz;
    float r2 = dx * dx + dz * dz;
    if (r2 >= 1.0f) return 0.0f;
    float t = 1.0f - r2;
    return height * std::pow(t, power);
}

// Evaluate distance to a polyline in (east, north)
template <size_t N>
inline float DistToPolyline(float east, float north, const std::array<Vec2, N>& pts) noexcept {
    float best = 1e9f;
    for (size_t i = 0; i + 1 < N; ++i) {
        float d = DistToSegment2D(east, north, pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y);
        if (d < best) best = d;
    }
    return best;
}

constexpr std::array<Vec2, 7> kEastHeadRoad = {{
    {-120.0f,  520.0f},
    { 180.0f,  680.0f},
    { 460.0f,  860.0f},
    { 720.0f, 1020.0f},
    { 910.0f, 1180.0f},
    {1040.0f, 1320.0f},
    {1125.0f, 1410.0f}
}};

constexpr std::array<Vec2, 6> kNorthVillageRoadA = {{
    {-1020.0f, 5450.0f},
    { -760.0f, 5780.0f},
    { -540.0f, 6120.0f},
    { -280.0f, 6360.0f},
    {   60.0f, 6520.0f},
    {  340.0f, 6780.0f}
}};

constexpr std::array<Vec2, 5> kNorthVillageRoadB = {{
    { -540.0f, 6120.0f},
    { -680.0f, 6460.0f},
    { -890.0f, 6820.0f},
    { -720.0f, 7180.0f},
    { -420.0f, 7420.0f}
}};

} // namespace

World::World() {
    Build(kDefaultSeed);
}

void World::Build(uint64_t seed) {
    m_props.clear();
    m_solidProps.clear();
    m_clouds.clear();
    Rng64 rng(seed);
    BuildClouds(rng);
    BuildProps(rng);
}

float World::GetTerrainHeight(float worldX, float worldZ) const noexcept {
    const float east  = worldX;
    const float north = -worldZ;

    // Base seabed depth around -38 m
    float h = -38.0f;

    // Domain warp for natural irregular coastlines
    float warpE = (noise::Fbm2D(east * 0.00055f + 3.1f, north * 0.00055f - 1.7f, 3, 19440817u) - 0.5f) * 320.0f;
    float warpN = (noise::Fbm2D(east * 0.00055f - 7.3f, north * 0.00055f + 4.9f, 3, 19440901u) - 0.5f) * 320.0f;

    // ------------------------------------------------------------------------
    // 1. HOME ISLAND & EAST HEAD
    // ------------------------------------------------------------------------
    if (east > -3400.0f && east < 3200.0f && north > -2800.0f && north < 3600.0f) {
        // Reduce coastline warp near the runway north shore crossing (0, 1150) so shore crosses cleanly at N=1150
        float runwayAxisFade = SmoothStep(150.0f, 650.0f, std::fabs(east));
        float we = east  + warpE * 0.55f * runwayAxisFade;
        float wn = north + warpN * 0.55f * runwayAxisFade;

        // Main Home Island platform (centered around (-120, -120))
        float homeLand = RadialHill(we, wn, -120.0f, -80.0f, 1550.0f, 1480.0f, 62.0f, 1.35f);
        // Southern extension & gentle hills south-west of airfield
        homeLand += RadialHill(we, wn, -780.0f, -920.0f, 1050.0f, 920.0f, 52.0f, 1.5f);
        homeLand += RadialHill(we, wn,  620.0f, -720.0f,  950.0f, 950.0f, 44.0f, 1.5f);
        // Western peninsula sheltering the Harbor at (-1500, 2600)
        // Land arm wraps from (-1100, 800) -> (-2200, 1900) -> (-2250, 2850) -> (-1800, 3250)
        homeLand += RadialHill(we, wn, -1350.0f, 1150.0f, 980.0f, 980.0f, 56.0f, 1.45f);
        homeLand += RadialHill(we, wn, -2150.0f, 2150.0f, 760.0f, 950.0f, 66.0f, 1.45f);
        homeLand += RadialHill(we, wn, -2050.0f, 2950.0f, 680.0f, 620.0f, 54.0f, 1.5f);
        homeLand += RadialHill(we, wn, -1450.0f, 3250.0f, 560.0f, 360.0f, 46.0f, 1.6f);

        // Carve out the sheltered harbor basin right at (-1500, 2600) opening east-northeast
        float harborBasin = RadialHill(east, north, -1420.0f, 2580.0f, 620.0f, 520.0f, 58.0f, 1.8f);
        float harborMouth = RadialHill(east, north,  -880.0f, 2680.0f, 520.0f, 360.0f, 48.0f, 1.7f);
        homeLand -= (harborBasin + harborMouth);

        // East Head peninsula connecting Home Island NE to the lighthouse at (1150, 1450, 62)
        float eastArm = RadialHill(we, wn, 720.0f, 820.0f, 780.0f, 850.0f, 62.0f, 1.45f);
        float eastHeadCore = RadialHill(east, north, 1150.0f, 1450.0f, 560.0f, 540.0f, 98.0f, 1.65f);
        // Steep rocky cliffs on outer NE side of East Head
        float cliffDetail = (noise::Ridged2D(east * 0.0032f, north * 0.0032f, 3, 19440833u) - 0.35f) * 14.0f;
        float eastHeadTotal = eastArm + eastHeadCore + cliffDetail * SmoothStep(15.0f, 55.0f, eastHeadCore);

        float rollingNoise = (noise::Fbm2D(east * 0.0018f, north * 0.0018f, 4, 19440819u) - 0.5f) * 18.0f;
        float fineNoise = (noise::Fbm2D(east * 0.009f, north * 0.009f, 3, 19440823u) - 0.5f) * 3.0f;

        float homeElev = -38.0f + std::max(homeLand, 0.0f) + eastHeadTotal;
        float landMask = SmoothStep(-6.0f, 12.0f, homeElev);
        homeElev += (rollingNoise + fineNoise) * landMask;

        // Enforce smooth plateau for the Home Airfield runway + west apron + east grass strip
        // Runway center (0, 0), length 1600 (N in [-800, 800]), width 44 (E in [-22, 22])
        // Flat plateau covers E in [-260, +135], N in [-880, +880], blending smoothly outward
        float dxFlat = 0.0f;
        if (east < -260.0f) dxFlat = -260.0f - east;
        else if (east > 135.0f) dxFlat = east - 135.0f;

        float dzFlat = 0.0f;
        if (north < -880.0f) dzFlat = -880.0f - north;
        else if (north > 880.0f) dzFlat = north - 880.0f;

        float distOutsidePad = std::sqrt(dxFlat * dxFlat + dzFlat * dzFlat);
        float padBlend = 1.0f - SmootherStep(0.0f, 220.0f, distOutsidePad);
        homeElev = Lerp(homeElev, kRunwayElevation, padBlend);

        // Enforce exact shoreline crossing on runway axis (east=0) at north=1150 m:
        // From north=880 (alt=18m) down smoothly to north=1150 (alt=0m) and into channel seabed
        if (north > 860.0f && north < 1650.0f && std::fabs(east) < 520.0f) {
            float lateralW = 1.0f - SmootherStep(120.0f, 520.0f, std::fabs(east));
            float tCoast = (north - 880.0f) / (1150.0f - 880.0f); // 0 at N=880, 1 at N=1150
            float targetCoastalH;
            if (tCoast <= 0.0f) {
                targetCoastalH = kRunwayElevation;
            } else if (tCoast <= 1.0f) {
                // Smooth beach bluff from 18 m down to 0 m at exactly N = 1150 m
                float s = tCoast * tCoast * (3.0f - 2.0f * tCoast);
                targetCoastalH = kRunwayElevation * (1.0f - s);
            } else {
                // Gently sloping underwater seabed north of 1150 m
                float under = (north - 1150.0f) / 350.0f;
                targetCoastalH = -34.0f * SmoothStep(0.0f, 1.0f, under);
            }
            homeElev = Lerp(homeElev, targetCoastalH, lateralW);
        }

        // Shallow drainage ditch east of the runway (east ~ 42 m, north in [-760, 760])
        if (north > -760.0f && north < 760.0f && east > 34.0f && east < 50.0f) {
            float dDitch = std::fabs(east - 42.0f);
            float endFade = SmoothStep(-760.0f, -710.0f, north) * (1.0f - SmoothStep(710.0f, 760.0f, north));
            float depth = (1.0f - SmoothStep(1.5f, 7.5f, dDitch)) * 1.15f * endFade;
            homeElev -= depth;
        }

        // Exact lighthouse plateau at East Head (1150, 1450, 62 m)
        float distLH = std::sqrt((east - 1150.0f) * (east - 1150.0f) + (north - 1450.0f) * (north - 1450.0f));
        if (distLH < 130.0f) {
            float lhBlend = 1.0f - SmootherStep(24.0f, 130.0f, distLH);
            homeElev = Lerp(homeElev, 62.0f, lhBlend);
        }

        // Flat harbor quay shelf on the west shore of Harbor Basin: east in [-1960, -1720], north in [2260, 2860] at 3.5 m
        if (east > -2050.0f && east < -1620.0f && north > 2180.0f && north < 2940.0f) {
            float qdx = 0.0f;
            if (east < -1940.0f) qdx = -1940.0f - east;
            else if (east > -1750.0f) qdx = east - (-1750.0f);
            float qdz = 0.0f;
            if (north < 2280.0f) qdz = 2280.0f - north;
            else if (north > 2820.0f) qdz = north - 2820.0f;
            float qd = std::sqrt(qdx * qdx + qdz * qdz);
            float qb = 1.0f - SmootherStep(0.0f, 90.0f, qd);
            homeElev = Lerp(homeElev, 3.6f, qb);
        }

        h = std::max(h, homeElev);
    }

    // ------------------------------------------------------------------------
    // 2. NORTH ISLAND (centered at (350, 6300), ~4 km E-W x ~3 km N-S, 420 m E ridge)
    // ------------------------------------------------------------------------
    if (east > -2400.0f && east < 3100.0f && north > 4100.0f && north < 8600.0f) {
        float we = east  + warpE * 0.85f;
        float wn = north + warpN * 0.85f;

        // Irregular ~4 km x 3 km landmass footprint
        float baseMass = RadialHill(we, wn, 350.0f, 6300.0f, 2080.0f, 1540.0f, 76.0f, 1.25f);
        // Extra coastal lobes for natural irregular silhouette
        baseMass += RadialHill(we, wn, -950.0f, 6000.0f, 920.0f, 980.0f, 34.0f, 1.5f);
        baseMass += RadialHill(we, wn, 1500.0f, 6450.0f, 1020.0f, 1180.0f, 52.0f, 1.4f);
        baseMass += RadialHill(we, wn,  220.0f, 7350.0f, 1200.0f, 720.0f, 40.0f, 1.5f);

        // Broad southern cove keeping clear approach over channel
        baseMass -= RadialHill(we, wn, 120.0f, 4880.0f, 720.0f, 440.0f, 32.0f, 1.6f);

        // Eastern 420 m mountain ridge (centered along east ~1500, north ~6400)
        float ridgeMain = RadialHill(east, north, 1520.0f, 6380.0f, 880.0f, 1080.0f, 365.0f, 1.65f);
        float ridgeSubN = RadialHill(east, north, 1280.0f, 7120.0f, 650.0f, 620.0f, 185.0f, 1.7f);
        float ridgeSubS = RadialHill(east, north, 1340.0f, 5650.0f, 620.0f, 580.0f, 155.0f, 1.7f);
        float ridgeDetail = noise::Ridged2D(east * 0.0016f, north * 0.0016f, 4, 19440851u) * 68.0f;
        float ridgeFactor = SmoothStep(25.0f, 220.0f, ridgeMain + ridgeSubN + ridgeSubS);

        // Broad western valley around (-550, 6200) -> gently scooped to ~28..60 m
        float valleyScoop = RadialHill(east, north, -560.0f, 6220.0f, 820.0f, 780.0f, 42.0f, 1.7f);
        // Gentle western hills framing the valley
        float westHill = RadialHill(east, north, -1250.0f, 6850.0f, 680.0f, 680.0f, 95.0f, 1.6f);

        float macroNoise = (noise::Fbm2D(east * 0.0014f, north * 0.0014f, 4, 19440863u) - 0.5f) * 32.0f;
        float microNoise = (noise::Fbm2D(east * 0.008f, north * 0.008f, 3, 19440877u) - 0.5f) * 4.5f;

        float northElev = -38.0f + baseMass + ridgeMain + ridgeSubN + ridgeSubS + westHill - valleyScoop;
        float landMask = SmoothStep(-4.0f, 14.0f, northElev);
        northElev += (macroNoise + microNoise) * landMask + ridgeDetail * ridgeFactor;

        // Calibrate exact eastern ridge summit around 420 m
        float distPeak = std::sqrt((east - 1520.0f) * (east - 1520.0f) + (north - 6380.0f) * (north - 6380.0f));
        if (distPeak < 380.0f) {
            float peakW = 1.0f - SmootherStep(0.0f, 380.0f, distPeak);
            northElev = Lerp(northElev, 420.0f, peakW * 0.55f);
        }

        // Flatten village terrace slightly around (-540, 6120) so village cottages sit nicely on gentle slope
        float distVillage = std::sqrt((east + 540.0f) * (east + 540.0f) + (north - 6120.0f) * (north - 6120.0f));
        if (distVillage < 240.0f) {
            float vb = 1.0f - SmootherStep(80.0f, 240.0f, distVillage);
            northElev = Lerp(northElev, 32.0f, vb * 0.6f);
        }

        h = std::max(h, northElev);
    }

    // ------------------------------------------------------------------------
    // 3. OUTER SCENERY: Distant islands & receding mountain silhouettes (11..28 km)
    // ------------------------------------------------------------------------
    struct DistantIsland {
        float ce, cn, rx, rz, height;
    };
    static constexpr DistantIsland kOuterIslands[] = {
        // Distant NW archipelago & mountain chain
        {-8800.0f, 10800.0f, 4400.0f, 3400.0f, 490.0f},
        {-13200.0f, 6400.0f, 4600.0f, 3800.0f, 560.0f},
        // Far North mountain massif across the strait (scenic backdrop behind North Island)
        { -1400.0f, 16800.0f, 6800.0f, 4200.0f, 680.0f},
        {  6800.0f, 15200.0f, 5600.0f, 3800.0f, 610.0f},
        // Eastern outer islands
        {  9600.0f,  6800.0f, 3800.0f, 3200.0f, 380.0f},
        { 11800.0f, -1200.0f, 4200.0f, 3600.0f, 430.0f},
        // Western & Southern distant islets
        {-11200.0f, -5400.0f, 4200.0f, 3500.0f, 340.0f},
        {  3800.0f, -10800.0f, 4800.0f, 3200.0f, 390.0f},
        // Mid-distance small rocky islets for parallax
        {  5400.0f,  2600.0f, 1100.0f,  950.0f, 145.0f},
        { -5200.0f,  5800.0f, 1250.0f, 1050.0f, 165.0f},
        {  4600.0f,  9400.0f, 1300.0f, 1100.0f, 195.0f}
    };

    for (const auto& isl : kOuterIslands) {
        if (std::fabs(east - isl.ce) < isl.rx * 1.15f && std::fabs(north - isl.cn) < isl.rz * 1.15f) {
            float we = east  + warpE * 1.6f;
            float wn = north + warpN * 1.6f;
            float base = RadialHill(we, wn, isl.ce, isl.cn, isl.rx, isl.rz, isl.height + 38.0f, 1.55f);
            if (base > 1.0f) {
                float rdg = noise::Ridged2D(east * 0.00055f, north * 0.00055f, 4, 19440919u);
                float elev = -38.0f + base * (0.65f + 0.55f * rdg);
                h = std::max(h, elev);
            }
        }
    }

    return h;
}

Vec3 World::GetTerrainNormal(float worldX, float worldZ) const noexcept {
    constexpr float eps = 2.0f;
    float hL = GetTerrainHeight(worldX - eps, worldZ);
    float hR = GetTerrainHeight(worldX + eps, worldZ);
    float hD = GetTerrainHeight(worldX, worldZ - eps);
    float hU = GetTerrainHeight(worldX, worldZ + eps);
    Vec3 n{hL - hR, 2.0f * eps, hD - hU};
    return NormalizeOr(n, {0.0f, 1.0f, 0.0f});
}

bool World::IsOnRunway(float worldX, float worldZ, float margin) const noexcept {
    float east = worldX;
    float north = -worldZ;
    return std::fabs(east) <= (kRunwayHalfWidth + margin) &&
           std::fabs(north) <= (kRunwayHalfLen + margin);
}

bool World::IsOnApron(float worldX, float worldZ) const noexcept {
    float east = worldX;
    float north = -worldZ;
    // Main apron west of runway
    if (east >= -200.0f && east <= -55.0f && north >= -420.0f && north <= 320.0f) return true;
    // Three connecting taxiways between apron and runway
    if (east >= -58.0f && east <= -20.0f) {
        if (std::fabs(north + 360.0f) <= 14.0f) return true;
        if (std::fabs(north -   0.0f) <= 14.0f) return true;
        if (std::fabs(north - 260.0f) <= 14.0f) return true;
    }
    return false;
}

float World::GetRoadMask(float worldX, float worldZ) const noexcept {
    float east = worldX;
    float north = -worldZ;
    float dMin = 1e9f;

    if (east > -220.0f && east < 1260.0f && north > 420.0f && north < 1520.0f) {
        dMin = std::min(dMin, DistToPolyline(east, north, kEastHeadRoad));
    }
    if (east > -1200.0f && east < 520.0f && north > 5300.0f && north < 7600.0f) {
        dMin = std::min(dMin, DistToPolyline(east, north, kNorthVillageRoadA));
        dMin = std::min(dMin, DistToPolyline(east, north, kNorthVillageRoadB));
    }
    if (dMin > 14.0f) return 0.0f;
    return 1.0f - SmoothStep(4.0f, 10.5f, dMin);
}

SurfaceType World::GetSurfaceType(float worldX, float worldZ) const noexcept {
    if (IsOnRunway(worldX, worldZ, 0.0f)) return SurfaceType::RunwayAsphalt;
    if (IsOnApron(worldX, worldZ)) return SurfaceType::ConcreteApron;

    float h = GetTerrainHeight(worldX, worldZ);
    if (h <= 0.1f) return SurfaceType::Water;
    if (GetRoadMask(worldX, worldZ) > 0.5f && h > 1.5f) return SurfaceType::RoadDirt;

    Vec3 n = GetTerrainNormal(worldX, worldZ);
    if (n.y < 0.72f || h > 220.0f) return SurfaceType::RockCliff;
    if (h < 3.5f) return SurfaceType::BeachSand;

    float forestN = noise::Fbm2D(worldX * 0.0022f + 11.3f, worldZ * 0.0022f - 5.1f, 3, 19440977u);
    if (h > 26.0f && forestN > 0.52f) return SurfaceType::ForestFloor;
    return SurfaceType::Grass;
}

float World::DistanceFromPatrolCenter(const Vec3& worldPos) const noexcept {
    float east = worldPos.x - kPatrolCenterEast;
    float north = (-worldPos.z) - kPatrolCenterNorth;
    return std::sqrt(east * east + north * north);
}

bool World::IsNearPatrolBoundary(const Vec3& worldPos) const noexcept {
    return DistanceFromPatrolCenter(worldPos) >= kPatrolWarnRadius ||
           worldPos.y >= kPatrolWarnCeiling;
}

bool World::IsOutsidePatrolBoundary(const Vec3& worldPos) const noexcept {
    return DistanceFromPatrolCenter(worldPos) > kPatrolRadius ||
           worldPos.y > kPatrolCeiling;
}

Vec3 World::DirectionToPatrolCenter(const Vec3& worldPos) const noexcept {
    Vec3 center = FromENU(kPatrolCenterEast, kPatrolCenterNorth, Clamp(worldPos.y, 600.0f, 1800.0f));
    return NormalizeOr(center - worldPos, {0.0f, 0.0f, -1.0f});
}

bool World::RaycastTerrain(const Vec3& p0, const Vec3& p1, float& outT, Vec3& outPos, Vec3& outNormal) const noexcept {
    float dist = (p1 - p0).Length();
    if (dist < 1e-5f) return false;
    int steps = std::clamp(static_cast<int>(std::ceil(dist / 25.0f)), 4, 256);

    float prevT = 0.0f;
    Vec3 prevP = p0;
    float prevClear = prevP.y - GetSurfaceHeight(prevP.x, prevP.z);
    if (prevClear <= 0.0f) {
        outT = 0.0f;
        outPos = p0;
        outNormal = (GetTerrainHeight(p0.x, p0.z) <= 0.0f) ? Vec3{0, 1, 0} : GetTerrainNormal(p0.x, p0.z);
        return true;
    }

    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        Vec3 p = Lerp(p0, p1, t);
        float clear = p.y - GetSurfaceHeight(p.x, p.z);
        if (clear <= 0.0f) {
            // Binary refine hit interval [prevT, t]
            float lo = prevT;
            float hi = t;
            for (int iter = 0; iter < 8; ++iter) {
                float mid = 0.5f * (lo + hi);
                Vec3 pm = Lerp(p0, p1, mid);
                if (pm.y - GetSurfaceHeight(pm.x, pm.z) <= 0.0f) hi = mid;
                else lo = mid;
            }
            outT = hi;
            outPos = Lerp(p0, p1, hi);
            float th = GetTerrainHeight(outPos.x, outPos.z);
            outNormal = (th <= 0.05f) ? Vec3{0.0f, 1.0f, 0.0f} : GetTerrainNormal(outPos.x, outPos.z);
            return true;
        }
        prevT = t;
        prevP = p;
        prevClear = clear;
    }
    return false;
}

bool World::RaycastScenery(const Vec3& p0, const Vec3& p1, float& outT, Vec3& outPos, Vec3& outNormal, PropKind* outKind) const noexcept {
    bool hit = false;
    float bestT = 2.0f;
    Vec3 bestN{0.0f, 1.0f, 0.0f};
    PropKind bestKind = PropKind::Hangar;

    Vec3 segMin = Min(p0, p1);
    Vec3 segMax = Max(p0, p1);

    for (const auto& prop : m_solidProps) {
        if (prop.worldBounds.maxPt.x < segMin.x || prop.worldBounds.minPt.x > segMax.x ||
            prop.worldBounds.maxPt.y < segMin.y || prop.worldBounds.minPt.y > segMax.y ||
            prop.worldBounds.maxPt.z < segMin.z || prop.worldBounds.minPt.z > segMax.z) {
            continue;
        }
        float t = 0.0f;
        Vec3 n{};
        if (SegmentIntersectsAABB(p0, p1, prop.worldBounds.Center(), prop.worldBounds.Extents(), t, &n)) {
            if (t < bestT) {
                bestT = t;
                bestN = n;
                bestKind = prop.kind;
                hit = true;
            }
        }
    }
    if (hit) {
        outT = bestT;
        outPos = Lerp(p0, p1, bestT);
        outNormal = bestN;
        if (outKind) *outKind = bestKind;
    }
    return hit;
}

bool World::HasTerrainLineOfSight(const Vec3& a, const Vec3& b) const noexcept {
    float t = 0.0f;
    Vec3 pos{}, norm{};
    if (RaycastTerrain(a, b, t, pos, norm) && t < 0.995f) return false;
    return true;
}

void World::BuildClouds(Rng64& rng) {
    // Wind advects clouds slowly southward (+Z) at 3 m/s.
    // Cloud bases ~650-900 m, tops ~1500-2100 m, ~35% sky coverage.
    // Clear opening over runway around (0, 0), radius ~1,800 m.
    auto AddCluster = [&](float east, float north, float radius, float baseY, float topY, float density) {
        CloudCell c;
        c.center = FromENU(east, north, 0.5f * (baseY + topY));
        c.radiusXZ = radius;
        c.baseY = baseY;
        c.topY = topY;
        c.density = density;
        c.seed = rng.Range(0.0f, 100.0f);
        m_clouds.push_back(c);
    };

    // 1. Prominent cloud bank WEST of the channel (player can fly around, through, and above it)
    //    Also positioned so the 30-38 s benchmark cloud skimming segment enters cleanly!
    AddCluster(-1950.0f, 2900.0f, 1150.0f, 680.0f, 1850.0f, 1.05f);
    AddCluster(-2650.0f, 3450.0f, 1250.0f, 700.0f, 1980.0f, 1.10f);
    AddCluster(-1350.0f, 3550.0f,  920.0f, 710.0f, 1740.0f, 0.95f);
    AddCluster(-2300.0f, 4250.0f, 1100.0f, 740.0f, 1920.0f, 1.00f);
    AddCluster(-3300.0f, 2500.0f, 1300.0f, 720.0f, 1860.0f, 0.95f);

    // 2. Prominent cloud bank OVER the eastern ridge of North Island (hero cumulus visible from runway!)
    AddCluster( 1550.0f, 6250.0f, 1350.0f, 790.0f, 2080.0f, 1.15f);
    AddCluster( 2350.0f, 6750.0f, 1200.0f, 820.0f, 2020.0f, 1.05f);
    AddCluster(  750.0f, 6700.0f, 1100.0f, 780.0f, 1960.0f, 1.00f);
    AddCluster( 1950.0f, 5550.0f,  980.0f, 760.0f, 1820.0f, 0.95f);
    // Dramatic tall cumulus visible straight ahead above distant North Island on frame 1!
    AddCluster(  280.0f, 7650.0f, 1400.0f, 830.0f, 2090.0f, 1.12f);
    AddCluster( -850.0f, 7150.0f, 1180.0f, 800.0f, 1940.0f, 1.02f);

    // 3. Tactical cloud puff on west-central channel edge (~30-38 s benchmark cloud grazing)
    AddCluster( -720.0f, 4450.0f,  740.0f, 720.0f, 1620.0f, 0.95f);

    // 4. Scattered coastal & horizon cumulus banks (keeping runway opening radius ~1900 m clear!)
    struct FixedCloud { float e, n, r, b, t, d; };
    static constexpr FixedCloud kExtraClouds[] = {
        { 3200.0f,  2900.0f, 1150.0f, 740.0f, 1820.0f, 0.92f},
        { 4600.0f,  4200.0f, 1450.0f, 780.0f, 1980.0f, 0.95f},
        { 4100.0f,  8600.0f, 1550.0f, 820.0f, 2060.0f, 1.00f},
        {-4200.0f,  6600.0f, 1500.0f, 760.0f, 1950.0f, 0.96f},
        {-4900.0f,  9200.0f, 1650.0f, 810.0f, 2040.0f, 0.98f},
        {-1500.0f, 10800.0f, 1750.0f, 840.0f, 2100.0f, 1.02f},
        { 1800.0f, 11200.0f, 1700.0f, 830.0f, 2080.0f, 1.00f},
        { 6400.0f,  7600.0f, 1600.0f, 800.0f, 1960.0f, 0.92f},
        {-5800.0f,  1400.0f, 1500.0f, 740.0f, 1860.0f, 0.90f},
        {-3600.0f, -2400.0f, 1350.0f, 720.0f, 1780.0f, 0.88f},
        { 3600.0f, -1800.0f, 1400.0f, 730.0f, 1800.0f, 0.88f},
        {  400.0f, -4800.0f, 1500.0f, 760.0f, 1840.0f, 0.90f},
        {-6400.0f, -5200.0f, 1700.0f, 780.0f, 1920.0f, 0.88f},
        { 6800.0f, -4600.0f, 1650.0f, 780.0f, 1900.0f, 0.88f},
        { 8400.0f,  1600.0f, 1750.0f, 800.0f, 1980.0f, 0.92f},
        {-8200.0f,  4800.0f, 1800.0f, 780.0f, 2000.0f, 0.94f},
        {-2400.0f, 14400.0f, 2100.0f, 860.0f, 2100.0f, 0.95f},
        { 4600.0f, 14000.0f, 2000.0f, 850.0f, 2080.0f, 0.95f},
        { 9800.0f, 10800.0f, 2000.0f, 850.0f, 2060.0f, 0.90f},
        {-9600.0f, 10200.0f, 2050.0f, 840.0f, 2050.0f, 0.92f}
    };
    for (const auto& fc : kExtraClouds) {
        AddCluster(fc.e, fc.n, fc.r, fc.b, fc.t, fc.d);
    }
}

float World::SampleCloudDensity(const Vec3& worldPos, float timeSec) const noexcept {
    // Quick vertical slab reject (clouds live in 620..2160 m)
    if (worldPos.y < 620.0f || worldPos.y > 2160.0f) return 0.0f;

    // Advect sample back against wind (wind blows +Z at 3 m/s)
    Vec3 adv = worldPos - GetWindVelocityWorld() * timeSec;

    // Keep immediate runway overhead clearing calm & open
    float runwayDistSq = worldPos.x * worldPos.x + worldPos.z * worldPos.z;
    if (runwayDistSq < 1450.0f * 1450.0f) {
        float clearFade = SmoothStep(1100.0f, 1450.0f, std::sqrt(runwayDistSq));
        if (clearFade <= 0.001f) return 0.0f;
    }

    float maxMacro = 0.0f;
    for (const auto& c : m_clouds) {
        if (adv.y < c.baseY || adv.y > c.topY) continue;
        float dx = adv.x - c.center.x;
        float dz = adv.z - c.center.z;
        float r2 = dx * dx + dz * dz;
        float R = c.radiusXZ;
        if (r2 >= R * R) continue;

        float hNorm = (adv.y - c.baseY) / (c.topY - c.baseY); // 0 at flat cumulus base, 1 at dome top
        // Cumulus vertical silhouette: flat base rising swiftly, rounded billowing dome tapering near top
        float horizScale = 1.0f - 0.55f * hNorm * hNorm;
        float radialNorm = std::sqrt(r2) / (R * std::max(0.25f, horizScale));
        if (radialNorm >= 1.0f) continue;

        float radialShape = 1.0f - radialNorm * radialNorm;
        float vertShape = SmoothStep(0.0f, 0.14f, hNorm) * (1.0f - SmoothStep(0.62f, 1.0f, hNorm));
        float macro = radialShape * vertShape * c.density;
        if (macro > maxMacro) maxMacro = macro;
    }

    if (maxMacro <= 0.02f) return 0.0f;

    // Layered 3D FBM erosion for billowing cumulus edges
    float nLow = noise::Fbm3D(adv.x * 0.0016f, adv.y * 0.0020f, adv.z * 0.0016f, 3, 19441101u);
    float nHi  = noise::Value3D(adv.x * 0.0055f, adv.y * 0.0065f, adv.z * 0.0055f, 19441157u);
    float erosion = 0.34f + 0.24f * (1.0f - nLow) + 0.12f * (1.0f - nHi);
    float d = Saturate((maxMacro - erosion * 0.58f) * 2.15f);
    return d;
}

float World::ComputeCloudOpticalDepth(const Vec3& a, const Vec3& b, float timeSec, int steps) const noexcept {
    // Quick vertical slab intersection check against [620, 2160]
    float minY = std::min(a.y, b.y);
    float maxY = std::max(a.y, b.y);
    if (maxY < 620.0f || minY > 2160.0f) return 0.0f;

    float totalDist = (b - a).Length();
    if (totalDist < 1.0f) return 0.0f;
    float stepDist = totalDist / static_cast<float>(steps);

    float opticalDepth = 0.0f;
    // Extinction coefficient sigma_t ~ 0.0085 m^-1 (dense cumulus ~120 m visibility inside core)
    constexpr float kSigmaT = 0.0085f;
    for (int i = 0; i < steps; ++i) {
        float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(steps);
        Vec3 p = Lerp(a, b, t);
        float dens = SampleCloudDensity(p, timeSec);
        if (dens > 0.001f) {
            opticalDepth += dens * kSigmaT * stepDist;
            if (opticalDepth > 8.0f) return 8.0f;
        }
    }
    return opticalDepth;
}

float World::ComputeCloudTransmittance(const Vec3& a, const Vec3& b, float timeSec, int steps) const noexcept {
    float od = ComputeCloudOpticalDepth(a, b, timeSec, steps);
    return std::exp(-od);
}

float World::SampleCloudShadow(const Vec3& worldPos, float timeSec) const noexcept {
    Vec3 sunDir = GetSunDirection();
    if (sunDir.y <= 0.05f) return 1.0f;
    // Project onto mid-cloud altitude (~1100 m) along sun direction
    float t1 = (780.0f  - worldPos.y) / sunDir.y;
    float t2 = (1280.0f - worldPos.y) / sunDir.y;
    if (t2 <= 0.0f) return 1.0f;
    float d1 = SampleCloudDensity(worldPos + sunDir * std::max(0.0f, t1), timeSec);
    float d2 = SampleCloudDensity(worldPos + sunDir * t2, timeSec);
    float d = std::max(d1, d2);
    return Lerp(1.0f, 0.42f, Saturate(d * 1.4f));
}

void World::AddProp(const WorldProp& p) {
    m_props.push_back(p);
    if (p.hasCollision) {
        m_solidProps.push_back(p);
    }
}

void World::BuildProps(Rng64& rng) {
    auto PlaceGround = [&](PropKind kind, float east, float north, float yawDeg,
                           const Vec3& scale, const Vec3& halfBox, bool collide,
                           const Vec3& tint = {1.0f, 1.0f, 1.0f}, uint32_t variant = 0,
                           float yOffset = 0.0f) {
        float wx = east;
        float wz = -north;
        float wy = GetTerrainHeight(wx, wz) + yOffset;
        WorldProp p;
        p.kind = kind;
        p.position = {wx, wy, wz};
        p.yawRad = yawDeg * kDegToRad;
        p.scale = scale;
        p.colorTint = tint;
        p.hasCollision = collide;
        p.variant = variant;
        // Conservative rotated AABB for collision
        float c = std::fabs(std::cos(p.yawRad));
        float s = std::fabs(std::sin(p.yawRad));
        float rx = halfBox.x * c + halfBox.z * s;
        float rz = halfBox.x * s + halfBox.z * c;
        p.worldBounds.minPt = {wx - rx, wy, wz - rz};
        p.worldBounds.maxPt = {wx + rx, wy + halfBox.y * 2.0f, wz + rz};
        AddProp(p);
    };

    auto PlaceSea = [&](PropKind kind, float east, float north, float yawDeg,
                        const Vec3& scale, const Vec3& halfBox, bool collide,
                        const Vec3& tint = {1.0f, 1.0f, 1.0f}, uint32_t variant = 0,
                        float yLevel = 0.0f) {
        float wx = east;
        float wz = -north;
        WorldProp p;
        p.kind = kind;
        p.position = {wx, yLevel, wz};
        p.yawRad = yawDeg * kDegToRad;
        p.scale = scale;
        p.colorTint = tint;
        p.hasCollision = collide;
        p.variant = variant;
        float c = std::fabs(std::cos(p.yawRad));
        float s = std::fabs(std::sin(p.yawRad));
        float rx = halfBox.x * c + halfBox.z * s;
        float rz = halfBox.x * s + halfBox.z * c;
        p.worldBounds.minPt = {wx - rx, yLevel - 1.0f, wz - rz};
        p.worldBounds.maxPt = {wx + rx, yLevel + halfBox.y * 2.0f, wz + rz};
        AddProp(p);
    };

    // ------------------------------------------------------------------------
    // 1. HOME AIRFIELD (West of strip: 3 hangars, tower, drums, trucks, fence)
    //    Visible on the left in the first playable frame from (0, -690, 18)!
    // ------------------------------------------------------------------------
    // Three curved-roof arched hangars facing east toward the runway
    PlaceGround(PropKind::Hangar, -155.0f, -340.0f, 90.0f, {32.0f, 11.5f, 38.0f}, {19.0f, 5.8f, 16.0f}, true, {0.82f, 0.84f, 0.85f}, 0);
    PlaceGround(PropKind::Hangar, -155.0f, -180.0f, 90.0f, {32.0f, 11.5f, 38.0f}, {19.0f, 5.8f, 16.0f}, true, {0.78f, 0.81f, 0.82f}, 1);
    PlaceGround(PropKind::Hangar, -155.0f,  -20.0f, 90.0f, {32.0f, 11.5f, 38.0f}, {19.0f, 5.8f, 16.0f}, true, {0.85f, 0.84f, 0.80f}, 2);

    // Control tower clearly visible to the left of the runway!
    PlaceGround(PropKind::ControlTower, -92.0f, -430.0f, 90.0f, {9.0f, 17.5f, 9.0f}, {4.8f, 8.8f, 4.8f}, true, {0.92f, 0.90f, 0.86f}, 0);

    // Fuel drum clusters near apron & hangars
    PlaceGround(PropKind::FuelDrumCluster, -112.0f, -460.0f,  15.0f, {1.0f, 1.0f, 1.0f}, {2.2f, 0.7f, 2.2f}, false);
    PlaceGround(PropKind::FuelDrumCluster, -118.0f, -260.0f,  60.0f, {1.0f, 1.0f, 1.0f}, {2.2f, 0.7f, 2.2f}, false);
    PlaceGround(PropKind::FuelDrumCluster, -110.0f,  -95.0f, 110.0f, {1.0f, 1.0f, 1.0f}, {2.2f, 0.7f, 2.2f}, false);
    PlaceGround(PropKind::FuelDrumCluster, -118.0f,   80.0f,  35.0f, {1.0f, 1.0f, 1.0f}, {2.2f, 0.7f, 2.2f}, false);

    // Parked service vehicles (fuel bowser & utility trucks on apron)
    PlaceGround(PropKind::ServiceTruck, -86.0f, -310.0f,  25.0f, {1.0f, 1.0f, 1.0f}, {1.6f, 1.4f, 3.6f}, true, {0.36f, 0.42f, 0.30f}, 0);
    PlaceGround(PropKind::ServiceTruck, -94.0f, -225.0f, 165.0f, {1.0f, 1.0f, 1.0f}, {1.6f, 1.4f, 3.6f}, true, {0.72f, 0.62f, 0.22f}, 1);
    PlaceGround(PropKind::ServiceTruck, -84.0f,  -60.0f,  75.0f, {1.0f, 1.0f, 1.0f}, {1.6f, 1.4f, 3.6f}, true, {0.34f, 0.40f, 0.32f}, 0);
    PlaceGround(PropKind::ServiceTruck, -102.0f, 130.0f, 110.0f, {1.0f, 1.0f, 1.0f}, {1.6f, 1.4f, 3.6f}, true, {0.42f, 0.45f, 0.48f}, 1);

    // Perimeter fencing along west side of airfield
    for (int n = -660; n <= 440; n += 28) {
        PlaceGround(PropKind::FenceSegment, -215.0f, static_cast<float>(n), 0.0f, {1.0f, 1.0f, 28.0f}, {0.3f, 1.2f, 14.0f}, false);
    }

    // Windsock EAST of the runway (clearly visible from start at (0, -690, 18)!)
    PlaceGround(PropKind::WindsockPole, 46.0f, -545.0f, 0.0f, {1.0f, 1.0f, 1.0f}, {0.5f, 4.5f, 0.5f}, false);

    // ------------------------------------------------------------------------
    // 2. EAST HEAD: White lighthouse with two red bands + Keeper's house at (1150, 1450, 62)
    // ------------------------------------------------------------------------
    PlaceGround(PropKind::Lighthouse,   1150.0f, 1450.0f,   0.0f, {1.0f, 1.0f, 1.0f}, {4.5f, 16.0f, 4.5f}, true);
    PlaceGround(PropKind::KeepersHouse, 1118.0f, 1412.0f, 140.0f, {1.0f, 1.0f, 1.0f}, {6.5f, 3.5f, 4.5f}, true, {0.93f, 0.91f, 0.87f});

    // Coastal boulders along East Head cliffs
    for (int i = 0; i < 24; ++i) {
        float ang = rng.Range(-0.9f, 1.8f);
        float rad = rng.Range(140.0f, 380.0f);
        float e = 1150.0f + std::cos(ang) * rad;
        float n = 1450.0f + std::sin(ang) * rad;
        float h = GetTerrainHeight(e, -n);
        if (h > -1.5f && h < 28.0f) {
            float sc = rng.Range(3.5f, 9.5f);
            PlaceGround(PropKind::RockBoulder, e, n, rng.Range(0.0f, 360.0f), {sc, sc * 0.65f, sc * 0.85f}, {sc * 0.5f, sc * 0.35f, sc * 0.5f}, false, {0.52f, 0.50f, 0.47f});
        }
    }

    // ------------------------------------------------------------------------
    // 3. HARBOR (-1500, 2600, 0): Breakwaters, piers, warehouses, cranes, boats, cargo ship
    // ------------------------------------------------------------------------
    // Two stone breakwaters guarding the harbor mouth
    PlaceSea(PropKind::BreakwaterWall, -1080.0f, 2240.0f,  28.0f, {18.0f, 6.5f, 290.0f}, {9.0f, 3.2f, 145.0f}, true, {0.58f, 0.56f, 0.52f}, 0, -1.0f);
    PlaceSea(PropKind::BreakwaterWall, -1140.0f, 3020.0f, -38.0f, {18.0f, 6.5f, 260.0f}, {9.0f, 3.2f, 130.0f}, true, {0.56f, 0.54f, 0.50f}, 1, -1.0f);

    // Three piers extending east from the western quay into the harbor basin
    PlaceSea(PropKind::Pier, -1680.0f, 2400.0f, 90.0f, {16.0f, 4.2f, 160.0f}, {8.0f, 2.2f, 80.0f}, true, {0.62f, 0.60f, 0.56f}, 0, -0.5f);
    PlaceSea(PropKind::Pier, -1660.0f, 2600.0f, 90.0f, {22.0f, 4.4f, 195.0f}, {11.0f, 2.2f, 98.0f}, true, {0.60f, 0.58f, 0.55f}, 1, -0.5f);
    PlaceSea(PropKind::Pier, -1685.0f, 2790.0f, 90.0f, {15.0f, 4.2f, 145.0f}, {7.5f, 2.2f, 72.0f}, true, {0.62f, 0.59f, 0.55f}, 0, -0.5f);

    // Waterfront warehouses along the quay
    PlaceGround(PropKind::Warehouse, -1845.0f, 2360.0f, 0.0f, {22.0f, 11.0f, 52.0f}, {11.0f, 5.5f, 26.0f}, true, {0.56f, 0.42f, 0.36f}, 0);
    PlaceGround(PropKind::Warehouse, -1845.0f, 2540.0f, 0.0f, {24.0f, 12.0f, 60.0f}, {12.0f, 6.0f, 30.0f}, true, {0.48f, 0.52f, 0.55f}, 1);
    PlaceGround(PropKind::Warehouse, -1845.0f, 2730.0f, 0.0f, {22.0f, 11.0f, 52.0f}, {11.0f, 5.5f, 26.0f}, true, {0.58f, 0.54f, 0.48f}, 2);

    // Harbor gantry cranes along main piers
    PlaceSea(PropKind::HarborCrane, -1640.0f, 2612.0f, 180.0f, {1.0f, 1.0f, 1.0f}, {5.0f, 14.0f, 5.0f}, true, {0.65f, 0.36f, 0.24f}, 0, 3.6f);
    PlaceSea(PropKind::HarborCrane, -1690.0f, 2612.0f, 160.0f, {1.0f, 1.0f, 1.0f}, {5.0f, 14.0f, 5.0f}, true, {0.62f, 0.44f, 0.22f}, 1, 3.6f);
    PlaceSea(PropKind::HarborCrane, -1660.0f, 2408.0f,  20.0f, {1.0f, 1.0f, 1.0f}, {5.0f, 14.0f, 5.0f}, true, {0.52f, 0.55f, 0.58f}, 0, 3.6f);

    // One large moored cargo ship (~112 m long) beside the central pier — scenery only, stays intact
    PlaceSea(PropKind::CargoShip, -1635.0f, 2572.0f, 90.0f, {1.0f, 1.0f, 1.0f}, {10.0f, 13.0f, 56.0f}, true, {1.0f, 1.0f, 1.0f}, 0, 0.0f);

    // Moored fishing boats in the sheltered basin
    PlaceSea(PropKind::FishingBoat, -1480.0f, 2440.0f,  42.0f, {1.0f, 1.0f, 1.0f}, {3.0f, 2.5f, 8.5f}, false, {0.86f, 0.85f, 0.82f}, 0, 0.0f);
    PlaceSea(PropKind::FishingBoat, -1430.0f, 2720.0f, 118.0f, {1.0f, 1.0f, 1.0f}, {3.0f, 2.5f, 8.5f}, false, {0.32f, 0.44f, 0.56f}, 1, 0.0f);
    PlaceSea(PropKind::FishingBoat, -1550.0f, 2840.0f,  85.0f, {1.0f, 1.0f, 1.0f}, {3.0f, 2.5f, 8.5f}, false, {0.72f, 0.34f, 0.28f}, 2, 0.0f);
    PlaceSea(PropKind::FishingBoat, -1340.0f, 2560.0f, 210.0f, {1.0f, 1.0f, 1.0f}, {3.0f, 2.5f, 8.5f}, false, {0.82f, 0.78f, 0.68f}, 0, 0.0f);
    PlaceSea(PropKind::FishingBoat, -1495.0f, 2320.0f, 320.0f, {1.0f, 1.0f, 1.0f}, {3.0f, 2.5f, 8.5f}, false, {0.42f, 0.50f, 0.44f}, 1, 0.0f);

    // ------------------------------------------------------------------------
    // 4. NORTH ISLAND: Village, stone walls, church steeple in the western valley
    // ------------------------------------------------------------------------
    PlaceGround(PropKind::ChurchSteeple, -530.0f, 6145.0f, 15.0f, {1.0f, 1.0f, 1.0f}, {6.5f, 12.0f, 10.0f}, true, {0.88f, 0.85f, 0.78f});
    for (int i = 0; i < 28; ++i) {
        float ang = rng.Range(0.0f, kTwoPi);
        float rad = rng.Range(35.0f, 260.0f);
        float e = -540.0f + std::cos(ang) * rad;
        float n = 6120.0f + std::sin(ang) * rad;
        if (GetRoadMask(e, -n) > 0.25f) continue;
        float h = GetTerrainHeight(e, -n);
        Vec3 norm = GetTerrainNormal(e, -n);
        if (h > 8.0f && norm.y > 0.88f) {
            float sx = rng.Range(0.85f, 1.35f);
            float sz = rng.Range(0.85f, 1.35f);
            Vec3 houseTint = (i % 3 == 0) ? Vec3{0.88f, 0.84f, 0.76f} :
                             (i % 3 == 1) ? Vec3{0.82f, 0.78f, 0.72f} : Vec3{0.76f, 0.74f, 0.68f};
            PlaceGround(PropKind::VillageHouse, e, n, rng.Range(0.0f, 360.0f),
                        {sx, rng.Range(0.9f, 1.25f), sz}, {5.0f * sx, 3.8f, 4.0f * sz}, true, houseTint, static_cast<uint32_t>(i % 3));
        }
    }

    // Stone field boundary walls across North Island western valley
    for (int i = 0; i < 36; ++i) {
        float e = rng.Range(-1050.0f, 120.0f);
        float n = rng.Range(5550.0f, 6950.0f);
        if (GetRoadMask(e, -n) > 0.2f) continue;
        float h = GetTerrainHeight(e, -n);
        Vec3 norm = GetTerrainNormal(e, -n);
        if (h > 10.0f && h < 95.0f && norm.y > 0.90f) {
            float yaw = (i % 2 == 0) ? rng.Range(-15.0f, 15.0f) : rng.Range(75.0f, 105.0f);
            PlaceGround(PropKind::StoneWall, e, n, yaw, {1.2f, 1.3f, rng.Range(24.0f, 54.0f)}, {0.8f, 0.7f, 18.0f}, false, {0.62f, 0.60f, 0.56f});
        }
    }

    // ------------------------------------------------------------------------
    // 5. VEGETATION: Tree line east of airfield + forest patches across islands
    //    Keep takeoff corridor completely clear!
    // ------------------------------------------------------------------------
    // Tree line east of Home Airfield runway (keep sightline from runway toward East Head lighthouse clear!)
    for (int i = 0; i < 140; ++i) {
        float e = rng.Range(135.0f, 420.0f);
        float n = rng.Range(-760.0f, 680.0f);
        // Leave coastal viewing corridor open toward East Head lighthouse at (1150, 1450)
        if (n > 80.0f && e > 160.0f && e < 380.0f) continue;
        if (GetRoadMask(e, -n) > 0.15f) continue;
        float h = GetTerrainHeight(e, -n);
        if (h > 8.0f && GetTerrainNormal(e, -n).y > 0.80f) {
            float s = rng.Range(0.85f, 1.55f);
            PropKind k = (rng.NextFloat01() < 0.62f) ? PropKind::TreePine : PropKind::TreeBroadleaf;
            Vec3 tint{rng.Range(0.78f, 1.12f), rng.Range(0.85f, 1.15f), rng.Range(0.75f, 1.05f)};
            PlaceGround(k, e, n, rng.Range(0.0f, 360.0f), {s, s * rng.Range(0.9f, 1.25f), s}, {2.5f * s, 6.0f * s, 2.5f * s}, false, tint);
        }
    }

    // Home Island scattered coastal woods (south, west hills, harbor peninsula — away from runway/apron)
    for (int i = 0; i < 240; ++i) {
        float e = rng.Range(-2200.0f, 1050.0f);
        float n = rng.Range(-1550.0f, 3150.0f);
        // Keep runway, apron, and takeoff corridor clear
        if (e > -260.0f && e < 135.0f && n > -950.0f && n < 1200.0f) continue;
        // Keep harbor quay clear
        if (e > -2000.0f && e < -1600.0f && n > 2200.0f && n < 2920.0f) continue;
        if (GetRoadMask(e, -n) > 0.15f) continue;
        float h = GetTerrainHeight(e, -n);
        if (h > 8.0f && h < 140.0f && GetTerrainNormal(e, -n).y > 0.78f) {
            float cluster = noise::Fbm2D(e * 0.0025f, -n * 0.0025f, 3, 19441201u);
            if (cluster < 0.44f) continue;
            float s = rng.Range(0.9f, 1.75f);
            PropKind k = (rng.NextFloat01() < 0.58f) ? PropKind::TreePine : PropKind::TreeBroadleaf;
            Vec3 tint{rng.Range(0.76f, 1.12f), rng.Range(0.84f, 1.14f), rng.Range(0.74f, 1.05f)};
            PlaceGround(k, e, n, rng.Range(0.0f, 360.0f), {s, s * rng.Range(0.95f, 1.3f), s}, {2.8f * s, 6.5f * s, 2.8f * s}, false, tint);
        }
    }

    // North Island forest patches (flanks of 420 m ridge + hills around valley)
    for (int i = 0; i < 420; ++i) {
        float e = rng.Range(-1650.0f, 2250.0f);
        float n = rng.Range(4900.0f, 7700.0f);
        if (GetRoadMask(e, -n) > 0.15f) continue;
        // Keep village center open
        float dVil = std::sqrt((e + 540.0f) * (e + 540.0f) + (n - 6120.0f) * (n - 6120.0f));
        if (dVil < 240.0f) continue;
        float h = GetTerrainHeight(e, -n);
        if (h > 12.0f && h < 245.0f && GetTerrainNormal(e, -n).y > 0.74f) {
            float cluster = noise::Fbm2D(e * 0.0020f + 5.7f, -n * 0.0020f - 2.3f, 3, 19441237u);
            if (cluster < 0.47f) continue;
            float s = rng.Range(1.05f, 2.1f);
            PropKind k = (h > 90.0f || rng.NextFloat01() < 0.65f) ? PropKind::TreePine : PropKind::TreeBroadleaf;
            Vec3 tint{rng.Range(0.74f, 1.10f), rng.Range(0.82f, 1.14f), rng.Range(0.72f, 1.04f)};
            PlaceGround(k, e, n, rng.Range(0.0f, 360.0f), {s, s * rng.Range(0.95f, 1.35f), s}, {3.0f * s, 7.0f * s, 3.0f * s}, false, tint);
        }
    }
}

} // namespace bw
