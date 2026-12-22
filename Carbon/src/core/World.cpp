#include "core/World.h"
#include "core/Noise.h"
#include "core/Random.h"

namespace bw {

World::World() {
    Initialize();
}

Vec3 World::GetSunDirection() {
    return DirectionFromAzimuthElevationDeg(kSunAzimuthDeg, kSunElevationDeg);
}

Vec3 World::GetWindVelocityWorld() {
    // 3 m/s from the north means air moves toward south (+Z in right-handed (east, alt, -north)).
    return {0.0f, 0.0f, kWindSpeedFromNorth};
}

static float DistToSegment2D(Vec2 p, Vec2 a, Vec2 b, float* outT = nullptr) {
    Vec2 ab = b - a;
    float lenSq = ab.LengthSq();
    float t = lenSq > 1e-6f ? Clamp((p - a).Dot(ab) / lenSq, 0.0f, 1.0f) : 0.0f;
    if (outT) *outT = t;
    return (p - (a + ab * t)).Length();
}

float World::GetTerrainHeightGeo(float east, float north) const {
    // Deep ocean floor baseline
    float h = -28.0f;

    // Low-frequency shoreline perturbation
    float coastWarp1 = noise::Fbm2D(east * 0.00055f, north * 0.00055f, 3, 2.05f, 0.5f, kFixedWorldSeed + 11u);
    float coastWarp2 = noise::Fbm2D(east * 0.0016f + 13.7f, north * 0.0016f - 7.3f, 3, 2.05f, 0.5f, kFixedWorldSeed + 29u);

    // ---------------------------------------------------------
    // 1. HOME ISLAND & EAST HEAD
    // Runway at (0,0) alt 18m; north shore crosses east=0 at north = 1150m!
    // ---------------------------------------------------------
    {
        // Distance inside Home Island (anisotropic rounded shape centered around (0, -150))
        // Calibrated so at east=0, north=1150 -> h == 0.0m exactly!
        float dx = east / 1380.0f;
        float dy = (north + 125.0f) / 1275.0f; // At east=0, north=1150 -> dy = 1275/1275 = 1.0!
        // Mute shoreline noise right near (east=0, north=1150) so north shore crosses axis at 1150m reliably
        float axisMute = SmoothStep(60.0f, 380.0f, std::fabs(east) + std::fabs(north - 1150.0f) * 0.5f);
        float rHome = std::sqrt(dx * dx + dy * dy) + axisMute * (coastWarp1 * 0.12f + coastWarp2 * 0.045f);

        float homeBase = -26.0f + 50.0f * SmoothStep(1.38f, 0.68f, rHome);
        // Gentle western hills behind hangars (east < -380)
        float westHillMask = SmoothStep(-320.0f, -850.0f, east) * SmoothStep(1.05f, 0.45f, rHome);
        float westHills = westHillMask * (26.0f + 22.0f * (0.5f + 0.5f * noise::Fbm2D(east * 0.0018f, north * 0.0018f, 4, 2.03f, 0.5f, kFixedWorldSeed + 41u)));
        float homeH = homeBase + westHills;

        // East Head rocky peninsula extending from (420, 450) to (1150, 1450) peaking at 62m
        float tSeg = 0.0f;
        float dNeck = DistToSegment2D({east, north}, {420.0f, 420.0f}, {1150.0f, 1450.0f}, &tSeg);
        float neckWidth = Lerp(460.0f, 330.0f, tSeg) + coastWarp2 * 55.0f;
        float neckMask = SmoothStep(neckWidth + 220.0f, neckWidth * 0.45f, dNeck);
        float neckTargetH = Lerp(22.0f, 56.0f, SmoothStep(0.0f, 1.0f, tSeg));

        // East Head summit plateau at (1150, 1450) -> 62.0 m
        float dHead = (Vec2{east - 1150.0f, north - 1450.0f}).Length() + coastWarp2 * 24.0f;
        float headCliff = -22.0f + 84.0f * SmoothStep(390.0f, 145.0f, dHead); // Steep rocky cliffs!
        float headFlat = SmoothStep(135.0f, 55.0f, (Vec2{east - 1150.0f, north - 1450.0f}).Length());
        headCliff = Lerp(headCliff, 62.0f, headFlat);

        float eastHeadH = std::max(-26.0f + (neckTargetH + 26.0f) * neckMask, headCliff);
        h = std::max(h, std::max(homeH, eastHeadH));

        // Graded flat airfield plateau around runway & west apron at exact 18.0 m
        float dxAir = std::max(0.0f, std::max(-265.0f - east, east - 145.0f));
        float dyAir = std::max(0.0f, std::fabs(north) - 865.0f);
        float dAirfield = std::sqrt(dxAir * dxAir + dyAir * dyAir);
        // North takeoff ramp slopes smoothly from 18m at north=865 down to 0m at north=1150!
        float flattenWeight = SmoothStep(240.0f, 0.0f, dAirfield);
        if (north > 865.0f && std::fabs(east) < 280.0f) {
            // Preserve exact north=1150 shoreline crossing
            float shoreT = Saturate((north - 865.0f) / (1150.0f - 865.0f));
            float rampH = Lerp(18.0f, 0.0f, shoreT * shoreT * (3.0f - 2.0f * shoreT));
            float corridorMask = SmoothStep(280.0f, 90.0f, std::fabs(east)) * SmoothStep(1260.0f, 1140.0f, north);
            if (north > 1150.0f) {
                rampH = -18.0f * SmoothStep(1150.0f, 1320.0f, north);
                corridorMask = SmoothStep(260.0f, 80.0f, std::fabs(east)) * SmoothStep(1350.0f, 1150.0f, north);
            }
            h = Lerp(h, rampH, corridorMask);
            flattenWeight *= SmoothStep(910.0f, 855.0f, north);
        }
        h = Lerp(h, kRunwayAltitude, flattenWeight);
    }

    // ---------------------------------------------------------
    // 2. HARBOR COVE & BREAKWATERS near (-1500, 2600, 0)
    // ---------------------------------------------------------
    {
        // Western harbor island/headland backing the harbor basin
        Vec2 p{east, north};
        float dHarborLand = (Vec2{(east + 2150.0f) / 720.0f, (north - 2600.0f) / 1050.0f}).Length()
                            + coastWarp1 * 0.11f + coastWarp2 * 0.05f;
        float harborHills = -25.0f + 110.0f * SmoothStep(1.32f, 0.50f, dHarborLand);
        harborHills += SmoothStep(1.0f, 0.35f, dHarborLand) * 38.0f *
                       (0.5f + 0.5f * noise::Fbm2D(east * 0.002f, north * 0.002f, 4, 2.05f, 0.5f, kFixedWorldSeed + 73u));

        // Carve sheltered deep harbor water basin centered at (-1450, 2600) so ships have deep water
        float dBasin = (Vec2{(east + 1420.0f) / 270.0f, (north - 2600.0f) / 290.0f}).Length();
        float basinCarve = SmoothStep(1.18f, 0.65f, dBasin);
        harborHills = Lerp(harborHills, -14.0f, basinCarve);

        // Flat concrete harbor quay along west edge of basin with smooth natural hillside slope behind warehouses
        float dxQuay = std::max(0.0f, std::max(-1830.0f - east, east - (-1685.0f)));
        float dyQuay = std::max(0.0f, std::fabs(north - 2600.0f) - 295.0f);
        float dQuay = std::sqrt(dxQuay * dxQuay + dyQuay * dyQuay);
        harborHills = Lerp(harborHills, 3.4f, SmoothStep(340.0f, 16.0f, dQuay));

        // Two stone breakwaters guarding the harbor entrance
        float dBwSouth = DistToSegment2D(p, {-1695.0f, 2315.0f}, {-1210.0f, 2465.0f});
        float dBwNorth = DistToSegment2D(p, {-1695.0f, 2885.0f}, {-1210.0f, 2735.0f});
        float dBw = std::min(dBwSouth, dBwNorth);
        if (dBw < 48.0f) {
            float bwH = Lerp(-12.0f, 4.4f, SmoothStep(42.0f, 11.0f, dBw));
            harborHills = std::max(harborHills, bwH);
        }

        h = std::max(h, harborHills);
    }

    // ---------------------------------------------------------
    // 3. NORTH ISLAND centered at (350, 6300, 0)
    // ~4 km E-W, ~3 km N-S, 420 m eastern ridge, broad western valley
    // ---------------------------------------------------------
    {
        float relE = east - 350.0f;
        float relN = north - 6300.0f;
        float angle = std::atan2(relN, relE);
        float radMod = 1.0f
                     + 0.11f * std::sin(angle * 3.0f + 0.7f)
                     - 0.08f * std::cos(angle * 2.0f - 1.1f)
                     + 0.06f * std::sin(angle * 5.0f + 2.2f);
        float rNorth = std::sqrt((relE / (2020.0f * radMod)) * (relE / (2020.0f * radMod)) +
                                 (relN / (1520.0f * radMod)) * (relN / (1520.0f * radMod)))
                       + coastWarp1 * 0.10f + coastWarp2 * 0.045f;

        if (rNorth < 1.48f) {
            float landMask = SmoothStep(1.03f, 0.72f, rNorth);
            float shelfH = -26.0f + 26.0f * SmoothStep(1.38f, 1.00f, rNorth);

            // Broad gentle western & central valley (22m - 75m)
            float valleyNoise = 0.5f + 0.5f * noise::Fbm2D(east * 0.0009f, north * 0.0009f, 4, 2.04f, 0.5f, kFixedWorldSeed + 109u);
            float detailNoise = noise::Fbm2D(east * 0.0035f, north * 0.0035f, 3, 2.1f, 0.48f, kFixedWorldSeed + 137u);
            float valleyH = 18.0f + 46.0f * valleyNoise + 7.0f * detailNoise;

            // Flatten village basin around (-220, 5850) slightly so houses sit cleanly
            float dVillage = (Vec2{east - (-220.0f), north - 5850.0f}).Length();
            valleyH = Lerp(valleyH, 32.0f, SmoothStep(320.0f, 90.0f, dVillage));

            // 420 m Eastern Ridge running along east ~ 1420, north ~ 5650..6950
            float dRidgeSpine = DistToSegment2D({east, north}, {1320.0f, 5680.0f}, {1480.0f, 6920.0f});
            float ridgeEnv = SmoothStep(1150.0f, 90.0f, dRidgeSpine);
            float ridgePeakFocus = SmoothStep(950.0f, 0.0f, (Vec2{(east - 1440.0f) * 1.1f, (north - 6340.0f) * 0.75f}).Length());
            float ridgedDetail = noise::RidgedFbm2D(east * 0.0017f, north * 0.0017f, 4, 2.08f, 0.5f, kFixedWorldSeed + 191u);

            float ridgeH = ridgeEnv * ridgeEnv * (250.0f + 115.0f * ridgedDetail) + ridgePeakFocus * 112.0f;
            float islandAboveSea = (valleyH + ridgeH) * landMask;
            // Calibrate peak so summit around (1440, 6340) reaches ~420 m
            islandAboveSea = std::min(islandAboveSea, 428.0f);

            float northIslandH = (rNorth > 1.00f) ? (shelfH + islandAboveSea) : std::max(0.2f, islandAboveSea);
            if (rNorth >= 0.96f && rNorth <= 1.05f) {
                float beachBlend = SmoothStep(1.04f, 0.96f, rNorth);
                northIslandH = Lerp(shelfH, std::max(0.5f, islandAboveSea), beachBlend);
            }
            h = std::max(h, northIslandH);
        }
    }

    // ---------------------------------------------------------
    // 4. OUTER SCENERY: Distant archipelago islands & mountain silhouettes (14-28 km)
    // ---------------------------------------------------------
    struct OuterIsland {
        float east;
        float north;
        float rx;
        float ry;
        float peak;
        uint32_t seedOffset;
    };
    static constexpr OuterIsland kOuterIslands[] = {
        {-15500.0f,  8500.0f, 4200.0f, 3100.0f, 640.0f, 301u},
        { -9800.0f, 17800.0f, 5100.0f, 3400.0f, 780.0f, 317u},
        {  6500.0f, 21500.0f, 6200.0f, 3800.0f, 920.0f, 331u},
        { 17200.0f, 11800.0f, 4500.0f, 3500.0f, 690.0f, 349u},
        { 18500.0f, -3200.0f, 3800.0f, 2900.0f, 510.0f, 367u},
        {-16800.0f, -6400.0f, 4100.0f, 3200.0f, 560.0f, 383u},
        { -3500.0f,-16500.0f, 4900.0f, 3000.0f, 610.0f, 401u}
    };
    for (const auto& isl : kOuterIslands) {
        float dx = (east - isl.east) / isl.rx;
        float dy = (north - isl.north) / isl.ry;
        float r2 = dx * dx + dy * dy;
        if (r2 < 1.85f) {
            float r = std::sqrt(r2) + coastWarp1 * 0.14f;
            if (r < 1.25f) {
                float m = SmoothStep(1.15f, 0.25f, r);
                float ridge = noise::RidgedFbm2D(east * 0.0007f, north * 0.0007f, 4, 2.06f, 0.5f, kFixedWorldSeed + isl.seedOffset);
                float oh = -24.0f + (24.0f + isl.peak * (0.45f + 0.55f * ridge)) * m * m;
                h = std::max(h, oh);
            }
        }
    }

    return h;
}

Vec3 World::GetTerrainNormalWorld(float worldX, float worldZ, float step) const {
    float hL = GetTerrainHeightWorld(worldX - step, worldZ);
    float hR = GetTerrainHeightWorld(worldX + step, worldZ);
    float hD = GetTerrainHeightWorld(worldX, worldZ - step);
    float hU = GetTerrainHeightWorld(worldX, worldZ + step);
    Vec3 n{hL - hR, 2.0f * step, hD - hU};
    return n.Normalized({0.0f, 1.0f, 0.0f});
}

bool World::IsOnRunway(float worldX, float worldZ, float margin) const {
    float east = worldX;
    float north = -worldZ;
    return std::fabs(east) <= (kRunwayWidth * 0.5f + margin) &&
           std::fabs(north) <= (kRunwayLength * 0.5f + margin);
}

bool World::IsOnPavedAirfield(float worldX, float worldZ) const {
    if (IsOnRunway(worldX, worldZ, 1.0f)) return true;
    float east = worldX;
    float north = -worldZ;
    // West apron: east in [-165, -55], north in [-340, +340]
    if (east >= -165.0f && east <= -55.0f && std::fabs(north) <= 340.0f) return true;
    // Three connecting taxiways between apron (-55) and runway (-22) at north = -280, 0, +280
    if (east >= -58.0f && east <= -20.0f) {
        if (std::fabs(north - (-280.0f)) <= 14.0f) return true;
        if (std::fabs(north - 0.0f) <= 14.0f) return true;
        if (std::fabs(north - 280.0f) <= 14.0f) return true;
    }
    return false;
}

TerrainSample World::SampleTerrainGeo(float east, float north) const {
    TerrainSample s{};
    s.height = GetTerrainHeightGeo(east, north);
    s.normal = GetTerrainNormalWorld(east, -north, 2.5f);

    if (s.height <= 0.0f) {
        s.surface = SurfaceType::Ocean;
        return s;
    }

    if (IsOnRunway(east, -north, 0.0f)) {
        s.surface = SurfaceType::RunwayAsphalt;
        return s;
    }
    if (IsOnPavedAirfield(east, -north)) {
        s.surface = SurfaceType::TaxiwayConcrete;
        return s;
    }

    // Breakwaters & harbor quay
    Vec2 p{east, north};
    float dBw = std::min(
        DistToSegment2D(p, {-1695.0f, 2315.0f}, {-1210.0f, 2465.0f}),
        DistToSegment2D(p, {-1695.0f, 2885.0f}, {-1210.0f, 2735.0f}));
    if (dBw < 28.0f || (east >= -1830.0f && east <= -1680.0f && std::fabs(north - 2600.0f) <= 300.0f)) {
        s.surface = SurfaceType::BreakwaterStone;
        return s;
    }

    // Roads: East Head winding road & North Island valley road
    float dRoadEastHead = std::min(
        DistToSegment2D(p, {15.0f, 190.0f}, {480.0f, 520.0f}),
        std::min(
            DistToSegment2D(p, {480.0f, 520.0f}, {870.0f, 1020.0f}),
            DistToSegment2D(p, {870.0f, 1020.0f}, {1115.0f, 1410.0f})));
    float dRoadNorth = std::min(
        DistToSegment2D(p, {-950.0f, 5700.0f}, {-220.0f, 5850.0f}),
        std::min(
            DistToSegment2D(p, {-220.0f, 5850.0f}, {420.0f, 6150.0f}),
            DistToSegment2D(p, {-220.0f, 5850.0f}, {-120.0f, 6750.0f})));
    float dRoad = std::min(dRoadEastHead, dRoadNorth);
    s.roadMask = SmoothStep(7.5f, 3.8f, dRoad);
    if (s.roadMask > 0.55f) {
        s.surface = SurfaceType::Road;
        return s;
    }

    if (s.normal.y < 0.74f) {
        s.surface = SurfaceType::CliffRock;
        return s;
    }
    if (s.height < 3.2f) {
        s.surface = SurfaceType::SandBeach;
        return s;
    }
    if (s.height > 235.0f) {
        s.surface = SurfaceType::RidgeHeather;
        return s;
    }

    // North Island western valley agricultural fields
    if (north > 5100.0f && north < 7400.0f && east > -1250.0f && east < 650.0f && s.height < 95.0f && s.normal.y > 0.90f) {
        float cell = noise::Value2D(east * 0.0045f, north * 0.0045f, kFixedWorldSeed + 503u);
        s.fieldMask = SmoothStep(0.05f, 0.25f, cell);
        if (s.fieldMask > 0.5f) {
            s.surface = SurfaceType::Field;
            return s;
        }
    }

    s.surface = SurfaceType::Grass;
    return s;
}

float World::GetWaveHeightWorld(float worldX, float worldZ, float timeSec) const {
    // Wind blows toward +Z at 3 m/s -> dominant wave propagation along +Z with cross swells
    float w1 = std::sin(worldZ * 0.095f - timeSec * 1.65f + worldX * 0.022f) * 0.26f;
    float w2 = std::sin(worldZ * 0.21f - timeSec * 2.35f - worldX * 0.085f) * 0.12f;
    float w3 = std::cos(worldX * 0.34f + worldZ * 0.28f - timeSec * 3.10f) * 0.06f;
    return w1 + w2 + w3;
}

float World::SampleCloudDensity(const Vec3& worldPos, float timeSec) const {
    // Cloud altitude band: bases ~680-880 m, tops ~1550-2100 m
    if (worldPos.y < 650.0f || worldPos.y > 2150.0f) return 0.0f;

    // Wind advection: 3 m/s from north -> world +Z
    float advX = worldPos.x;
    float advZ = worldPos.z - kWindSpeedFromNorth * timeSec;

    float east = advX;
    float north = -advZ;

    // Clear opening over the home runway (keeps runway & departure sun crisp)
    float runwayDist = (Vec2{worldPos.x / 950.0f, (-worldPos.z) / 1350.0f}).Length();
    float runwayClear = SmoothStep(0.70f, 1.25f, runwayDist);
    if (runwayClear <= 0.001f) return 0.0f;

    // Two prominent hero cloud banks from specification + scattered 35% archipelago cumulus:
    // Bank 1: West of the channel (east ~ -1350, north ~ 3400)
    float dWestBank = (Vec2{(east - (-1350.0f)) / 1350.0f, (north - 3400.0f) / 1850.0f}).Length();
    float westBankBoost = 0.42f * SmoothStep(1.25f, 0.25f, dWestBank);

    // Bank 2: Over the eastern ridge of North Island (east ~ 1450, north ~ 6350)
    float dEastRidgeBank = (Vec2{(east - 1450.0f) / 1250.0f, (north - 6350.0f) / 1650.0f}).Length();
    float eastBankBoost = 0.45f * SmoothStep(1.25f, 0.25f, dEastRidgeBank);

    // Additional scenic cumulus clusters over distant North Island horizon (visible on runway Frame 0!)
    float dNorthHorizon = (Vec2{(east - 150.0f) / 2200.0f, (north - 6800.0f) / 1800.0f}).Length();
    float northBoost = 0.24f * SmoothStep(1.25f, 0.35f, dNorthHorizon);

    // Macro 2D coverage (~35% global coverage)
    float macro = 0.5f + 0.5f * noise::Fbm2D(advX * 0.00028f, advZ * 0.00028f, 4, 2.05f, 0.52f, kFixedWorldSeed + 701u);
    float coverage = Saturate((macro + westBankBoost + eastBankBoost + northBoost - 0.54f) * 2.25f) * runwayClear;
    if (coverage <= 0.001f) return 0.0f;

    // Variable base (680-860m) and top (1520-2080m) depending on cumulus tower strength
    float baseVariation = noise::Value2D(advX * 0.0007f, advZ * 0.0007f, kFixedWorldSeed + 733u);
    float cloudBase = 750.0f + 85.0f * baseVariation - 60.0f * coverage;
    float cloudTop = 1480.0f + 600.0f * coverage;
    if (worldPos.y <= cloudBase || worldPos.y >= cloudTop) return 0.0f;

    float hFrac = (worldPos.y - cloudBase) / std::max(cloudTop - cloudBase, 1.0f);
    // Cumulus vertical profile: flat-ish bottom ramp, round billowy top
    float bottomRamp = SmoothStep(0.0f, 0.16f, hFrac);
    float topRamp = SmoothStep(1.0f, 0.55f, hFrac);
    float vertProfile = bottomRamp * topRamp;

    // 3D shape + edge erosion
    float billow = 0.5f + 0.5f * noise::Fbm3D(advX * 0.0013f, worldPos.y * 0.0016f, advZ * 0.0013f, 3, 2.1f, 0.5f, kFixedWorldSeed + 757u);
    float detail = 0.5f + 0.5f * noise::Gradient3D(advX * 0.0048f, worldPos.y * 0.0052f, advZ * 0.0048f, kFixedWorldSeed + 787u);

    float rawDensity = coverage * vertProfile * (0.65f * billow + 0.35f * detail);
    float eroded = Saturate((rawDensity - 0.14f) * 2.1f);
    return eroded;
}

float World::ComputeCloudTransmittance(const Vec3& worldP0, const Vec3& worldP1, float timeSec, int steps) const {
    Vec3 delta = worldP1 - worldP0;
    float dist = delta.Length();
    if (dist < 1.0f || steps <= 0) return 1.0f;

    // Quick altitude slab cull [650, 2150]
    if ((worldP0.y < 650.0f && worldP1.y < 650.0f) || (worldP0.y > 2150.0f && worldP1.y > 2150.0f)) {
        return 1.0f;
    }

    float stepLen = dist / static_cast<float>(steps);
    float opticalDepth = 0.0f;
    const float extinctionCoeff = 0.0055f; // Per meter at density = 1

    for (int i = 0; i < steps; ++i) {
        float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(steps);
        Vec3 samplePos = worldP0 + delta * t;
        float d = SampleCloudDensity(samplePos, timeSec);
        opticalDepth += d * stepLen * extinctionCoeff;
        if (opticalDepth > 5.0f) return 0.0f;
    }
    return std::exp(-opticalDepth);
}

bool World::RaycastTerrainAndWater(
    const Vec3& worldP0,
    const Vec3& worldP1,
    Vec3* outHitPos,
    Vec3* outHitNormal,
    bool* outHitWater) const {
    float segLen = (worldP1 - worldP0).Length();
    int steps = std::clamp(static_cast<int>(std::ceil(segLen / 4.0f)), 2, 128);

    float prevT = 0.0f;
    Vec3 prevP = worldP0;
    float prevSurf = GetSurfaceHeightWorld(prevP.x, prevP.z);
    if (prevP.y <= prevSurf) {
        float terrH = GetTerrainHeightWorld(prevP.x, prevP.z);
        bool water = terrH <= 0.0f;
        if (outHitPos) *outHitPos = {prevP.x, prevSurf, prevP.z};
        if (outHitNormal) *outHitNormal = water ? Vec3{0.0f, 1.0f, 0.0f} : GetTerrainNormalWorld(prevP.x, prevP.z);
        if (outHitWater) *outHitWater = water;
        return true;
    }

    for (int i = 1; i <= steps; ++i) {
        float t = static_cast<float>(i) / static_cast<float>(steps);
        Vec3 p = Lerp(worldP0, worldP1, t);
        float surf = GetSurfaceHeightWorld(p.x, p.z);
        if (p.y <= surf) {
            // Binary refine
            float lo = prevT;
            float hi = t;
            for (int iter = 0; iter < 5; ++iter) {
                float mid = 0.5f * (lo + hi);
                Vec3 mp = Lerp(worldP0, worldP1, mid);
                if (mp.y <= GetSurfaceHeightWorld(mp.x, mp.z)) hi = mid;
                else lo = mid;
            }
            Vec3 hp = Lerp(worldP0, worldP1, hi);
            float terrH = GetTerrainHeightWorld(hp.x, hp.z);
            bool water = terrH <= 0.02f;
            hp.y = std::max(0.0f, terrH);
            if (outHitPos) *outHitPos = hp;
            if (outHitNormal) *outHitNormal = water ? Vec3{0.0f, 1.0f, 0.0f} : GetTerrainNormalWorld(hp.x, hp.z);
            if (outHitWater) *outHitWater = water;
            return true;
        }
        prevT = t;
    }
    return false;
}

bool World::RaycastScenery(
    const Vec3& worldP0,
    const Vec3& worldP1,
    SegmentHit* outHit,
    const SceneryObject** outObject) const {
    SegmentHit best{};
    const SceneryObject* bestObj = nullptr;

    Vec3 segMid = (worldP0 + worldP1) * 0.5f;
    float segHalfLen = (worldP1 - worldP0).Length() * 0.5f + 2.0f;

    for (const auto& obj : m_scenery) {
        if (!obj.collidable) continue;
        float objRadius = obj.collider.halfExtents.Length();
        if ((obj.collider.center - segMid).LengthSq() > (segHalfLen + objRadius) * (segHalfLen + objRadius)) {
            continue;
        }
        SegmentHit h = IntersectSegmentLocalBox(
            worldP0, worldP1,
            obj.collider.center,
            obj.collider.orientation,
            {0.0f, 0.0f, 0.0f},
            obj.collider.halfExtents);
        if (h.hit && (!best.hit || h.t < best.t)) {
            best = h;
            bestObj = &obj;
        }
    }

    if (best.hit) {
        if (outHit) *outHit = best;
        if (outObject) *outObject = bestObj;
        return true;
    }
    return false;
}

bool World::HasTerrainLineOfSight(const Vec3& worldP0, const Vec3& worldP1) const {
    Vec3 hitPos;
    if (RaycastTerrainAndWater(worldP0, worldP1, &hitPos, nullptr, nullptr)) {
        return false;
    }
    return true;
}

void World::Initialize() {
    m_scenery.clear();
    m_trees.clear();
    PopulateScenery();
    PopulateTrees();
}

void World::PopulateScenery() {
    auto addObj = [&](SceneryKind kind, float east, float north, float headingDeg, Vec3 halfExtents, bool collidable = true, float forcedBaseAlt = -9999.0f) {
        float baseAlt = (forcedBaseAlt > -9000.0f) ? forcedBaseAlt : std::max(0.0f, GetTerrainHeightGeo(east, north));
        SceneryObject o{};
        o.kind = kind;
        o.position = GeoToWorld(east, north, baseAlt);
        o.orientation = Quat::FromHeadingPitchRollDeg(headingDeg, 0.0f, 0.0f);
        o.scale = {1.0f, 1.0f, 1.0f};
        o.collidable = collidable;
        o.collider.center = o.position + Vec3{0.0f, halfExtents.y, 0.0f};
        o.collider.halfExtents = halfExtents;
        o.collider.orientation = o.orientation;
        m_scenery.push_back(o);
    };

    // --- Home Airfield West Side: 3 Curved-roof Hangars, Control Tower, Fuel Drums, Service Vehicles, Perimeter Fencing ---
    addObj(SceneryKind::Hangar, -115.0f, -240.0f, 90.0f, {19.0f, 7.2f, 15.0f});
    addObj(SceneryKind::Hangar, -115.0f,  -95.0f, 90.0f, {19.0f, 7.2f, 15.0f});
    addObj(SceneryKind::Hangar, -115.0f,   50.0f, 90.0f, {19.0f, 7.2f, 15.0f});

    // Control tower clearly visible on left during northbound takeoff!
    addObj(SceneryKind::ControlTower, -92.0f, 210.0f, 90.0f, {5.5f, 11.5f, 5.5f});

    // Fuel drum clusters & service trucks on west apron
    addObj(SceneryKind::FuelDrumCluster, -82.0f, -310.0f, 15.0f, {3.0f, 1.1f, 2.5f});
    addObj(SceneryKind::FuelDrumCluster, -82.0f,  155.0f, 40.0f, {3.0f, 1.1f, 2.5f});
    addObj(SceneryKind::ServiceTruck, -76.0f, -165.0f, 35.0f, {2.8f, 1.6f, 1.4f});
    addObj(SceneryKind::ServiceTruck, -74.0f,  -20.0f, 110.0f, {2.8f, 1.6f, 1.4f});
    addObj(SceneryKind::ServiceTruck, -78.0f,  255.0f, 165.0f, {2.8f, 1.6f, 1.4f});

    // Perimeter fencing west of apron
    for (int i = -6; i <= 6; ++i) {
        addObj(SceneryKind::PerimeterFence, -182.0f, static_cast<float>(i) * 95.0f, 0.0f, {0.4f, 1.3f, 47.0f}, false);
    }

    // --- Home Airfield East Side: Animated Windsock beside the strip (visible on Frame 0!) ---
    addObj(SceneryKind::WindsockMast, 42.0f, -520.0f, 0.0f, {0.6f, 4.5f, 0.6f}, false);

    // --- East Head: White Lighthouse with two red bands + Keeper's House at (1150, 1450, 62) ---
    addObj(SceneryKind::Lighthouse, 1150.0f, 1450.0f, 0.0f, {4.5f, 14.0f, 4.5f});
    addObj(SceneryKind::KeeperHouse, 1112.0f, 1412.0f, 32.0f, {6.5f, 3.8f, 4.8f});

    // --- Harbor near (-1500, 2600, 0): Piers, Warehouses, Cranes, Fishing Boats, 1 Large Moored Cargo Ship ---
    addObj(SceneryKind::Pier, -1635.0f, 2450.0f, 90.0f, {6.0f, 2.2f, 52.0f}, true, 0.0f);
    addObj(SceneryKind::Pier, -1635.0f, 2600.0f, 90.0f, {7.0f, 2.2f, 58.0f}, true, 0.0f);
    addObj(SceneryKind::Pier, -1635.0f, 2750.0f, 90.0f, {6.0f, 2.2f, 52.0f}, true, 0.0f);

    addObj(SceneryKind::Warehouse, -1740.0f, 2420.0f, 0.0f, {14.0f, 6.0f, 26.0f});
    addObj(SceneryKind::Warehouse, -1740.0f, 2560.0f, 0.0f, {14.0f, 6.0f, 28.0f});
    addObj(SceneryKind::Warehouse, -1740.0f, 2710.0f, 0.0f, {14.0f, 6.0f, 26.0f});

    addObj(SceneryKind::HarborCrane, -1700.0f, 2510.0f, 90.0f, {4.5f, 15.0f, 4.5f});
    addObj(SceneryKind::HarborCrane, -1700.0f, 2665.0f, 75.0f, {4.5f, 15.0f, 4.5f});

    // Fishing boats inside harbor
    addObj(SceneryKind::FishingBoat, -1560.0f, 2475.0f,  82.0f, {2.8f, 2.4f, 7.5f}, true, 0.0f);
    addObj(SceneryKind::FishingBoat, -1555.0f, 2725.0f, 102.0f, {2.8f, 2.4f, 7.5f}, true, 0.0f);
    addObj(SceneryKind::FishingBoat, -1490.0f, 2410.0f,  25.0f, {2.8f, 2.4f, 7.5f}, true, 0.0f);
    addObj(SceneryKind::FishingBoat, -1360.0f, 2685.0f, 210.0f, {2.8f, 2.4f, 7.5f}, true, 0.0f);

    // One large moored cargo ship (intact indestructible scenery!)
    addObj(SceneryKind::CargoShip, -1425.0f, 2595.0f, 14.0f, {9.2f, 11.5f, 59.0f}, true, 0.0f);

    // --- North Island Village & Stone Walls ---
    const float vx = -220.0f;
    const float vn = 5850.0f;
    addObj(SceneryKind::VillageHall,  vx,          vn + 18.0f,  12.0f, {8.5f, 6.5f, 12.0f});
    addObj(SceneryKind::VillageHouse, vx - 55.0f,  vn - 20.0f,  85.0f, {5.5f, 3.8f, 7.0f});
    addObj(SceneryKind::VillageHouse, vx + 58.0f,  vn - 14.0f, 265.0f, {5.5f, 3.8f, 7.0f});
    addObj(SceneryKind::VillageHouse, vx - 42.0f,  vn + 68.0f, 110.0f, {5.5f, 3.8f, 7.0f});
    addObj(SceneryKind::VillageHouse, vx + 48.0f,  vn + 72.0f, 240.0f, {5.5f, 3.8f, 7.0f});
    addObj(SceneryKind::VillageHouse, vx - 95.0f,  vn + 25.0f,  45.0f, {5.5f, 3.8f, 7.0f});
    addObj(SceneryKind::VillageHouse, vx + 102.0f, vn + 30.0f, 195.0f, {5.5f, 3.8f, 7.0f});
    addObj(SceneryKind::VillageHouse, vx - 15.0f,  vn - 72.0f,   5.0f, {5.5f, 3.8f, 7.0f});

    // Stone walls bordering North Island valley fields
    addObj(SceneryKind::StoneWall, -520.0f, 5620.0f, 12.0f,  {0.6f, 0.9f, 65.0f}, false);
    addObj(SceneryKind::StoneWall, -440.0f, 6080.0f, 98.0f,  {0.6f, 0.9f, 75.0f}, false);
    addObj(SceneryKind::StoneWall,   90.0f, 5740.0f, 84.0f,  {0.6f, 0.9f, 70.0f}, false);
    addObj(SceneryKind::StoneWall,  180.0f, 6280.0f,  6.0f,  {0.6f, 0.9f, 80.0f}, false);
    addObj(SceneryKind::StoneWall, -680.0f, 6360.0f, 22.0f,  {0.6f, 0.9f, 70.0f}, false);
}

void World::PopulateTrees() {
    Rng rng(kFixedWorldSeed, 101u);

    auto tryPlaceTree = [&](float east, float north, float minScale, float maxScale) {
        // Keep takeoff & approach corridor completely clear!
        if (std::fabs(east) < 125.0f && north > -1150.0f && north < 1350.0f) return;
        // Keep west apron clear
        if (east > -210.0f && east <= 125.0f && std::fabs(north) < 880.0f) return;

        TerrainSample ts = SampleTerrainGeo(east, north);
        if (ts.height < 5.5f || ts.height > 250.0f) return;
        if (ts.normal.y < 0.84f) return;
        if (ts.surface != SurfaceType::Grass && ts.surface != SurfaceType::Field) return;
        if (ts.roadMask > 0.15f) return;

        // Avoid buildings
        Vec3 wp = GeoToWorld(east, north, ts.height);
        for (const auto& obj : m_scenery) {
            float r = obj.collider.halfExtents.Length() + 8.0f;
            if ((Vec2{wp.x - obj.position.x, wp.z - obj.position.z}).LengthSq() < r * r) return;
        }

        TreeInstance t{};
        t.position = wp;
        t.scale = rng.Range(minScale, maxScale);
        t.rotationY = rng.Range(0.0f, kTwoPi);
        t.colorTint = rng.Range(0.0f, 1.0f);
        m_trees.push_back(t);
    };

    // 1. East tree line parallel to runway (east 145..520, north -750..+720) - visible from runway!
    for (int i = 0; i < 240; ++i) {
        float east = rng.Range(145.0f, 560.0f);
        float north = rng.Range(-780.0f, 760.0f);
        tryPlaceTree(east, north, 0.85f, 1.35f);
    }

    // 2. Home island western hills & south woods
    for (int i = 0; i < 320; ++i) {
        float east = rng.Range(-1150.0f, 850.0f);
        float north = rng.Range(-1250.0f, 950.0f);
        float patch = noise::Value2D(east * 0.004f, north * 0.004f, kFixedWorldSeed + 811u);
        if (patch > -0.1f) {
            tryPlaceTree(east, north, 0.85f, 1.45f);
        }
    }

    // 3. Harbor hills forest patches
    for (int i = 0; i < 180; ++i) {
        float east = rng.Range(-2550.0f, -1820.0f);
        float north = rng.Range(1800.0f, 3400.0f);
        tryPlaceTree(east, north, 0.85f, 1.40f);
    }

    // 4. North Island forest patches (dense clusters on lower ridge slopes & valley edges)
    for (int i = 0; i < 950; ++i) {
        float east = rng.Range(-1550.0f, 2150.0f);
        float north = rng.Range(4900.0f, 7700.0f);
        float patch = noise::Fbm2D(east * 0.0022f, north * 0.0022f, 3, 2.05f, 0.5f, kFixedWorldSeed + 829u);
        if (patch > 0.06f) {
            tryPlaceTree(east, north, 0.90f, 1.55f);
        }
    }
}

} // namespace bw
