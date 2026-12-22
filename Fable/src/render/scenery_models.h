// BREAKWATER - procedural scenery and tree meshes.
#pragma once

#include <vector>

#include "render/mesh.h"
#include "render/renderer.h"
#include "sim/world.h"

namespace bw {

struct SceneryBuild {
    MeshData mesh;
    std::vector<MeshRange> groups; // culling groups (world space bounds)
    MeshRange windsock, panel, rocket, engineBlock;
    Vec3 windsockTop;
};

// Builds all fixed scenery of the world in world space plus a few movable meshes around the origin.
void buildScenery(const World& world, SceneryBuild& out);
// Tree meshes: [type][level of detail]; type 0 = broadleaf, 1 = conifer.
void buildTreeMeshes(MeshData& mesh, MeshRange ranges[2][3]);

} // namespace bw
