#include "world/scenery.h"

#include "core/noise.h"
#include "core/parallel.h"
#include "core/random.h"
#include "world/geography.h"
#include "world/terrain.h"

namespace bw {
namespace {

constexpr double kNorth = 0.0, kEast = Radians(90.0), kSouth = Radians(180.0), kWest = Radians(270.0);

Vec3d Ground(const Terrain& terrain, double east, double north) {
    Vec3d p = FromEna(east, north, 0.0);
    p.y = terrain.Height(p.x, p.z);
    return p;
}

}  // namespace

void Scenery::Add(StructureType type, const Vec3d& position, double heading, Vec3 size, uint32_t seed) {
    structures_.push_back({type, position, heading, size, seed});
    const Structure& s = structures_.back();
    switch (type) {
    case StructureType::Hangar:
        AddSolid(s, {0, 0, 0}, {size.x, size.y * 0.72f, size.z});
        AddSolid(s, {0, size.y * 0.72f, 0}, {size.x * 0.62f, size.y * 0.28f, size.z});
        break;
    case StructureType::ControlTower:
        AddSolid(s, {0, 0, 0}, {size.x, size.y * 0.35f, size.z});
        AddSolid(s, {0, size.y * 0.35f, 0}, {size.x * 0.55f, size.y * 0.65f, size.z * 0.55f});
        break;
    case StructureType::Windsock: AddSolid(s, {0, 0, 0}, {0.2f, size.y, 0.2f}); break;
    case StructureType::Crane:
        AddSolid(s, {0, 0, 0}, {5.5f, size.y * 0.62f, 5.5f});
        AddSolid(s, {0, size.y * 0.62f, -8.0f}, {1.6f, size.y * 0.12f, 26.0f});
        break;
    case StructureType::CargoShip:
        AddSolid(s, {0, -3.0f, 0}, {size.x, 9.5f, size.z});
        AddSolid(s, {0, 6.5f, size.z * 0.18f}, {size.x * 0.8f, 11.0f, size.z * 0.17f});
        AddSolid(s, {0, 6.5f, -size.z * 0.22f}, {0.7f, 17.0f, 0.7f});
        break;
    case StructureType::Church:
        AddSolid(s, {0, 0, 2.0f}, {size.x, size.y * 0.5f, size.z});
        AddSolid(s, {0, 0, -size.z * 0.5f}, {size.x * 0.6f, size.y, size.x * 0.6f});
        break;
    case StructureType::Lighthouse: AddSolid(s, {0, 0, 0}, {5.6f, size.y, 5.6f}); break;
    case StructureType::FuelDrums:
    case StructureType::RunwayBoard: break;
    default: AddSolid(s, {0, 0, 0}, size); break;
    }
}

void Scenery::AddSolid(const Structure& s, Vec3 offset, Vec3 size) {
    const Quatd rotation = QuatFromHeadingPitchBank(s.heading, 0.0, 0.0);
    SolidBox box;
    box.half = Vec3d(size) * 0.5;
    box.center = s.position + rotation.Rotate(Vec3d(offset)) + Vec3d{0, box.half.y, 0};
    box.heading = s.heading;
    solids_.push_back(box);
}

void Scenery::PlaceAirfield(const Terrain& terrain) {
    const auto place = [&](StructureType type, double east, double north, double heading, Vec3 size, uint32_t seed) {
        Add(type, Ground(terrain, east, north), heading, size, seed);
    };
    // Three curved-roof hangars open toward the apron.
    for (uint32_t i = 0; i < 3; ++i) place(StructureType::Hangar, -224.0, -372.0 + i * 118.0, kEast, {38, 13.5f, 46}, 10 + i);
    place(StructureType::ControlTower, -126.0, 62.0, kEast, {11, 17, 11}, 20);
    place(StructureType::Shed, -196.0, 48.0, kEast, {9, 4.2f, 16}, 21);
    place(StructureType::Shed, -222.0, 92.0, kSouth, {8, 3.8f, 13}, 22);
    place(StructureType::Shed, -262.0, 10.0, kEast, {10, 4.0f, 18}, 23);
    place(StructureType::Windsock, 47.0, -548.0, kNorth, {1, 7.2f, 1}, 24);
    place(StructureType::FuelTruck, -112.0, -322.0, Radians(8.0), {2.5f, 2.7f, 7.4f}, 25);
    place(StructureType::CargoTruck, -168.0, -92.0, Radians(82.0), {2.4f, 2.8f, 6.6f}, 26);
    place(StructureType::CargoTruck, -176.0, -80.0, Radians(96.0), {2.4f, 2.8f, 6.6f}, 27);
    place(StructureType::Jeep, -108.0, 30.0, Radians(200.0), {1.7f, 1.8f, 3.5f}, 28);
    place(StructureType::Jeep, -178.0, -210.0, Radians(120.0), {1.7f, 1.8f, 3.5f}, 29);
    for (uint32_t i = 0; i < 5; ++i) {
        place(StructureType::FuelDrums, -186.0 - (i % 2) * 5.0, -48.0 + i * 7.5, Radians(static_cast<double>(i) * 17.0), {3.2f, 1.8f, 2.4f}, 30 + i);
    }
    place(StructureType::FuelDrums, -194.0, -312.0, 0.4, {3.2f, 1.8f, 2.4f}, 36);
    place(StructureType::FuelDrums, -194.0, -196.0, 1.1, {3.2f, 1.8f, 2.4f}, 37);
    // Low white boards every hundred meters along both edges.
    for (int i = -8; i <= 8; ++i) {
        for (const double side : {-1.0, 1.0}) place(StructureType::RunwayBoard, side * 27.0, i * 98.0, kNorth, {0.9f, 0.55f, 1.6f}, 40);
    }
}

void Scenery::PlaceHarbor(const Terrain& terrain) {
    const auto place = [&](StructureType type, double east, double north, double altitude, double heading, Vec3 size, uint32_t seed) {
        Add(type, FromEna(east, north, altitude), heading, size, seed);
    };
    for (uint32_t i = 0; i < 6; ++i) {
        const double north = 2205.0 + i * 142.0;
        place(StructureType::Warehouse, -1872.0, north, geo::kQuayAltitude, kEast, {54.0f + (i % 3) * 14.0f, 11.0f + (i % 2) * 2.5f, 30}, 60 + i);
        if (i % 2 == 0) place(StructureType::Warehouse, -1926.0, north + 24.0, geo::kQuayAltitude, kEast, {42, 9, 24}, 70 + i);
    }
    place(StructureType::Pier, -1728.0, 2300.0, 0.0, kEast, {11, 3, 170}, 80);
    place(StructureType::Pier, -1690.0, 2640.0, 0.0, kEast, {20, 3, 246}, 81);
    place(StructureType::Pier, -1744.0, 2905.0, 0.0, kEast, {10, 3, 136}, 82);
    place(StructureType::Crane, -1818.0, 2392.0, geo::kQuayAltitude, kEast, {6, 27, 6}, 83);
    place(StructureType::Crane, -1818.0, 2545.0, geo::kQuayAltitude, kEast, {6, 27, 6}, 84);
    place(StructureType::Crane, -1712.0, 2634.0, 3.0, kNorth, {6, 27, 6}, 85);
    place(StructureType::Crane, -1640.0, 2634.0, 3.0, kNorth, {6, 27, 6}, 86);
    place(StructureType::CargoShip, -1676.0, 2662.5, 0.0, kEast, {15.5f, 30, 112}, 87);

    Random random(kWorldSeed, 31);
    struct Berth { double east, north, heading; };
    static constexpr Berth kBerths[] = {{-1760, 2309, 1.57}, {-1722, 2309, 1.57}, {-1690, 2291, 4.71}, {-1748, 2291, 4.71}, {-1770, 2913, 1.57},
                                        {-1735, 2897, 4.71}, {-1702, 2913, 1.57}, {-1480, 2470, 0.6},  {-1405, 2790, 2.4},  {-1560, 2795, 4.0},
                                        {-1330, 2590, 1.2},  {-1015, 2610, 1.5},  {-610, 3120, 0.8},   {620, 2480, 5.2},     {-250, 4250, 2.9}};
    for (const Berth& berth : kBerths) {
        const float length = random.Range(9.0f, 13.5f);
        place(StructureType::FishingBoat, berth.east, berth.north, 0.0, berth.heading, {length * 0.31f, length * 0.55f, length}, random.Next());
    }
    (void)terrain;
}

void Scenery::PlaceLighthouse(const Terrain& terrain) {
    Add(StructureType::Lighthouse, Ground(terrain, geo::kLighthouse.x, -geo::kLighthouse.z), kNorth, {9.5f, 43, 9.5f}, 90);
    Add(StructureType::KeeperHouse, Ground(terrain, 1118.0, 1428.0), Radians(200.0), {9, 6.5f, 13}, 91);
    Add(StructureType::Shed, Ground(terrain, 1106.0, 1447.0), Radians(110.0), {4, 3.0f, 6}, 92);
}

void Scenery::PlaceVillage(const Terrain& terrain) {
    Random random(kWorldSeed, 41);
    Add(StructureType::Church, Ground(terrain, -452.0, 5672.0), Radians(110.0), {10, 27, 22}, 100);
    // Houses line the village streets and face them.
    std::vector<Vec2> taken{{-452, 5672}};
    for (const geo::Road& road : geo::Roads()) {
        for (size_t i = 1; i + 1 < road.points.size(); i += 2) {
            const Vec2 p = road.points[i];
            const float distance = Length(p - geo::kVillageCenter);
            if (distance > 270.0f || random.Chance(0.12f + distance * 0.0012f)) continue;
            const Vec2 along = Normalize(road.points[i + 1] - road.points[i - 1]);
            const float side = random.Chance(0.5f) ? 1.0f : -1.0f;
            const Vec2 across{along.y * side, -along.x * side};
            const Vec2 at = p + across * random.Range(12.0f, 19.0f);
            bool free = true;
            for (const Vec2& other : taken) free &= Length(other - at) > 17.0f;
            for (const geo::Road& other : geo::Roads()) free &= geo::DistanceToPolyline(other.points, at) > 9.5f;
            if (!free) continue;
            taken.push_back(at);
            const double heading = std::atan2(-across.x, -across.y) + random.Range(-0.12, 0.12);
            Add(StructureType::House, Ground(terrain, at.x, at.y), heading, {random.Range(8.0f, 11.5f), random.Range(5.8f, 7.6f), random.Range(7.0f, 8.6f)},
                random.Next());
        }
    }
    static constexpr Vec2 kBarns[] = {{-980, 5860}, {-1150, 6290}, {-1010, 6720}, {-560, 6700}, {-120, 6260}, {-250, 5980}, {-760, 6300},
                                      {-1500, -260}, {-1880, -640}, {-1380, -820}, {-1980, -60}};
    for (const Vec2& barn : kBarns) {
        Add(StructureType::Barn, Ground(terrain, barn.x, barn.y), random.Range(0.0, kPi), {12, 8.2f, 20}, random.Next());
        Add(StructureType::House, Ground(terrain, barn.x + 24.0, barn.y + 9.0), random.Range(0.0, kPi), {9, 6.6f, 8}, random.Next());
    }
}

void Scenery::PlaceWalls(const Terrain& terrain) {
    const auto vertex = [&](Vec2 p) {
        const Vec3d g = Ground(terrain, p.x, p.y);
        return Vec3(g);
    };
    // Stone walls follow the borders of the field parcels.
    constexpr float kStep = 0.075f;
    for (int axis = 0; axis < 2; ++axis) {
        for (int line = -80; line <= 80; ++line) {
            for (float t = -80.0f; t < 80.0f; t += kStep) {
                const Vec2 g0 = axis == 0 ? Vec2{static_cast<float>(line), t} : Vec2{t, static_cast<float>(line)};
                const Vec2 rough{g0.x * 150.0f, g0.y * 104.0f};  // Quick rejection far from any farmland
                if (Length(rough) > 11000.0f) continue;
                const Vec2 a = geo::FieldGridInverse(g0);
                if (terrain.FieldMask(a.x, -a.y) < 0.55f) continue;
                const Vec2 b = geo::FieldGridInverse(axis == 0 ? Vec2{g0.x, t + kStep} : Vec2{t + kStep, g0.y});
                if (terrain.FieldMask(b.x, -b.y) < 0.45f) continue;
                bool blocked = false;
                for (const geo::Road& road : geo::Roads()) blocked |= geo::DistanceToPolyline(road.points, (a + b) * 0.5f) < road.width * 0.5f + 5.0f;
                const uint32_t h = Hash(static_cast<uint32_t>(line + 200), static_cast<uint32_t>(std::floor(t)) + 500u, static_cast<uint32_t>(axis));
                const float gate = t - std::floor(t);
                if (blocked || (gate > 0.42f && gate < 0.5f)) continue;
                walls_.push_back({vertex(a), vertex(b), static_cast<uint8_t>(h % 5 == 0 ? 2 : 0)});
            }
        }
    }
    // Perimeter fence west of the airfield
    static constexpr Vec2 kFence[] = {{-60, -960}, {-300, -960}, {-310, -640}, {-300, -300}, {-300, 180}, {-280, 360}, {-60, 380}};
    const std::vector<Vec2> fence = [] {
        std::vector<Vec2> points;
        for (size_t i = 0; i + 1 < std::size(kFence); ++i) {
            const int n = static_cast<int>(Length(kFence[i + 1] - kFence[i]) / 8.0f);
            for (int s = 0; s < n; ++s) points.push_back(Lerp(kFence[i], kFence[i + 1], static_cast<float>(s) / static_cast<float>(n)));
        }
        return points;
    }();
    for (size_t i = 0; i + 1 < fence.size(); ++i) {
        const Vec2 middle = (fence[i] + fence[i + 1]) * 0.5f;
        bool gate = false;
        for (const geo::Road& road : geo::Roads()) gate |= geo::DistanceToPolyline(road.points, middle) < 7.0f;
        if (!gate) walls_.push_back({vertex(fence[i]), vertex(fence[i + 1]), 1});
    }
}

void Scenery::PlaceTrees(const Terrain& terrain) {
    constexpr double extent = Terrain::kFineCells * Terrain::kFineCell;
    const int columns = static_cast<int>(extent / kTreeCell);
    treeCellColumns_ = columns;
    std::vector<std::vector<Tree>> cells(static_cast<size_t>(columns) * static_cast<size_t>(columns));
    ParallelFor(columns, 2, [&](int begin, int end) {
        for (int cz = begin; cz < end; ++cz) {
            for (int cx = 0; cx < columns; ++cx) {
                auto& list = cells[static_cast<size_t>(cz) * static_cast<size_t>(columns) + static_cast<size_t>(cx)];
                const double x0 = Terrain::kFineMinX + cx * kTreeCell, z0 = Terrain::kFineMinZ + cz * kTreeCell;
                Random random(Hash(static_cast<uint32_t>(cx), static_cast<uint32_t>(cz), kWorldSeed), 51);
                const Vec2d middle{x0 + kTreeCell * 0.5, z0 + kTreeCell * 0.5};
                const double toHome = std::sqrt(Square(middle.x) + Square(middle.y + 200.0)), toNorth = std::sqrt(Square(middle.x - 350.0) + Square(middle.y + 6300.0));
                const bool mainIsland = toHome < 3900.0 || toNorth < 2700.0;
                const double spacing = mainIsland ? 9.0 : 15.0;
                const int n = static_cast<int>(kTreeCell / spacing);
                for (int iz = 0; iz < n; ++iz) {
                    for (int ix = 0; ix < n; ++ix) {
                        const double x = x0 + (ix + random.Range(0.1, 0.9)) * kTreeCell / n, z = z0 + (iz + random.Range(0.1, 0.9)) * kTreeCell / n;
                        const float roll = random.Unit(), size = random.Range(0.7f, 1.25f), species = random.Unit(), turn = random.Range(0.0f, 2.0f * kPiF);
                        const uint8_t tint = static_cast<uint8_t>(random.Next() >> 24);
                        const double ground = terrain.Height(x, z);
                        if (ground < 2.5) continue;
                        const float density = terrain.ForestDensity(x, z);
                        const Vec2 p{static_cast<float>(x), static_cast<float>(-z)};
                        // Lone trees and shrubs break up open ground.
                        const float field = terrain.FieldMask(x, z);
                        const bool open = std::abs(x) < 118.0 && std::abs(z) < 1500.0;
                        const bool yard = x > -460.0 && x < 118.0 && std::abs(z) < 1020.0;
                        const bool lone = !open && !yard && roll < (field > 0.5f ? 0.0012f : 0.011f) && density < 0.3f && terrain.Normal(x, z).y > 0.80;
                        if (!lone && roll > density * 0.96f) continue;
                        if (density < 0.12f && !lone) continue;
                        if (Length(p - Vec2{1140, 1440}) < 75.0f) continue;
                        // Nothing stands in the aisle between the start position and the lighthouse.
                        const Vec2 eye{0.0f, -705.0f}, aisle = Normalize(Vec2{1150.0f, 1450.0f} - eye), offset = p - eye;
                        if (Dot(offset, aisle) > 0.0f && std::abs(offset.x * aisle.y - offset.y * aisle.x) < 16.0f + 0.018f * Dot(offset, aisle)) continue;
                        const float conifer = SmoothStep(-0.35f, 0.35f, GradientNoise(p / 340.0f, kWorldSeed + 81) + static_cast<float>(ground - 90.0) * 0.004f);
                        const uint8_t kind = lone && species > 0.6f ? 2 : (species < conifer ? 1 : 0);
                        const float height = kind == 2 ? size * 2.6f : (kind == 1 ? size * 13.5f : size * 11.0f) * (mainIsland ? 1.0f : 1.35f);
                        list.push_back({{static_cast<float>(x), static_cast<float>(ground) - 0.15f, static_cast<float>(z)}, height, turn, kind, tint});
                    }
                }
            }
        }
    });
    treeCellLookup_.assign(cells.size(), -1);
    for (size_t i = 0; i < cells.size(); ++i) {
        if (cells[i].empty()) continue;
        TreeCell cell{{1e9f, 1e9f, 1e9f}, {-1e9f, -1e9f, -1e9f}, static_cast<uint32_t>(trees_.size()), static_cast<uint32_t>(cells[i].size())};
        for (const Tree& tree : cells[i]) {
            const float r = tree.height * 0.5f;
            cell.lo = {std::min(cell.lo.x, tree.position.x - r), std::min(cell.lo.y, tree.position.y), std::min(cell.lo.z, tree.position.z - r)};
            cell.hi = {std::max(cell.hi.x, tree.position.x + r), std::max(cell.hi.y, tree.position.y + tree.height), std::max(cell.hi.z, tree.position.z + r)};
        }
        treeCellLookup_[i] = static_cast<int32_t>(treeCells_.size());
        treeCells_.push_back(cell);
        trees_.insert(trees_.end(), cells[i].begin(), cells[i].end());
    }
}

void Scenery::Generate(const Terrain& terrain) {
    PlaceAirfield(terrain);
    PlaceHarbor(terrain);
    PlaceLighthouse(terrain);
    PlaceVillage(terrain);
    PlaceWalls(terrain);
    PlaceTrees(terrain);
}

bool Scenery::IntersectSegment(const Vec3d& a, const Vec3d& b, double& t, Vec3d* normal) const {
    if (std::min(a.y, b.y) > 110.0) return false;
    bool hit = false;
    double best = 1.0;
    const Vec3d middle = (a + b) * 0.5;
    const double reach = Distance(a, b) * 0.5;
    for (const SolidBox& box : solids_) {
        const double radius = std::abs(box.half.x) + std::abs(box.half.y) + std::abs(box.half.z);
        if (LengthSq(box.center - middle) > Square(radius + reach)) continue;
        const Quatd rotation = QuatFromHeadingPitchBank(box.heading, 0.0, 0.0);
        const Vec3d p = rotation.InverseRotate(a - box.center), d = rotation.InverseRotate(b - a);
        double enter = 0.0, leave = 1.0;
        Vec3d face{0, 1, 0};
        bool miss = false;
        const double origin[3] = {p.x, p.y, p.z}, delta[3] = {d.x, d.y, d.z}, half[3] = {box.half.x, box.half.y, box.half.z};
        for (int i = 0; i < 3 && !miss; ++i) {
            if (std::abs(delta[i]) < 1e-9) {
                miss = std::abs(origin[i]) > half[i];
                continue;
            }
            double t0 = (-half[i] - origin[i]) / delta[i], t1 = (half[i] - origin[i]) / delta[i];
            double sign = -1.0;
            if (t0 > t1) {
                std::swap(t0, t1);
                sign = 1.0;
            }
            if (t0 > enter) {
                enter = t0;
                face = {i == 0 ? sign : 0.0, i == 1 ? sign : 0.0, i == 2 ? sign : 0.0};
            }
            leave = std::min(leave, t1);
            miss = enter > leave;
        }
        if (miss || enter > best) continue;
        best = enter;
        hit = true;
        if (normal) *normal = rotation.Rotate(face);
    }
    if (hit) t = best;
    return hit;
}

bool Scenery::TouchesTree(const Vec3d& center, double radius) const {
    const int cx = static_cast<int>((center.x - Terrain::kFineMinX) / kTreeCell), cz = static_cast<int>((center.z - Terrain::kFineMinZ) / kTreeCell);
    if (cx < 0 || cz < 0 || cx >= treeCellColumns_ || cz >= treeCellColumns_) return false;
    const int32_t index = treeCellLookup_[static_cast<size_t>(cz) * static_cast<size_t>(treeCellColumns_) + static_cast<size_t>(cx)];
    if (index < 0) return false;
    const TreeCell& cell = treeCells_[static_cast<size_t>(index)];
    if (center.y - radius > cell.hi.y) return false;
    for (uint32_t i = 0; i < cell.count; ++i) {
        const Tree& tree = trees_[cell.first + i];
        const double top = tree.position.y + tree.height;
        if (center.y - radius > top || tree.kind == 2) continue;
        const double relative = Saturate((center.y - tree.position.y) / tree.height);
        const double crown = tree.height * (tree.kind == 1 ? 0.22 * (1.05 - relative) : 0.30 * std::sin(kPi * Clamp(relative, 0.12, 0.98)));
        if (Square(center.x - tree.position.x) + Square(center.z - tree.position.z) < Square(crown + radius)) return true;
    }
    return false;
}

}  // namespace bw
