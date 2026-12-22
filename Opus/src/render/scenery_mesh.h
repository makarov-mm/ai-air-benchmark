// Procedural meshes of all buildings, vehicles, vessels and harbor structures in world coordinates.
#pragma once

#include <cstdint>
#include <vector>

#include "world/scenery.h"

namespace bw {

/// Texture layers of the building material arrays, see shaders/materials.comp.
enum class Wall : uint8_t { Brick, Plaster, Corrugated, Planks, Tiles, Steel, Concrete, Canvas, Armor, Glazing, Plain, Cloth, Lamp, Count };

struct SceneryVertex {
    Vec3 position;
    uint32_t normal{};
    Vec2 uv;
    uint32_t material{};         ///< Layer (5 bits), motion (3 bits), tint (RGB, 24 bits)
};
static_assert(sizeof(SceneryVertex) == 28);

/// Group of structures that is culled as a unit.
struct SceneryBatch {
    Vec3 lo{1e9f, 1e9f, 1e9f}, hi{-1e9f, -1e9f, -1e9f};
    uint32_t firstIndex{}, indexCount{};
    float reach{4000.0f};        ///< Distance beyond which the batch is too small to matter
};

struct SceneryMesh {
    std::vector<SceneryVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<SceneryBatch> batches;
};

SceneryMesh BuildSceneryMesh(const Scenery& scenery);

}  // namespace bw
