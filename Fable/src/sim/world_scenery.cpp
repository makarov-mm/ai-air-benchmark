// BREAKWATER - scenery layout, land-use feature map and tree placement for the fixed world.
#include <initializer_list>
#include <algorithm>

#include "core/util.h"
#include "sim/world.h"

namespace bw {

namespace {

struct RoadPoint { float e, n; };

// Road center lines in east / north coordinates. All of them stay on land.
const std::vector<std::vector<RoadPoint>>& roadTable() {
    static const std::vector<std::vector<RoadPoint>> roads = {
        // Airfield gate to the East Head lighthouse (winding climb).
        {{262, 300}, {360, 420}, {470, 520}, {600, 590}, {690, 700}, {740, 830}, {830, 900}, {905, 1000},
         {930, 1110}, {1000, 1190}, {1050, 1290}, {1075, 1370}, {1098, 1396}},
        // Airfield to the harbor town.
        {{-200, -160}, {-420, -50}, {-800, 150}, {-1300, 420}, {-1750, 760}, {-2100, 1250}, {-2230, 1850},
         {-2110, 2330}, {-1960, 2480}, {-1945, 2600}, {-1960, 2860}},
        // Home island south loop to a farm.
        {{-215, -545}, {-320, -900}, {-640, -1180}, {-1000, -1330}},
        // North Island: jetty to the village and on to the north-west.
        {{-150, 5020}, {-190, 5400}, {-290, 5800}, {-300, 6100}, {-480, 6480}, {-760, 6860}},
        // Village to the foot of the ridge.
        {{-300, 6100}, {120, 6190}, {560, 6120}, {930, 5930}},
        // Village to the west shore.
        {{-300, 6100}, {-800, 6090}, {-1250, 6330}},
    };
    return roads;
}

float distPointSegment2(float px, float pz, float ax, float az, float bx, float bz) {
    float abx = bx - ax, abz = bz - az;
    float l2 = abx * abx + abz * abz;
    float t = l2 > 1e-6f ? saturate(((px - ax) * abx + (pz - az) * abz) / l2) : 0.0f;
    float cx = ax + abx * t, cz = az + abz * t;
    return std::sqrt(sqr(px - cx) + sqr(pz - cz));
}

// Field layout of the North Island valley: a rotated grid of plots.
constexpr float kFieldAngle = 0.32f;
constexpr float kFieldCellU = 150.0f, kFieldCellV = 105.0f;
constexpr float kFieldOriginE = -300.0f, kFieldOriginN = 6200.0f;

void fieldCoords(float e, float n, float& u, float& v) {
    float c = std::cos(kFieldAngle), s = std::sin(kFieldAngle);
    float de = e - kFieldOriginE, dn = n - kFieldOriginN;
    u = de * c + dn * s;
    v = -de * s + dn * c;
}
void fieldToWorld(float u, float v, float& e, float& n) {
    float c = std::cos(kFieldAngle), s = std::sin(kFieldAngle);
    e = kFieldOriginE + u * c - v * s;
    n = kFieldOriginN + u * s + v * c;
}
bool plotCultivated(int ci, int cj) { return (hash2(ci, cj, kWorldSeed ^ 0xF1E1Du) % 100u) < 72u; }
uint8_t plotTone(int ci, int cj) { return static_cast<uint8_t>(1u + hash2(ci, cj, kWorldSeed ^ 0x70AEu) % 254u); }
bool inFieldRegion(float e, float n) { return e > -1500.0f && e < 900.0f && n > 5200.0f && n < 7300.0f; }

} // namespace

void World::buildScenery() {
    m_scenery.clear();
    m_colliders.clear();
    auto add = [&](SceneryKind kind, float e, float n, float yaw, Vec3 size, uint32_t variant = 0, bool onWater = false) -> SceneryItem& {
        SceneryItem it;
        it.kind = kind;
        it.pos = enu(e, n, onWater ? 0.0f : height(e, -n));
        it.yaw = yaw;
        it.size = size;
        it.variant = variant;
        m_scenery.push_back(it);
        return m_scenery.back();
    };
    auto boxCollider = [&](const SceneryItem& it, float shrink = 0.0f) {
        addCollider(it, {0.0f, it.size.y * 0.5f, 0.0f}, {it.size.x * 0.5f - shrink, it.size.y * 0.5f, it.size.z * 0.5f - shrink});
    };
    const float faceEast = -kHalfPi; // local -Z (front) turned to world +X

    // ---- Home airfield (west of the strip) ----
    for (float n : {-470.0f, -390.0f, -310.0f}) {
        SceneryItem& h = add(SceneryKind::Hangar, -215.0f, n, faceEast, {44.0f, 15.0f, 48.0f}, static_cast<uint32_t>(n));
        h.pos.y = kRunwayAltitude;
        boxCollider(h);
    }
    {
        SceneryItem& t = add(SceneryKind::ControlTower, -125.0f, -235.0f, faceEast, {9.0f, 17.5f, 9.0f});
        t.pos.y = kRunwayAltitude;
        boxCollider(t);
        SceneryItem& m = add(SceneryKind::RadioMast, -150.0f, -205.0f, 0.0f, {1.2f, 24.0f, 1.2f});
        m.pos.y = kRunwayAltitude;
    }
    {
        Rng rng(kWorldSeed ^ 0xD2u);
        for (int i = 0; i < 14; ++i) {
            float e = -182.0f + static_cast<float>(i % 5) * 1.25f + rng.range(-0.15f, 0.15f);
            float n = -541.0f - static_cast<float>(i / 5) * 1.3f + rng.range(-0.15f, 0.15f);
            SceneryItem& d = add(SceneryKind::FuelDrum, e, n, rng.range(0.0f, kTwoPi), {0.6f, 0.9f, 0.6f}, static_cast<uint32_t>(i));
            d.pos.y = kRunwayAltitude;
        }
        for (int i = 0; i < 6; ++i) {
            SceneryItem& d = add(SceneryKind::FuelDrum, -193.0f + rng.range(-0.3f, 0.3f), -352.0f + static_cast<float>(i) * 1.1f, rng.range(0.0f, kTwoPi), {0.6f, 0.9f, 0.6f}, 100u + static_cast<uint32_t>(i));
            d.pos.y = kRunwayAltitude;
        }
    }
    {
        SceneryItem& a = add(SceneryKind::FuelTruck, -128.0f, -300.0f, 0.35f, {2.5f, 2.7f, 7.2f});
        a.pos.y = kRunwayAltitude; boxCollider(a);
        SceneryItem& b = add(SceneryKind::Jeep, -143.0f, -426.0f, -1.2f, {1.7f, 1.6f, 3.6f});
        b.pos.y = kRunwayAltitude; boxCollider(b);
        SceneryItem& c = add(SceneryKind::Tractor, -117.0f, -480.0f, 2.3f, {1.8f, 2.0f, 3.2f});
        c.pos.y = kRunwayAltitude; boxCollider(c);
        SceneryItem& d = add(SceneryKind::Jeep, -170.0f, -252.0f, 0.4f, {1.7f, 1.6f, 3.6f}, 1);
        d.pos.y = kRunwayAltitude; boxCollider(d);
    }
    // Perimeter fencing (west side only; the takeoff corridor stays clear).
    auto fence = [&](float e0, float n0, float e1, float n1) {
        Vec3 a = enu(e0, n0, kRunwayAltitude), b = enu(e1, n1, kRunwayAltitude);
        Vec3 d = b - a;
        SceneryItem it;
        it.kind = SceneryKind::FencePost;
        it.pos = a;
        it.yaw = std::atan2(d.x, d.z);
        it.size = {0.12f, 2.1f, length(d)};
        m_scenery.push_back(it);
    };
    fence(-330.0f, -725.0f, -330.0f, -130.0f);
    fence(-330.0f, -725.0f, -98.0f, -725.0f);
    fence(-330.0f, -130.0f, -98.0f, -130.0f);
    // Windsock east of the strip, close to the start position.
    {
        SceneryItem& w = add(SceneryKind::Windsock, 48.0f, -600.0f, 0.0f, {0.9f, 8.0f, 3.6f});
        w.pos.y = kRunwayAltitude;
    }

    // ---- East Head ----
    {
        SceneryItem& l = add(SceneryKind::Lighthouse, 1150.0f, 1450.0f, 0.0f, {8.0f, 36.0f, 8.0f});
        l.pos.y = 62.0f;
        boxCollider(l, 0.4f);
        SceneryItem& k = add(SceneryKind::KeeperHouse, 1102.0f, 1408.0f, 0.75f, {11.0f, 6.5f, 8.0f});
        boxCollider(k);
    }

    // ---- Harbor ----
    {
        // Quay slab along the straightened shoreline.
        SceneryItem& q = add(SceneryKind::Pier, -1815.0f, 2600.0f, 0.0f, {140.0f, 3.05f, 580.0f}, 1, true);
        addCollider(q, {0.0f, -1.0f, 0.0f}, {70.0f, 4.05f, 290.0f});
        // Three piers reaching east from the quay.
        SceneryItem& p0 = add(SceneryKind::Pier, -1660.0f, 2600.0f, 0.0f, {170.0f, 2.4f, 14.0f}, 0, true);
        addCollider(p0, {0.0f, 0.2f, 0.0f}, {85.0f, 2.2f, 7.0f});
        SceneryItem& p1 = add(SceneryKind::Pier, -1690.0f, 2420.0f, 0.0f, {110.0f, 2.0f, 8.0f}, 0, true);
        addCollider(p1, {0.0f, 0.0f, 0.0f}, {55.0f, 2.0f, 4.0f});
        SceneryItem& p2 = add(SceneryKind::Pier, -1690.0f, 2790.0f, 0.0f, {110.0f, 2.0f, 8.0f}, 0, true);
        addCollider(p2, {0.0f, 0.0f, 0.0f}, {55.0f, 2.0f, 4.0f});
        // Warehouses on the town shelf.
        int wi = 0;
        for (float n : {2350.0f, 2452.0f, 2560.0f, 2676.0f, 2800.0f}) {
            SceneryItem& w = add(SceneryKind::Warehouse, -1925.0f, n, faceEast, {62.0f, 9.5f, 24.0f}, static_cast<uint32_t>(wi++));
            boxCollider(w);
        }
        for (float n : {2538.0f, 2664.0f}) {
            SceneryItem& c = add(SceneryKind::HarborCrane, -1762.0f, n, faceEast, {11.0f, 24.0f, 9.0f}, static_cast<uint32_t>(n));
            c.pos.y = 3.05f;
            addCollider(c, {0.0f, 11.0f, 0.0f}, {5.0f, 11.0f, 4.5f});
        }
        // The moored cargo ship (scenery only, always intact). Its long axis runs east-west.
        SceneryItem& ship = add(SceneryKind::CargoShip, -1672.0f, 2619.5f, kHalfPi, {15.0f, 24.0f, 108.0f}, 0, true);
        addCollider(ship, {0.0f, 2.6f, 0.0f}, {7.3f, 3.6f, 53.0f});
        addCollider(ship, {0.0f, 9.5f, 12.0f}, {5.5f, 4.5f, 9.0f});
        // Breakwaters as chains of segments.
        auto breakwater = [&](std::initializer_list<RoadPoint> pts) {
            const RoadPoint* prev = nullptr;
            for (const RoadPoint& p : pts) {
                if (prev) {
                    Vec3 a = enu(prev->e, prev->n, 0.0f), b = enu(p.e, p.n, 0.0f);
                    Vec3 d = b - a;
                    SceneryItem it;
                    it.kind = SceneryKind::BreakwaterSegment;
                    it.pos = a;
                    it.yaw = std::atan2(d.x, d.z);
                    it.size = {11.0f, 2.7f, length(d)};
                    m_scenery.push_back(it);
                    addCollider(it, {0.0f, 0.0f, it.size.z * 0.5f}, {4.5f, 2.6f, it.size.z * 0.5f});
                }
                prev = &p;
            }
        };
        breakwater({{-1788, 2990}, {-1500, 3005}, {-1270, 2905}, {-1205, 2765}});
        breakwater({{-1788, 2205}, {-1480, 2188}, {-1255, 2292}, {-1205, 2450}});
        // Fishing boats.
        const float boats[][3] = {{-1640, 2440, 1.4f}, {-1700, 2405, 1.7f}, {-1715, 2806, 1.5f}, {-1650, 2775, -1.6f},
                                  {-1500, 2700, 0.6f}, {-1420, 2520, 2.4f}, {-1560, 2360, -0.4f}, {-1340, 2650, 1.1f}};
        int bi = 0;
        for (const auto& b : boats) {
            SceneryItem& it = add(SceneryKind::FishingBoat, b[0], b[1], b[2], {3.6f, 5.5f, 11.5f}, static_cast<uint32_t>(bi++), true);
            addCollider(it, {0.0f, 0.8f, 0.0f}, {1.8f, 1.6f, 5.7f});
        }
        // Harbor town houses behind the warehouses.
        Rng rng(kWorldSeed ^ 0x7031u);
        for (int row = 0; row < 3; ++row) {
            for (int i = 0; i < 9; ++i) {
                float e = -1990.0f - static_cast<float>(row) * 34.0f + rng.range(-4.0f, 4.0f);
                float n = 2310.0f + static_cast<float>(i) * 66.0f + rng.range(-9.0f, 9.0f);
                if (height(e, -n) < 2.4f) continue;
                Vec3 size{rng.range(7.5f, 10.5f), rng.range(5.5f, 7.5f), rng.range(8.0f, 12.0f)};
                SceneryItem& h = add(SceneryKind::House, e, n, faceEast + rng.range(-0.12f, 0.12f), size, rng.nextU32());
                boxCollider(h);
            }
        }
    }

    // ---- North Island village ----
    {
        Rng rng(kWorldSeed ^ 0x51A6Eu);
        SceneryItem& church = add(SceneryKind::Church, -338.0f, 6158.0f, 0.3f, {9.0f, 22.0f, 20.0f});
        boxCollider(church);
        // Houses along the three village roads.
        const std::vector<std::vector<RoadPoint>>& roads = roadTable();
        for (size_t ri = 3; ri < roads.size(); ++ri) {
            const auto& road = roads[ri];
            for (size_t si = 0; si + 1 < road.size(); ++si) {
                float ax = road[si].e, an = road[si].n, bx = road[si + 1].e, bn = road[si + 1].n;
                float len = std::sqrt(sqr(bx - ax) + sqr(bn - an));
                float dirE = (bx - ax) / len, dirN = (bn - an) / len;
                for (float s = 20.0f; s < len - 10.0f; s += rng.range(34.0f, 60.0f)) {
                    float ce = ax + dirE * s, cn = an + dirN * s;
                    float dv = std::sqrt(sqr(ce + 300.0f) + sqr(cn - 6100.0f));
                    if (dv > 520.0f) continue; // houses cluster around the village center
                    if (rng.next01() < 0.25f) continue;
                    float side = rng.next01() < 0.5f ? -1.0f : 1.0f;
                    float off = rng.range(13.0f, 19.0f);
                    float e = ce - dirN * side * off, n = cn + dirE * side * off;
                    if (height(e, -n) < 4.0f) continue;
                    if (std::sqrt(sqr(e + 338.0f) + sqr(n - 6158.0f)) < 22.0f) continue;
                    // The house front faces the road.
                    Vec3 toRoad = normalize(Vec3{ce - e, 0.0f, -(cn - n)});
                    float yaw = std::atan2(-toRoad.x, -toRoad.z);
                    Vec3 size{rng.range(7.0f, 10.0f), rng.range(5.2f, 7.0f), rng.range(8.0f, 11.5f)};
                    SceneryItem& h = add(SceneryKind::House, e, n, yaw, size, rng.nextU32());
                    boxCollider(h);
                }
            }
        }
        const float barns[][3] = {{-760, 5720, 0.3f}, {340, 6480, -0.3f}, {-1010, 6560, 1.2f}, {480, 5760, 0.9f}, {-1000, -1335, 0.5f}};
        for (const auto& b : barns) {
            SceneryItem& it = add(SceneryKind::Barn, b[0], b[1], b[2], {11.0f, 7.5f, 18.0f}, rng.nextU32());
            boxCollider(it);
        }
        SceneryItem& jetty = add(SceneryKind::Jetty, -150.0f, 4962.0f, 0.0f, {5.0f, 1.8f, 70.0f}, 0, true);
        addCollider(jetty, {0.0f, 0.0f, 0.0f}, {2.5f, 1.8f, 35.0f});
    }

    // ---- Stone walls along the field plots of the North Island valley ----
    {
        int walls = 0;
        for (int cj = -12; cj <= 12 && walls < 420; ++cj) {
            for (int ci = -10; ci <= 10 && walls < 420; ++ci) {
                bool here = plotCultivated(ci, cj);
                for (int edge = 0; edge < 2; ++edge) {
                    bool other = edge == 0 ? plotCultivated(ci + 1, cj) : plotCultivated(ci, cj + 1);
                    if (!here && !other) continue;
                    if ((hash2(ci * 2 + edge, cj, kWorldSeed ^ 0x3A11u) % 100u) >= 58u) continue;
                    float u0 = static_cast<float>(ci + 1) * kFieldCellU, v0 = static_cast<float>(cj) * kFieldCellV;
                    float u1 = u0, v1 = v0 + kFieldCellV;
                    if (edge == 1) { u0 = static_cast<float>(ci) * kFieldCellU; v0 = static_cast<float>(cj + 1) * kFieldCellV; u1 = u0 + kFieldCellU; v1 = v0; }
                    float e0, n0, e1, n1;
                    fieldToWorld(u0, v0, e0, n0);
                    fieldToWorld(u1, v1, e1, n1);
                    if (!inFieldRegion(e0, n0) || !inFieldRegion(e1, n1)) continue;
                    // Both ends and the middle must be dry, gently sloped land.
                    bool ok = true;
                    for (float t : {0.0f, 0.5f, 1.0f}) {
                        float e = lerpf(e0, e1, t), n = lerpf(n0, n1, t);
                        float h = height(e, -n);
                        if (h < 5.0f || h > 90.0f || normal(e, -n).y < 0.985f) ok = false;
                    }
                    if (!ok) continue;
                    Vec3 a = enu(e0, n0, 0.0f), b = enu(e1, n1, 0.0f);
                    Vec3 d = b - a;
                    SceneryItem it;
                    it.kind = SceneryKind::StoneWall;
                    it.pos = a;
                    it.yaw = std::atan2(d.x, d.z);
                    it.size = {0.7f, 1.15f, length(d)};
                    it.variant = hash2(ci, cj, 77u + static_cast<uint32_t>(edge));
                    m_scenery.push_back(it);
                    ++walls;
                }
            }
        }
    }
}

void World::buildFeatureMap() {
    const size_t count = static_cast<size_t>(kFineSize) * kFineSize;
    m_feature.assign(count * 4, 0);
    std::vector<float> roadDist(count, 1e9f);
    std::vector<float> built(count, 0.0f);

    auto texelOf = [&](float x, float z, int& ix, int& iz) {
        ix = static_cast<int>((x - m_fine.originX) / kFineCell + 0.5f);
        iz = static_cast<int>((z - m_fine.originZ) / kFineCell + 0.5f);
    };
    // Roads: distance to the nearest center line, rasterized segment by segment.
    for (const auto& road : roadTable()) {
        for (size_t i = 0; i + 1 < road.size(); ++i) {
            float ax = road[i].e, az = -road[i].n, bx = road[i + 1].e, bz = -road[i + 1].n;
            int x0, z0, x1, z1;
            texelOf(minf(ax, bx) - 18.0f, minf(az, bz) - 18.0f, x0, z0);
            texelOf(maxf(ax, bx) + 18.0f, maxf(az, bz) + 18.0f, x1, z1);
            x0 = clampi(x0, 0, kFineSize - 1); x1 = clampi(x1, 0, kFineSize - 1);
            z0 = clampi(z0, 0, kFineSize - 1); z1 = clampi(z1, 0, kFineSize - 1);
            for (int iz = z0; iz <= z1; ++iz) {
                for (int ix = x0; ix <= x1; ++ix) {
                    float px = m_fine.originX + static_cast<float>(ix) * kFineCell;
                    float pz = m_fine.originZ + static_cast<float>(iz) * kFineCell;
                    float d = distPointSegment2(px, pz, ax, az, bx, bz);
                    float& cur = roadDist[static_cast<size_t>(iz) * kFineSize + static_cast<size_t>(ix)];
                    if (d < cur) cur = d;
                }
            }
        }
    }
    // Bare, trodden ground around buildings.
    for (const SceneryItem& it : m_scenery) {
        float radius = 0.0f;
        switch (it.kind) {
            case SceneryKind::House: case SceneryKind::Barn: case SceneryKind::Church: case SceneryKind::KeeperHouse:
                radius = maxf(it.size.x, it.size.z) * 0.8f + 7.0f; break;
            case SceneryKind::Warehouse: radius = 46.0f; break;
            case SceneryKind::Lighthouse: radius = 16.0f; break;
            default: break;
        }
        if (radius <= 0.0f) continue;
        int x0, z0, x1, z1;
        texelOf(it.pos.x - radius, it.pos.z - radius, x0, z0);
        texelOf(it.pos.x + radius, it.pos.z + radius, x1, z1);
        x0 = clampi(x0, 0, kFineSize - 1); x1 = clampi(x1, 0, kFineSize - 1);
        z0 = clampi(z0, 0, kFineSize - 1); z1 = clampi(z1, 0, kFineSize - 1);
        for (int iz = z0; iz <= z1; ++iz) {
            for (int ix = x0; ix <= x1; ++ix) {
                float px = m_fine.originX + static_cast<float>(ix) * kFineCell;
                float pz = m_fine.originZ + static_cast<float>(iz) * kFineCell;
                float d = std::sqrt(sqr(px - it.pos.x) + sqr(pz - it.pos.z));
                float v = 1.0f - smoothstep(radius * 0.55f, radius, d);
                float& cur = built[static_cast<size_t>(iz) * kFineSize + static_cast<size_t>(ix)];
                if (v > cur) cur = v;
            }
        }
    }

    parallelFor(kFineSize, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            float z = m_fine.originZ + static_cast<float>(iz) * kFineCell;
            float n = -z;
            for (int ix = 0; ix < kFineSize; ++ix) {
                size_t idx = static_cast<size_t>(iz) * kFineSize + static_cast<size_t>(ix);
                float h = m_fine.data[idx];
                if (h < 0.3f) continue;
                float e = m_fine.originX + static_cast<float>(ix) * kFineCell;
                int xl = ix > 0 ? ix - 1 : ix, xr = ix < kFineSize - 1 ? ix + 1 : ix;
                int zd = iz > 0 ? iz - 1 : iz, zu = iz < kFineSize - 1 ? iz + 1 : iz;
                float sx = (m_fine.at(xr, iz) - m_fine.at(xl, iz)) / (kFineCell * static_cast<float>(xr - xl));
                float sz = (m_fine.at(ix, zu) - m_fine.at(ix, zd)) / (kFineCell * static_cast<float>(zu - zd));
                float slope = std::sqrt(sx * sx + sz * sz);

                float road = saturate(1.0f - roadDist[idx] / 16.0f);
                float bare = built[idx];

                // Fields.
                uint8_t tone = 0;
                if (inFieldRegion(e, n) && h > 5.0f && h < 90.0f && slope < 0.13f) {
                    float u, v;
                    fieldCoords(e, n, u, v);
                    int ci = static_cast<int>(std::floor(u / kFieldCellU)), cj = static_cast<int>(std::floor(v / kFieldCellV));
                    if (plotCultivated(ci, cj)) tone = plotTone(ci, cj);
                }

                // Forest density.
                float fnoise = fbm2(e / 420.0f, n / 420.0f, 4, 2.0f, 0.5f, kWorldSeed ^ 0xF0E57u);
                float forest = smoothstep(0.02f, 0.30f, fnoise);
                bool northIsland = n > 4500.0f && n < 8100.0f && e > -2100.0f && e < 2700.0f;
                if (northIsland) forest = maxf(forest, 0.85f * smoothstep(45.0f, 90.0f, h) * (1.0f - smoothstep(280.0f, 360.0f, h)) * smoothstep(-0.25f, 0.1f, fnoise));
                forest *= smoothstep(3.5f, 7.0f, h) * (1.0f - smoothstep(0.55f, 0.8f, slope));
                // Keep the airfield, the takeoff corridor, the towns and the headland top open.
                float airfield = smoothstep(-470.0f, -400.0f, e) * (1.0f - smoothstep(330.0f, 400.0f, e)) *
                                 smoothstep(-1080.0f, -1000.0f, n) * (1.0f - smoothstep(1250.0f, 1330.0f, n));
                forest *= 1.0f - airfield;
                float dVillage = std::sqrt(sqr(e + 300.0f) + sqr(n - 6100.0f));
                forest *= 0.15f + 0.85f * smoothstep(240.0f, 420.0f, dVillage);
                float dTown = std::sqrt(sqr(e + 1960.0f) + sqr((n - 2600.0f) * 0.45f));
                forest *= smoothstep(170.0f, 300.0f, dTown);
                // East Head is open, rocky grassland: the lighthouse stays in view from the runway and the channel.
                float dHead = std::sqrt(sqr(e - 1130.0f) + sqr(n - 1400.0f));
                forest *= 0.04f + 0.96f * smoothstep(520.0f, 860.0f, dHead);
                // Tree line east of the strip, in two parts: the gap between them keeps the view from the
                // runway to the lighthouse open during the takeoff roll.
                float lineAcross = smoothstep(184.0f, 196.0f, e) * (1.0f - smoothstep(244.0f, 258.0f, e));
                float lineSouth = smoothstep(-660.0f, -630.0f, n) * (1.0f - smoothstep(-400.0f, -370.0f, n));
                float lineNorth = smoothstep(330.0f, 360.0f, n) * (1.0f - smoothstep(700.0f, 730.0f, n));
                forest = maxf(forest, lineAcross * maxf(lineSouth, lineNorth) * 0.95f);
                if (tone != 0) forest = 0.0f;
                forest *= 1.0f - saturate(road * 2.0f);
                forest *= 1.0f - bare;

                m_feature[idx * 4 + 0] = static_cast<uint8_t>(road * 255.0f + 0.5f);
                m_feature[idx * 4 + 1] = tone;
                m_feature[idx * 4 + 2] = static_cast<uint8_t>(saturate(forest) * 255.0f + 0.5f);
                m_feature[idx * 4 + 3] = static_cast<uint8_t>(saturate(bare) * 255.0f + 0.5f);
            }
        }
    });
}

