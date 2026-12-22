#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - terrain: continuous distance-dependent level of detail on a quadtree of grid patches.
#include "common.glsl"
layout(location = 0) in vec2 inGrid;   // integer grid coordinates 0..32
layout(location = 1) in vec4 inNode;   // originX, originZ, size, level
layout(location = 0) out vec3 vRel;
layout(push_constant) uniform Push { vec4 params; } pc; // x = base LOD range
const float GRID = 32.0;
void main() {
    float size = inNode.z;
    float level = inNode.w;
    float quad = size / GRID;
    vec2 xz = inNode.xy + inGrid * quad;
    float range = pc.params.x * exp2(level);
    float h0 = terrainHeightLod(xz, level);
    float dist = distance(vec3(xz.x, max(h0, 0.0), xz.y), u.camPos.xyz);
    // Morph odd vertices onto the next coarser grid before the level changes: no cracks, no popping.
    float morph = smoothstep(range * 0.85, range * 0.98, dist);
    vec2 odd = fract(inGrid * 0.5) * 2.0;
    xz -= odd * quad * morph;
    float h = mix(terrainHeightLod(xz, level), terrainHeightLod(xz, level + 1.0), morph);
    vec3 world = vec3(xz.x, h, xz.y);
    vRel = world - u.camPos.xyz;
    gl_Position = u.viewProj * vec4(vRel, 1.0);
}
