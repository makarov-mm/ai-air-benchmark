// Placement of buildings, vessels, walls and trees together with their collision volumes.
#pragma once

#include <cstdint>
#include <vector>

#include "core/math.h"

namespace bw {

class Terrain;

enum class StructureType : uint8_t {
    Hangar, ControlTower, Windsock, FuelTruck, CargoTruck, Jeep, FuelDrums, Shed, Warehouse, Crane, Pier, CargoShip,
    FishingBoat, Lighthouse, KeeperHouse, House, Church, Barn, RunwayBoard, Count
};

struct Structure {
    StructureType type{};
    Vec3d position;       ///< Center of the footprint on the ground or water.
    double heading{};     ///< Direction of the front, clockwise from north.
    Vec3 size;            ///< Width, height, length in meters.
    uint32_t seed{};
};

/// Solid box rotated about the vertical axis.
struct SolidBox {
    Vec3d center;
    Vec3d half;
    double heading{};
};

struct Tree {
    Vec3 position;
    float height{};
    float rotation{};
    uint8_t kind{};       ///< 0 broadleaf, 1 conifer, 2 shrub
    uint8_t tint{};
};

/// Straight stretch of stone wall or fence that follows the ground.
struct WallSegment {
    Vec3 a, b;
    uint8_t kind{};       ///< 0 stone wall, 1 wire fence, 2 hedge
};

/// Square block of trees that is culled and drawn as a unit.
struct TreeCell {
    Vec3 lo, hi;
    uint32_t first{}, count{};
};

class Scenery {
public:
    static constexpr double kTreeCell = 256.0;

    void Generate(const Terrain& terrain);

    const std::vector<Structure>& Structures() const { return structures_; }
    const std::vector<SolidBox>& Solids() const { return solids_; }
    const std::vector<Tree>& Trees() const { return trees_; }
    const std::vector<TreeCell>& TreeCells() const { return treeCells_; }
    const std::vector<WallSegment>& Walls() const { return walls_; }

    /// Earliest hit of a segment against solid scenery. Returns false when nothing is struck.
    bool IntersectSegment(const Vec3d& a, const Vec3d& b, double& t, Vec3d* normal = nullptr) const;
    /// True when a sphere touches the crown or trunk of a tree.
    bool TouchesTree(const Vec3d& center, double radius) const;

private:
    void PlaceAirfield(const Terrain& terrain);
    void PlaceHarbor(const Terrain& terrain);
    void PlaceLighthouse(const Terrain& terrain);
    void PlaceVillage(const Terrain& terrain);
    void PlaceWalls(const Terrain& terrain);
    void PlaceTrees(const Terrain& terrain);
    void Add(StructureType type, const Vec3d& position, double heading, Vec3 size, uint32_t seed);
    void AddSolid(const Structure& s, Vec3 offset, Vec3 size);

    std::vector<Structure> structures_;
    std::vector<SolidBox> solids_;
    std::vector<Tree> trees_;
    std::vector<TreeCell> treeCells_;
    std::vector<int32_t> treeCellLookup_;
    int treeCellColumns_{};
    std::vector<WallSegment> walls_;
};


}  // namespace bw