void World::buildTrees() {
    m_trees.clear();
    const float spacing = 9.0f;
    int cells = static_cast<int>(m_fine.extent() / spacing);
    const size_t cap = 90000;
    m_trees.reserve(60000);
    for (int jz = 0; jz < cells; ++jz) {
        for (int jx = 0; jx < cells; ++jx) {
            uint32_t hsh = hash2(jx, jz, kWorldSeed ^ 0x7EE5u);
            float x = m_fine.originX + (static_cast<float>(jx) + hashToUnit(hsh)) * spacing;
            float z = m_fine.originZ + (static_cast<float>(jz) + hashToUnit(hashU32(hsh + 1u))) * spacing;
            int ix = static_cast<int>((x - m_fine.originX) / kFineCell + 0.5f);
            int iz = static_cast<int>((z - m_fine.originZ) / kFineCell + 0.5f);
            if (ix < 0 || iz < 0 || ix >= kFineSize || iz >= kFineSize) continue;
            size_t idx = static_cast<size_t>(iz) * kFineSize + static_cast<size_t>(ix);
            float density = static_cast<float>(m_feature[idx * 4 + 2]) * (1.0f / 255.0f);
            if (density < 0.08f) continue;
            float pick = hashToUnit(hashU32(hsh + 2u));
            if (pick > density * 0.9f) continue;
            float h = height(x, z);
            if (h < 3.5f) continue;
            // No trees on pavement.
            bool onPaved = false;
            for (const PavedRect& r : m_paved)
                if (absf(x - r.cx) <= r.hx + 6.0f && absf(z - r.cz) <= r.hz + 6.0f) onPaved = true;
            if (onPaved) continue;
            TreeInstance t;
            t.pos = {x, h - 0.15f, z};
            float r3 = hashToUnit(hashU32(hsh + 3u));
            float r4 = hashToUnit(hashU32(hsh + 4u));
            bool highland = h > 110.0f;
            t.type = (highland ? r3 < 0.8f : r3 < 0.22f) ? 1 : 0;
            t.scale = 0.75f + 0.6f * r4;
            t.yaw = hashToUnit(hashU32(hsh + 5u)) * kTwoPi;
            t.tint = static_cast<uint8_t>(hashU32(hsh + 6u) & 0xFFu);
            m_trees.push_back(t);
            if (m_trees.size() >= cap) return;
        }
    }
}

} // namespace bw
