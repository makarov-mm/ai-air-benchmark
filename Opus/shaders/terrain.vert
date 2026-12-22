// Quadtree terrain patches with continuous level of detail.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "terrain_common.glsl"

struct Patch { vec2 origin; float size; float range; };
layout(buffer_reference, scalar) readonly buffer Patches { Patch items[]; };
layout(push_constant, scalar) uniform Push { FrameData frame; Patches patches; } pc;

layout(location = 0) out vec3 outRelative;

const int CELLS = 64;

void main() {
    FrameData f = pc.frame;
    Patch p = pc.patches.items[gl_InstanceIndex];
    ivec2 grid = ivec2(gl_VertexIndex % (CELLS + 1), gl_VertexIndex / (CELLS + 1));
    float cell = p.size / float(CELLS);
    vec2 xz = p.origin + vec2(grid) * cell;
    // Odd vertices slide onto the next coarser grid near the end of the patch range.
    float height = terrainHeight(f, xz);
    float distanceToCamera = length(vec3(xz.x, height, xz.y) - f.camera);
    float morph = smoothstep(0.72, 0.96, distanceToCamera / p.range);
    xz -= vec2(grid & 1) * cell * morph;
    height = terrainHeight(f, xz);
    outRelative = vec3(xz.x, height, xz.y) - f.camera;
    gl_Position = f.viewProjection * vec4(outRelative, 1.0);
}
