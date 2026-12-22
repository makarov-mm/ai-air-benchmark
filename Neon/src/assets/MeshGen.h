#pragma once

#include "../core/Math.h"
#include "../core/World.h"
#include "../core/Aircraft.h"
#include "../core/Combat.h"
#include <vector>
#include <array>
#include <cstdint>

namespace bw {

// 64-byte aligned PBR vertex matching pbr.vert / terrain.vert / shadow.vert
struct Vertex {
    Vec3 pos{0.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Vec4 tangent{1.0f, 0.0f, 0.0f, 1.0f}; // xyz + handedness
    Vec2 uv{0.0f, 0.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};   // Linear RGB tint + A (material override / roughness hint)
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    Vec3 boundsMin{ 1e9f};
    Vec3 boundsMax{-1e9f};

    void ComputeBounds();
    void ComputeTangents();
    void Clear() { vertices.clear(); indices.clear(); boundsMin = Vec3(1e9f); boundsMax = Vec3(-1e9f); }
};

struct AircraftPartInfo {
    MeshData mesh;
    Vec3 pivotLocal{0.0f}; // Hinge / attachment origin in aircraft local space
    bool hasMesh = false;
};

struct AircraftModelSet {
    std::array<AircraftPartInfo, static_cast<size_t>(PartMeshId::Count)> parts;
    MeshData lod1Mesh; // Simplified single-draw mesh for distant aircraft (> 700 m)
};

// Build complete multi-part high-detail + LOD1 meshes for each of the 3 aircraft
AircraftModelSet GenerateAircraftModel(AircraftType type);

// Build continuous terrain chunk meshes (spatially partitioned for frustum culling!)
struct TerrainChunkMesh {
    MeshData mesh;
    Vec3 boundsMin{0.0f};
    Vec3 boundsMax{0.0f};
};
std::vector<TerrainChunkMesh> GenerateTerrainChunks(const World& world);

// Dedicated high-detail runway (1600x44m) + west apron & connecting taxiways
MeshData GenerateRunwayMesh(const World& world);
MeshData GenerateApronAndTaxiwaysMesh(const World& world);

// Radial LOD ocean mesh centered at origin extending out to 62 km horizon
MeshData GenerateOceanGridMesh();

// World scenery props (one mesh per PropKind)
MeshData GeneratePropMesh(PropKind kind);

// Animated windsock cloth cone (pivots at mast top, stretches along wind direction)
MeshData GenerateWindsockClothMesh();

// Standalone wreckage / debris meshes (EngineBlock, CowlingPanel, PropPart, MetalShard, SpentCasing)
MeshData GenerateDebrisMesh(DebrisShape shape);

} // namespace bw
