// Trees close to the camera with trunk, branches and leaf cards.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; SceneryVertices vertices; Trees trees; uint cascade; } pc;
layout(constant_id = 0) const uint DEPTH_ONLY = 0u;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUv;
layout(location = 3) out vec3 outTint;
layout(location = 4) flat out uint outLayer;

void main() {
    SceneryVertex v = pc.vertices.v[gl_VertexIndex];
    TreeInstance tree = pc.trees.v[gl_InstanceIndex];
    FrameData f = pc.frame;
    vec3 local = rotateY(v.position, tree.rotation) * tree.height;
    local = treeSway(local, v.position.y * tree.height * 0.1, tree.position, f.time);
    // Leaf cards tremble in the breeze.
    uint motion = (v.material >> 5) & 7u;
    if (motion > 0u) local += 0.018 * sin(f.time * 3.1 + vec3(1.0, 2.0, 3.0) * float(gl_VertexIndex & 63) + tree.rotation * 9.0);
    outRelative = tree.position - f.camera + local;
    outNormal = rotateY(octahedralNormal(v.normal), tree.rotation);
    outUv = v.uv;
    outLayer = v.material & 31u;
    outTint = vertexTint(v.material) * (outLayer == 3u ? vec3(1.0) : treeTint(tree.kind));
    gl_Position = (DEPTH_ONLY != 0u ? f.shadowMatrix[pc.cascade] : f.viewProjection) * vec4(outRelative, 1.0);
}
