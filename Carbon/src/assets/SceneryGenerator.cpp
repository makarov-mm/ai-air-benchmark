#include "assets/ProceduralAssets.h"
#include "core/Noise.h"

namespace bw {

namespace {

void BuildTerrainMesh(const World& world, MeshData& outTerrain) {
    outTerrain.Clear();

    // Two seamless nested terrain grids:
    // 1. High-resolution inner archipelago mesh covering [-4500, +4500] East, [-3200, +10200] North (Home Island, East Head, Harbor, Channel, North Island!)
    // 2. Outer archipelago horizon mesh covering [-26000, +26000] East, [-24000, +28000] North (distant islands & mountain silhouettes!)
    auto appendHeightGrid = [&](float eMin, float eMax, float nMin, float nMax, int nx, int nz, bool skipInnerHole,
                                float holeEMin, float holeEMax, float holeNMin, float holeNMax) {
        uint32_t baseVert = static_cast<uint32_t>(outTerrain.vertices.size());
        int stride = nx + 1;

        for (int iz = 0; iz <= nz; ++iz) {
            float tz = static_cast<float>(iz) / static_cast<float>(nz);
            float north = Lerp(nMin, nMax, tz);
            for (int ix = 0; ix <= nx; ++ix) {
                float tx = static_cast<float>(ix) / static_cast<float>(nx);
                float east = Lerp(eMin, eMax, tx);

                TerrainSample ts = world.SampleTerrainGeo(east, north);
                float micro = noise::Fbm2D(east * 0.035f, north * 0.035f, 2, 2.1f, 0.5f, kFixedWorldSeed + 611u);
                float macro = noise::Fbm2D(east * 0.004f, north * 0.004f, 3, 2.0f, 0.5f, kFixedWorldSeed + 631u);

                Vec3 col{0.18f, 0.28f, 0.11f};
                float rough = 0.85f;
                switch (ts.surface) {
                    case SurfaceType::Ocean:
                        // Seabed visible through shallow turquoise water!
                        col = Lerp(Vec3{0.05f, 0.12f, 0.14f}, Vec3{0.44f, 0.40f, 0.28f}, SmoothStep(-12.0f, -0.5f, ts.height));
                        rough = 0.90f;
                        break;
                    case SurfaceType::RunwayAsphalt:
                    case SurfaceType::TaxiwayConcrete:
                        col = Vec3{0.25f, 0.26f, 0.24f};
                        rough = 0.82f;
                        break;
                    case SurfaceType::SandBeach:
                        col = Vec3{0.56f, 0.49f, 0.35f} * (0.94f + 0.10f * micro);
                        rough = 0.80f;
                        break;
                    case SurfaceType::CliffRock:
                        col = Vec3{0.29f, 0.27f, 0.25f} * (0.86f + 0.22f * micro);
                        rough = 0.86f;
                        break;
                    case SurfaceType::BreakwaterStone:
                        col = Vec3{0.34f, 0.34f, 0.33f} * (0.88f + 0.18f * micro);
                        rough = 0.84f;
                        break;
                    case SurfaceType::Road:
                        col = Vec3{0.32f, 0.28f, 0.22f} * (0.92f + 0.12f * micro);
                        rough = 0.82f;
                        break;
                    case SurfaceType::Field: {
                        // Patchwork golden oat & rich pasture fields in North Island western valley!
                        float cropType = SmoothStep(-0.15f, 0.15f, macro);
                        col = Lerp(Vec3{0.21f, 0.31f, 0.11f}, Vec3{0.39f, 0.34f, 0.15f}, cropType) * (0.92f + 0.14f * micro);
                        rough = 0.86f;
                        break;
                    }
                    case SurfaceType::RidgeHeather:
                        col = Lerp(Vec3{0.20f, 0.24f, 0.13f}, Vec3{0.31f, 0.28f, 0.25f}, SmoothStep(235.0f, 390.0f, ts.height)) * (0.90f + 0.18f * micro);
                        rough = 0.88f;
                        break;
                    case SurfaceType::Grass:
                    default:
                        col = Lerp(Vec3{0.15f, 0.26f, 0.09f}, Vec3{0.23f, 0.32f, 0.12f}, 0.5f + 0.5f * macro) * (0.92f + 0.14f * micro);
                        rough = 0.86f;
                        break;
                }

                // Slightly depress terrain directly beneath paved runway overlay (-0.06m) so runway never Z-fights!
                float finalH = ts.height;
                if (world.IsOnPavedAirfield(east, -north)) {
                    finalH = World::kRunwayAltitude - 0.06f;
                }

                MeshVertex mv{};
                mv.pos = GeoToWorld(east, north, finalH);
                mv.normal = ts.normal;
                mv.uv = {east * 0.02f, north * 0.02f};
                mv.color = {col.x, col.y, col.z, 1.0f};
                mv.pbr = {0.0f, rough, 0.0f, 1.0f}; // pbr.z = 0 -> terrain procedural detail shader path!
                outTerrain.vertices.push_back(mv);
            }
        }

        for (int iz = 0; iz < nz; ++iz) {
            float n0 = Lerp(nMin, nMax, static_cast<float>(iz) / static_cast<float>(nz));
            float n1 = Lerp(nMin, nMax, static_cast<float>(iz + 1) / static_cast<float>(nz));
            for (int ix = 0; ix < nx; ++ix) {
                float e0 = Lerp(eMin, eMax, static_cast<float>(ix) / static_cast<float>(nx));
                float e1 = Lerp(eMin, eMax, static_cast<float>(ix + 1) / static_cast<float>(nx));

                if (skipInnerHole &&
                    e0 >= holeEMin && e1 <= holeEMax &&
                    n0 >= holeNMin && n1 <= holeNMax) {
                    continue;
                }

                uint32_t a = baseVert + static_cast<uint32_t>(iz * stride + ix);
                uint32_t b = a + 1;
                uint32_t c = baseVert + static_cast<uint32_t>((iz + 1) * stride + ix + 1);
                uint32_t d = c - 1;

                // Skip deep seabed quads well below sea level to save GPU fillrate!
                if (outTerrain.vertices[a].pos.y < -16.0f &&
                    outTerrain.vertices[b].pos.y < -16.0f &&
                    outTerrain.vertices[c].pos.y < -16.0f &&
                    outTerrain.vertices[d].pos.y < -16.0f) {
                    continue;
                }

                outTerrain.indices.push_back(a);
                outTerrain.indices.push_back(b);
                outTerrain.indices.push_back(c);
                outTerrain.indices.push_back(a);
                outTerrain.indices.push_back(c);
                outTerrain.indices.push_back(d);
            }
        }
    };

    // High-resolution inner archipelago grid (~22m spacing)
    appendHeightGrid(-4500.0f, 4500.0f, -3200.0f, 10200.0f, 360, 520, false, 0, 0, 0, 0);
    // Outer distant islands & mountain silhouettes grid
    appendHeightGrid(-25000.0f, 25000.0f, -22000.0f, 27000.0f, 220, 220,
                     true, -4300.0f, 4300.0f, -3000.0f, 10000.0f);

    outTerrain.FinalizeBoundsAndTangents();
}

void BuildRunwayAndApronMesh(MeshData& outRunway) {
    outRunway.Clear();

    // 1. Main 44 m x 1,600 m Asphalt Runway at exact altitude 18.00 m, mapped directly to Atlas Quadrant 3!
    // Quadrant 3 UVs: u in [0.50, 1.00] across east [-22, +22], v in [0.50, 1.00] along north [-800, +800]
    const int rwySegZ = 64;
    const int rwySegX = 4;
    uint32_t base = 0;
    for (int iz = 0; iz <= rwySegZ; ++iz) {
        float fz = static_cast<float>(iz) / static_cast<float>(rwySegZ);
        float north = Lerp(-800.0f, 800.0f, fz);
        for (int ix = 0; ix <= rwySegX; ++ix) {
            float fx = static_cast<float>(ix) / static_cast<float>(rwySegX);
            float east = Lerp(-22.0f, 22.0f, fx);
            MeshVertex mv{};
            mv.pos = GeoToWorld(east, north, World::kRunwayAltitude);
            mv.normal = {0.0f, 1.0f, 0.0f};
            mv.uv = {0.50f + 0.50f * fx, 0.50f + 0.50f * fz};
            mv.color = {1.0f, 1.0f, 1.0f, 1.0f};
            mv.pbr = {0.02f, 0.78f, 1.0f, 1.0f}; // Sample Quadrant 3 runway markings & tire streaks!
            outRunway.vertices.push_back(mv);
        }
    }
    int stride = rwySegX + 1;
    for (int iz = 0; iz < rwySegZ; ++iz) {
        for (int ix = 0; ix < rwySegX; ++ix) {
            uint32_t a = base + static_cast<uint32_t>(iz * stride + ix);
            uint32_t b = a + 1;
            uint32_t c = base + static_cast<uint32_t>((iz + 1) * stride + ix + 1);
            uint32_t d = c - 1;
            outRunway.indices.push_back(a);
            outRunway.indices.push_back(b);
            outRunway.indices.push_back(c);
            outRunway.indices.push_back(a);
            outRunway.indices.push_back(c);
            outRunway.indices.push_back(d);
        }
    }

    // 2. Concrete West Apron & Three Connecting Taxiways (at 17.98 m so runway edge cleanly overlaps taxiway throat)
    Vec4 concreteCol{0.34f, 0.34f, 0.32f, 1.0f};
    Vec4 concretePbr{0.02f, 0.80f, 0.0f, 1.0f};
    geom::AppendBox(outRunway, GeoToWorld(-112.0f, 0.0f, 17.93f), {56.0f, 0.05f, 340.0f}, concreteCol, concretePbr);
    for (float taxiNorth : {-280.0f, 0.0f, 280.0f}) {
        geom::AppendBox(outRunway, GeoToWorld(-39.0f, taxiNorth, 17.93f), {18.0f, 0.05f, 13.5f}, concreteCol, concretePbr);
    }

    // Drainage ditches east of strip
    geom::AppendBox(outRunway, GeoToWorld(58.0f, 0.0f, 17.80f), {1.6f, 0.05f, 760.0f}, {0.10f, 0.14f, 0.08f, 1.0f}, {0.0f, 0.9f, 0.0f, 0.6f});

    outRunway.FinalizeBoundsAndTangents();
}

void BuildOceanRadialMesh(MeshData& outOcean) {
    outOcean.Clear();

    // Concentric radial ocean grid centered in horizontal XZ under the camera in ocean.vert,
    // spanning from r=0 out to 62,000 m horizon with dense near-field wave rings and smooth horizon!
    const int radialRings = 140;
    const int angularSlices = 144;

    MeshVertex centerV{};
    centerV.pos = {0.0f, 0.0f, 0.0f};
    centerV.normal = {0.0f, 1.0f, 0.0f};
    outOcean.vertices.push_back(centerV);

    for (int r = 1; r <= radialRings; ++r) {
        float t = static_cast<float>(r) / static_cast<float>(radialRings);
        // Nonlinear power curve: sub-meter detail near aircraft, 62 km horizon at outer ring!
        float radius = 62000.0f * std::pow(t, 3.65f);
        for (int a = 0; a <= angularSlices; ++a) {
            float ang = (static_cast<float>(a) / static_cast<float>(angularSlices)) * kTwoPi;
            MeshVertex mv{};
            mv.pos = {std::cos(ang) * radius, 0.0f, std::sin(ang) * radius};
            mv.normal = {0.0f, 1.0f, 0.0f};
            mv.uv = {t, static_cast<float>(a) / static_cast<float>(angularSlices)};
            outOcean.vertices.push_back(mv);
        }
    }

    int stride = angularSlices + 1;
    // Inner fan
    for (int a = 0; a < angularSlices; ++a) {
        outOcean.indices.push_back(0);
        outOcean.indices.push_back(1 + static_cast<uint32_t>(a + 1));
        outOcean.indices.push_back(1 + static_cast<uint32_t>(a));
    }
    // Outer rings
    for (int r = 1; r < radialRings; ++r) {
        uint32_t ring0 = 1 + static_cast<uint32_t>((r - 1) * stride);
        uint32_t ring1 = 1 + static_cast<uint32_t>(r * stride);
        for (int a = 0; a < angularSlices; ++a) {
            uint32_t i0 = ring0 + static_cast<uint32_t>(a);
            uint32_t i1 = i0 + 1;
            uint32_t i2 = ring1 + static_cast<uint32_t>(a + 1);
            uint32_t i3 = i2 - 1;
            outOcean.indices.push_back(i0);
            outOcean.indices.push_back(i1);
            outOcean.indices.push_back(i2);
            outOcean.indices.push_back(i0);
            outOcean.indices.push_back(i2);
            outOcean.indices.push_back(i3);
        }
    }
    outOcean.FinalizeBoundsAndTangents();
}

} // namespace

void GenerateWorldAndSceneryMeshes(const World& world, AllProceduralAssets& outAssets) {
    BuildTerrainMesh(world, outAssets.terrainMesh);
    BuildRunwayAndApronMesh(outAssets.runwayOverlayMesh);
    BuildOceanRadialMesh(outAssets.oceanGridMesh);

    // Debris & weapon meshes
    outAssets.debrisCowlingPanel.Clear();
    geom::AppendCylinder(outAssets.debrisCowlingPanel, {0.0f, 0.0f, -0.45f}, {0.0f, 0.0f, 0.45f}, 0.55f, 0.58f, 10,
                         {0.35f, 0.37f, 0.36f, 1.0f}, {0.65f, 0.38f, 0.0f, 1.0f}, false, false);
    outAssets.debrisCowlingPanel.FinalizeBoundsAndTangents();

    outAssets.debrisPropBlade.Clear();
    geom::AppendBox(outAssets.debrisPropBlade, {0.0f, 0.0f, 0.0f}, {0.11f, 0.68f, 0.02f},
                    {0.10f, 0.10f, 0.11f, 1.0f}, {0.35f, 0.35f, 0.0f, 1.0f});
    outAssets.debrisPropBlade.FinalizeBoundsAndTangents();

    outAssets.debrisEngineBlock.Clear();
    geom::AppendCylinder(outAssets.debrisEngineBlock, {0.0f, 0.0f, -0.65f}, {0.0f, 0.0f, 0.65f}, 0.46f, 0.44f, 12,
                         {0.14f, 0.14f, 0.15f, 1.0f}, {0.75f, 0.55f, 0.0f, 0.7f});
    geom::AppendBox(outAssets.debrisEngineBlock, {0.0f, 0.15f, 0.0f}, {0.38f, 0.42f, 0.55f},
                    {0.18f, 0.17f, 0.16f, 1.0f}, {0.7f, 0.6f, 0.0f, 0.7f});
    outAssets.debrisEngineBlock.FinalizeBoundsAndTangents();

    outAssets.debrisMetalShard.Clear();
    geom::AppendBox(outAssets.debrisMetalShard, {0.0f, 0.0f, 0.0f}, {0.35f, 0.025f, 0.42f},
                    {0.48f, 0.50f, 0.52f, 1.0f}, {0.75f, 0.35f, 0.0f, 1.0f});
    outAssets.debrisMetalShard.FinalizeBoundsAndTangents();

    outAssets.activeRocketMesh = outAssets.aircraft[0].rocketBody;

    outAssets.tracerBoltMesh.Clear();
    geom::AppendCylinder(outAssets.tracerBoltMesh, {0.0f, 0.0f, -2.6f}, {0.0f, 0.0f, 2.6f}, 0.025f, 0.055f, 6,
                         {3.4f, 2.1f, 0.65f, 1.0f}, {0.0f, 0.1f, 0.0f, 1.0f});
    outAssets.tracerBoltMesh.FinalizeBoundsAndTangents();

    // ---------------------------------------------------------
    // Scenery Meshes (16 distinct architectural / maritime models!)
    // ---------------------------------------------------------
    auto& sm = outAssets.sceneryMeshes;
    for (auto& m : sm) m.Clear();

    const Vec4 mattePbr{0.05f, 0.75f, 0.0f, 1.0f};
    const Vec4 metalPbr{0.65f, 0.42f, 0.0f, 1.0f};

    // 0. Curved-roof Hangar (38m x 14m x 30m)
    {
        MeshData& h = sm[static_cast<size_t>(SceneryKind::Hangar)];
        geom::AppendBox(h, {0.0f, 4.2f, 0.0f}, {18.5f, 4.2f, 14.5f}, {0.30f, 0.33f, 0.29f, 1.0f}, mattePbr);
        // Curved barrel-vault corrugated metal roof
        const int roofSegs = 12;
        for (int i = 0; i < roofSegs; ++i) {
            float a0 = (static_cast<float>(i) / static_cast<float>(roofSegs)) * kPi;
            float a1 = (static_cast<float>(i + 1) / static_cast<float>(roofSegs)) * kPi;
            float x0 = -std::cos(a0) * 18.8f, y0 = 8.2f + std::sin(a0) * 5.8f;
            float x1 = -std::cos(a1) * 18.8f, y1 = 8.2f + std::sin(a1) * 5.8f;
            Vec3 mid{(x0 + x1) * 0.5f, (y0 + y1) * 0.5f, 0.0f};
            float segW = std::hypot(x1 - x0, y1 - y0) * 0.52f;
            float ang = std::atan2(y1 - y0, x1 - x0);
            geom::AppendBox(h, mid, {segW, 0.18f, 14.8f}, {0.22f, 0.26f, 0.24f, 1.0f}, metalPbr,
                            Quat::FromAxisAngle({0, 0, 1}, ang));
        }
        // Large sliding hangar doors facing apron (-Z local forward)
        geom::AppendBox(h, {-5.5f, 4.0f, -14.6f}, {5.2f, 3.9f, 0.15f}, {0.16f, 0.18f, 0.17f, 1.0f}, metalPbr);
        geom::AppendBox(h, { 5.5f, 4.0f, -14.6f}, {5.2f, 3.9f, 0.15f}, {0.16f, 0.18f, 0.17f, 1.0f}, metalPbr);
        h.FinalizeBoundsAndTangents();
    }

    // 1. Control Tower (with concrete base, observation balcony, slanted dark glass cab & roof beacon)
    {
        MeshData& ct = sm[static_cast<size_t>(SceneryKind::ControlTower)];
        geom::AppendBox(ct, {0.0f, 7.5f, 0.0f}, {3.8f, 7.5f, 3.8f}, {0.56f, 0.54f, 0.50f, 1.0f}, mattePbr);
        geom::AppendBox(ct, {0.0f, 15.2f, 0.0f}, {5.2f, 0.35f, 5.2f}, {0.35f, 0.35f, 0.35f, 1.0f}, mattePbr); // Balcony
        geom::AppendCylinder(ct, {0.0f, 15.5f, 0.0f}, {0.0f, 19.2f, 0.0f}, 4.1f, 4.6f, 8, {0.12f, 0.22f, 0.28f, 1.0f}, {0.2f, 0.12f, 0.0f, 1.0f}); // Glass cab
        geom::AppendBox(ct, {0.0f, 19.4f, 0.0f}, {4.9f, 0.28f, 4.9f}, {0.68f, 0.18f, 0.12f, 1.0f}, mattePbr); // Roof
        geom::AppendCylinder(ct, {0.0f, 19.6f, 0.0f}, {0.0f, 23.2f, 0.0f}, 0.12f, 0.05f, 6, {0.7f, 0.7f, 0.7f, 1.0f}, metalPbr);
        ct.FinalizeBoundsAndTangents();
    }

    // 2. Fuel Drum Cluster
    {
        MeshData& fd = sm[static_cast<size_t>(SceneryKind::FuelDrumCluster)];
        const Vec2 offsets[7] = {{-1.4f,-0.8f}, {-0.4f,-0.9f}, {0.7f,-0.8f}, {-1.1f,0.4f}, {0.0f,0.5f}, {1.1f,0.3f}, {-0.3f,1.4f}};
        for (int i = 0; i < 7; ++i) {
            Vec4 col = (i % 3 == 0) ? Vec4{0.62f, 0.16f, 0.10f, 1.0f} : Vec4{0.20f, 0.26f, 0.18f, 1.0f};
            geom::AppendCylinder(fd, {offsets[i].x, 0.0f, offsets[i].y}, {offsets[i].x, 1.15f, offsets[i].y}, 0.36f, 0.36f, 10, col, metalPbr);
        }
        fd.FinalizeBoundsAndTangents();
    }

    // 3. Service Truck (fuel bowser / utility truck)
    {
        MeshData& tr = sm[static_cast<size_t>(SceneryKind::ServiceTruck)];
        Vec4 olive{0.20f, 0.25f, 0.16f, 1.0f};
        geom::AppendBox(tr, {0.0f, 0.75f, 0.0f}, {1.15f, 0.32f, 2.75f}, {0.15f, 0.15f, 0.15f, 1.0f}, mattePbr);
        geom::AppendBox(tr, {0.0f, 1.45f, -1.65f}, {1.05f, 0.65f, 0.85f}, olive, mattePbr); // Cab
        geom::AppendCylinder(tr, {0.0f, 1.55f, -0.55f}, {0.0f, 1.55f, 2.55f}, 0.92f, 0.92f, 12, {0.65f, 0.48f, 0.10f, 1.0f}, metalPbr); // Yellow fuel tank!
        for (float wx : {-1.1f, 1.1f}) {
            for (float wz : {-1.8f, 1.7f}) {
                geom::AppendCylinder(tr, {wx - 0.12f, 0.46f, wz}, {wx + 0.12f, 0.46f, wz}, 0.46f, 0.46f, 10, {0.08f, 0.08f, 0.08f, 1.0f}, mattePbr);
            }
        }
        tr.FinalizeBoundsAndTangents();
    }

    // 4. Perimeter Fence
    {
        MeshData& fn = sm[static_cast<size_t>(SceneryKind::PerimeterFence)];
        for (int p = -4; p <= 4; ++p) {
            geom::AppendBox(fn, {0.0f, 1.15f, p * 11.5f}, {0.08f, 1.15f, 0.08f}, {0.38f, 0.38f, 0.38f, 1.0f}, metalPbr);
        }
        geom::AppendBox(fn, {0.0f, 2.10f, 0.0f}, {0.04f, 0.05f, 46.5f}, {0.42f, 0.42f, 0.42f, 1.0f}, metalPbr);
        geom::AppendBox(fn, {0.0f, 1.15f, 0.0f}, {0.04f, 0.05f, 46.5f}, {0.42f, 0.42f, 0.42f, 1.0f}, metalPbr);
        fn.FinalizeBoundsAndTangents();
    }

    // 5. Windsock Mast + Separate Wind-Animated Windsock Cone!
    {
        MeshData& pole = sm[static_cast<size_t>(SceneryKind::WindsockMast)];
        geom::AppendCylinder(pole, {0.0f, 0.0f, 0.0f}, {0.0f, 8.2f, 0.0f}, 0.11f, 0.07f, 10, {0.82f, 0.82f, 0.82f, 1.0f}, metalPbr);
        pole.FinalizeBoundsAndTangents();
        outAssets.windsockPoleMesh = pole;

        // Animated orange-and-white banded windsock extending along +Z (southward with the 3 m/s north wind!)
        outAssets.windsockConeMesh.Clear();
        const int bands = 5;
        for (int b = 0; b < bands; ++b) {
            float t0 = static_cast<float>(b) / static_cast<float>(bands);
            float t1 = static_cast<float>(b + 1) / static_cast<float>(bands);
            Vec4 col = (b % 2 == 0) ? Vec4{0.92f, 0.32f, 0.05f, 1.0f} : Vec4{0.92f, 0.92f, 0.90f, 1.0f};
            // Droop slightly under 3 m/s gentle breeze (uv.y stores t along sock for live flutter in pbr.vert!)
            Vec3 p0{0.0f, 8.0f - 0.55f * t0 * t0, 0.15f + 3.4f * t0};
            Vec3 p1{0.0f, 8.0f - 0.55f * t1 * t1, 0.15f + 3.4f * t1};
            uint32_t startV = static_cast<uint32_t>(outAssets.windsockConeMesh.vertices.size());
            geom::AppendCylinder(outAssets.windsockConeMesh, p0, p1, Lerp(0.46f, 0.18f, t0), Lerp(0.46f, 0.18f, t1),
                                 12, col, {0.0f, 0.82f, 3.0f, 1.0f}, false, false); // pbr.z == 3.0 flags live windsock flutter!
            for (size_t vi = startV; vi < outAssets.windsockConeMesh.vertices.size(); ++vi) {
                float zFrac = Saturate((outAssets.windsockConeMesh.vertices[vi].pos.z - 0.15f) / 3.4f);
                outAssets.windsockConeMesh.vertices[vi].uv.y = zFrac;
            }
        }
        outAssets.windsockConeMesh.FinalizeBoundsAndTangents();
    }

    // 6. East Head Lighthouse — White tower with TWO RED BANDS, gallery, glowing lantern & red dome!
    {
        MeshData& lh = sm[static_cast<size_t>(SceneryKind::Lighthouse)];
        Vec4 whitePaint{0.92f, 0.91f, 0.88f, 1.0f};
        Vec4 redBand{0.76f, 0.09f, 0.07f, 1.0f};
        // Stone foundation + 5 stacked tapered sections (White - Red - White - Red - White = TWO red bands!)
        geom::AppendCylinder(lh, {0.0f, -2.0f, 0.0f}, {0.0f, 2.2f, 0.0f}, 4.4f, 4.0f, 18, {0.35f, 0.34f, 0.32f, 1.0f}, mattePbr);
        const float yLevels[6] = {2.2f, 6.4f, 10.2f, 14.2f, 18.0f, 22.0f};
        for (int s = 0; s < 5; ++s) {
            float r0 = Lerp(3.7f, 2.35f, static_cast<float>(s) / 5.0f);
            float r1 = Lerp(3.7f, 2.35f, static_cast<float>(s + 1) / 5.0f);
            Vec4 col = (s == 1 || s == 3) ? redBand : whitePaint;
            geom::AppendCylinder(lh, {0.0f, yLevels[s], 0.0f}, {0.0f, yLevels[s + 1], 0.0f}, r0, r1, 20, col, {0.05f, 0.55f, 0.0f, 1.0f}, false, false);
        }
        // Gallery balcony + glowing lantern glass + red cupola dome
        geom::AppendCylinder(lh, {0.0f, 22.0f, 0.0f}, {0.0f, 22.6f, 0.0f}, 2.95f, 2.95f, 20, {0.16f, 0.16f, 0.18f, 1.0f}, metalPbr);
        geom::AppendCylinder(lh, {0.0f, 22.6f, 0.0f}, {0.0f, 25.4f, 0.0f}, 1.95f, 1.95f, 16, {2.4f, 2.0f, 1.2f, 1.0f}, {0.1f, 0.15f, 0.0f, 1.0f});
        geom::AppendCylinder(lh, {0.0f, 25.4f, 0.0f}, {0.0f, 27.6f, 0.0f}, 2.15f, 0.10f, 16, redBand, metalPbr);
        lh.FinalizeBoundsAndTangents();
    }

    // 7. Keeper's House & 13. Village House & 14. Village Hall
    auto buildGabledBuilding = [&](MeshData& dst, float hx, float hy, float hz, const Vec4& wallCol, const Vec4& roofCol) {
        geom::AppendBox(dst, {0.0f, hy - 0.5f, 0.0f}, {hx, hy + 0.5f, hz}, wallCol, mattePbr);
        // Pitched gable roof panels
        float roofPitch = 0.52f;
        float panelW = hx / std::cos(roofPitch) + 0.4f;
        float roofY = hy * 2.0f - 0.5f + std::tan(roofPitch) * hx * 0.48f;
        geom::AppendBox(dst, {-hx * 0.50f, roofY, 0.0f}, {panelW * 0.52f, 0.16f, hz + 0.4f}, roofCol, mattePbr, Quat::FromAxisAngle({0,0,1},  roofPitch));
        geom::AppendBox(dst, { hx * 0.50f, roofY, 0.0f}, {panelW * 0.52f, 0.16f, hz + 0.4f}, roofCol, mattePbr, Quat::FromAxisAngle({0,0,1}, -roofPitch));
        // Chimney
        geom::AppendBox(dst, {hx * 0.45f, roofY + 1.1f, hz * 0.4f}, {0.38f, 1.1f, 0.38f}, {0.38f, 0.22f, 0.18f, 1.0f}, mattePbr);
    };

    buildGabledBuilding(sm[static_cast<size_t>(SceneryKind::KeeperHouse)], 5.8f, 2.6f, 4.2f, {0.86f, 0.84f, 0.80f, 1.0f}, {0.62f, 0.16f, 0.12f, 1.0f});
    sm[static_cast<size_t>(SceneryKind::KeeperHouse)].FinalizeBoundsAndTangents();

    buildGabledBuilding(sm[static_cast<size_t>(SceneryKind::VillageHouse)], 5.0f, 2.5f, 6.4f, {0.78f, 0.74f, 0.66f, 1.0f}, {0.48f, 0.20f, 0.14f, 1.0f});
    sm[static_cast<size_t>(SceneryKind::VillageHouse)].FinalizeBoundsAndTangents();

    buildGabledBuilding(sm[static_cast<size_t>(SceneryKind::VillageHall)], 7.8f, 3.8f, 11.2f, {0.74f, 0.72f, 0.67f, 1.0f}, {0.24f, 0.27f, 0.30f, 1.0f});
    // Small bell/clock spire on village hall
    geom::AppendBox(sm[static_cast<size_t>(SceneryKind::VillageHall)], {0.0f, 10.5f, -7.5f}, {1.6f, 3.5f, 1.6f}, {0.72f, 0.70f, 0.65f, 1.0f}, mattePbr);
    geom::AppendCylinder(sm[static_cast<size_t>(SceneryKind::VillageHall)], {0.0f, 14.0f, -7.5f}, {0.0f, 18.2f, -7.5f}, 1.8f, 0.08f, 4, {0.22f, 0.25f, 0.28f, 1.0f}, mattePbr);
    sm[static_cast<size_t>(SceneryKind::VillageHall)].FinalizeBoundsAndTangents();

    // 8. Harbor Pier
    {
        MeshData& pier = sm[static_cast<size_t>(SceneryKind::Pier)];
        geom::AppendBox(pier, {0.0f, 2.8f, 0.0f}, {5.8f, 0.45f, 52.0f}, {0.36f, 0.31f, 0.25f, 1.0f}, mattePbr);
        for (int z = -48; z <= 48; z += 12) {
            geom::AppendCylinder(pier, {-4.8f, -4.0f, static_cast<float>(z)}, {-4.8f, 3.4f, static_cast<float>(z)}, 0.32f, 0.32f, 8, {0.24f, 0.20f, 0.16f, 1.0f}, mattePbr);
            geom::AppendCylinder(pier, { 4.8f, -4.0f, static_cast<float>(z)}, { 4.8f, 3.4f, static_cast<float>(z)}, 0.32f, 0.32f, 8, {0.24f, 0.20f, 0.16f, 1.0f}, mattePbr);
        }
        pier.FinalizeBoundsAndTangents();
    }

    // 9. Harbor Warehouse
    buildGabledBuilding(sm[static_cast<size_t>(SceneryKind::Warehouse)], 13.5f, 4.4f, 25.5f, {0.42f, 0.24f, 0.19f, 1.0f}, {0.25f, 0.27f, 0.28f, 1.0f});
    sm[static_cast<size_t>(SceneryKind::Warehouse)].FinalizeBoundsAndTangents();

    // 10. Harbor Crane
    {
        MeshData& cr = sm[static_cast<size_t>(SceneryKind::HarborCrane)];
        Vec4 rustYellow{0.58f, 0.38f, 0.10f, 1.0f};
        for (float lx : {-2.6f, 2.6f}) {
            for (float lz : {-2.6f, 2.6f}) {
                geom::AppendCylinder(cr, {lx, 0.0f, lz}, {lx * 0.45f, 11.0f, lz * 0.45f}, 0.28f, 0.22f, 6, rustYellow, metalPbr);
            }
        }
        geom::AppendBox(cr, {0.0f, 12.8f, 0.5f}, {1.9f, 1.8f, 2.4f}, rustYellow, metalPbr); // Cab
        geom::AppendCylinder(cr, {0.0f, 13.6f, -0.5f}, {0.0f, 25.5f, -15.0f}, 0.36f, 0.20f, 8, rustYellow, metalPbr); // Jib boom
        geom::AppendCylinder(cr, {0.0f, 25.2f, -14.8f}, {0.0f, 8.0f, -14.8f}, 0.05f, 0.05f, 5, {0.15f, 0.15f, 0.15f, 1.0f}, metalPbr); // Cable
        cr.FinalizeBoundsAndTangents();
    }

    // 11. Fishing Boat
    {
        MeshData& fb = sm[static_cast<size_t>(SceneryKind::FishingBoat)];
        geom::AppendBox(fb, {0.0f, 0.45f, 0.5f}, {2.2f, 0.95f, 5.2f}, {0.16f, 0.28f, 0.38f, 1.0f}, mattePbr);
        geom::AppendCylinder(fb, {0.0f, 0.5f, -4.6f}, {0.0f, 1.1f, -7.2f}, 2.1f, 0.15f, 6, {0.16f, 0.28f, 0.38f, 1.0f}, mattePbr); // Bow
        geom::AppendBox(fb, {0.0f, 2.1f, -0.8f}, {1.45f, 0.95f, 1.8f}, {0.86f, 0.85f, 0.82f, 1.0f}, mattePbr); // Wheelhouse
        geom::AppendCylinder(fb, {0.0f, 1.4f, -3.2f}, {0.0f, 6.2f, -3.2f}, 0.12f, 0.06f, 6, {0.42f, 0.30f, 0.18f, 1.0f}, mattePbr);
        fb.FinalizeBoundsAndTangents();
    }

    // 12. Large Moored 118 m Cargo Ship (indestructible harbor centerpiece!)
    {
        MeshData& ship = sm[static_cast<size_t>(SceneryKind::CargoShip)];
        Vec4 hullDark{0.11f, 0.13f, 0.16f, 1.0f};
        Vec4 waterlineRed{0.46f, 0.11f, 0.09f, 1.0f};
        Vec4 deckGray{0.28f, 0.30f, 0.31f, 1.0f};
        Vec4 superWhite{0.84f, 0.83f, 0.80f, 1.0f};

        // Main hull, red boot-topping waterline, flared bow & cruiser stern
        geom::AppendBox(ship, {0.0f, 0.3f, 2.0f}, {8.6f, 1.1f, 44.0f}, waterlineRed, mattePbr);
        geom::AppendBox(ship, {0.0f, 3.6f, 2.0f}, {8.5f, 2.4f, 43.5f}, hullDark, {0.15f, 0.62f, 0.0f, 1.0f});
        geom::AppendBox(ship, {0.0f, 6.05f, 2.0f}, {8.3f, 0.15f, 43.0f}, deckGray, mattePbr);
        // Pointed bow (-Z) & rounded stern (+Z)
        geom::AppendCylinder(ship, {0.0f, 3.4f, -41.0f}, {0.0f, 5.2f, -58.5f}, 8.5f, 0.35f, 8, hullDark, mattePbr);
        geom::AppendBox(ship, {0.0f, 7.2f, -46.0f}, {6.2f, 1.2f, 9.5f}, hullDark, mattePbr); // Forecastle deck
        geom::AppendCylinder(ship, {0.0f, 3.2f, 45.0f}, {0.0f, 4.0f, 56.5f}, 8.4f, 2.2f, 10, hullDark, mattePbr);

        // Cargo hatches
        for (float hz : {-28.0f, -14.0f, 19.0f, 32.0f}) {
            geom::AppendBox(ship, {0.0f, 6.55f, hz}, {5.2f, 0.45f, 5.0f}, {0.22f, 0.18f, 0.15f, 1.0f}, mattePbr);
        }

        // Amidships bridge superstructure, smokestack funnel & two cargo kingpost masts with booms
        geom::AppendBox(ship, {0.0f, 8.4f, 2.0f}, {7.2f, 2.3f, 10.5f}, superWhite, mattePbr);
        geom::AppendBox(ship, {0.0f, 11.8f, -1.5f}, {6.2f, 1.3f, 5.2f}, superWhite, mattePbr);
        geom::AppendBox(ship, {0.0f, 13.8f, -3.2f}, {5.6f, 0.9f, 2.8f}, superWhite, mattePbr);
        // Smokestack funnel (buff/orange with black top band)
        geom::AppendCylinder(ship, {0.0f, 10.5f, 4.5f}, {0.0f, 17.0f, 5.2f}, 2.1f, 1.95f, 14, {0.76f, 0.42f, 0.12f, 1.0f}, mattePbr);
        geom::AppendCylinder(ship, {0.0f, 17.0f, 5.2f}, {0.0f, 18.6f, 5.4f}, 1.96f, 1.90f, 14, {0.08f, 0.08f, 0.09f, 1.0f}, mattePbr);

        // Fore & aft cargo masts + derrick booms
        for (float mz : {-21.0f, 25.5f}) {
            geom::AppendCylinder(ship, {0.0f, 6.0f, mz}, {0.0f, 22.5f, mz}, 0.42f, 0.22f, 8, {0.65f, 0.52f, 0.35f, 1.0f}, metalPbr);
            geom::AppendCylinder(ship, {0.0f, 8.5f, mz}, {-2.5f, 16.5f, mz - 7.5f}, 0.18f, 0.12f, 6, {0.65f, 0.52f, 0.35f, 1.0f}, metalPbr);
            geom::AppendCylinder(ship, {0.0f, 8.5f, mz}, { 2.5f, 16.5f, mz + 7.5f}, 0.18f, 0.12f, 6, {0.65f, 0.52f, 0.35f, 1.0f}, metalPbr);
        }
        ship.FinalizeBoundsAndTangents();
    }

    // 15. Stone Wall
    {
        MeshData& sw = sm[static_cast<size_t>(SceneryKind::StoneWall)];
        geom::AppendBox(sw, {0.0f, 0.45f, 0.0f}, {0.55f, 0.95f, 70.0f}, {0.36f, 0.35f, 0.33f, 1.0f}, {0.0f, 0.90f, 0.0f, 0.85f});
        sw.FinalizeBoundsAndTangents();
    }

    // 3D Multi-Crown Tree Mesh (reads as dense tree groups from altitude and individual trees near ground!)
    {
        MeshData& tree = outAssets.treeMesh;
        tree.Clear();
        geom::AppendCylinder(tree, {0.0f, -0.4f, 0.0f}, {0.0f, 4.2f, 0.0f}, 0.42f, 0.22f, 7,
                             {0.22f, 0.15f, 0.10f, 1.0f}, {0.0f, 0.92f, 0.0f, 0.7f});
        // Multi-layered conifer/temperate coastal crown clusters with self-occlusion gradient
        geom::AppendCylinder(tree, {0.0f, 2.4f, 0.0f}, {0.0f, 7.2f, 0.0f}, 3.1f, 1.2f, 9,
                             {0.09f, 0.18f, 0.07f, 1.0f}, {0.0f, 0.88f, 0.0f, 0.75f});
        geom::AppendCylinder(tree, {0.15f, 5.2f, -0.1f}, {0.0f, 9.6f, 0.0f}, 2.4f, 0.7f, 9,
                             {0.12f, 0.23f, 0.08f, 1.0f}, {0.0f, 0.86f, 0.0f, 0.90f});
        geom::AppendCylinder(tree, {-0.1f, 7.8f, 0.1f}, {0.0f, 11.4f, 0.0f}, 1.5f, 0.12f, 8,
                             {0.15f, 0.27f, 0.09f, 1.0f}, {0.0f, 0.84f, 0.0f, 1.0f});
        tree.FinalizeBoundsAndTangents();
    }
}

} // namespace bw
