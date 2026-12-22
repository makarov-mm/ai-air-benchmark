// Sparse grass tufts around the camera, placed on a world-fixed grid and bent by the breeze and the propeller wash.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "terrain_common.glsl"
#include "airfield.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; vec2 origin; float cell; uint columns; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec3 outColor;

const int BLADES = 6;

void main() {
    FrameData f = pc.frame;
    ivec2 grid = ivec2(gl_InstanceIndex % int(pc.columns), gl_InstanceIndex / int(pc.columns)) + ivec2(floor(pc.origin / pc.cell));
    uint seed = hash(uvec2(grid + 100000));
    vec2 xz = (vec2(grid) + vec2(unit(seed), unit(hash(seed)))) * pc.cell;
    vec2 p = vec2(xz.x, -xz.y);
    float distance_ = length(xz - f.camera.xz), reach = pc.cell * float(pc.columns) * 0.48;
    float size = smoothstep(reach, reach * 0.55, distance_);
    // Patchy cover that leaves pavement, tracks, beaches and slopes free
    float patchy = ARR_LOD(f.textures.groundNormal, LINEAR_REPEAT, vec3(p / 61.0, 1.0), 2.0).a;
    float ditch = ditchDistance(p), reeds = smoothstep(4.5, 1.6, ditch + 1.6 * unit(hash(seed + 15u)));
    size *= max(smoothstep(0.40, 0.58, patchy + 0.25 * unit(hash(seed + 9u))), reeds) * smoothstep(0.75, 1.0, ditch);
    float edge = pavementAt(p, 0.1).edge;
    size *= smoothstep(0.4, 5.0, edge + 1.5 * unit(hash(seed + 4u)));
    vec4 surface = TEX_LOD(f.textures.surfaceFine, LINEAR_CLAMP, (xz - FINE_ORIGIN) / (FINE_CELL * FINE_CELLS), 0.0);
    size *= step(roadDistances(f, p).x, -0.6) * smoothstep(0.55, 0.30, surface.g) * smoothstep(0.7, 0.3, surface.r) * smoothstep(0.6, 0.2, surface.a);
    float ground = size > 0.01 ? terrainHeight(f, xz) : 0.0;
    size *= smoothstep(3.0, 4.2, ground);
    if (size <= 0.02) {
        gl_Position = vec4(0.0);
        return;
    }

    int blade = gl_VertexIndex / 9, corner = gl_VertexIndex % 9;
    uint h = hash(seed + uint(blade) * 77u + 21u);
    float turn = unit(h) * 2.0 * PI, height = mix(0.16, 0.46, unit(hash(h + 1u))) * (1.0 + 1.5 * reeds) * size, lean = mix(0.10, 0.45, unit(hash(h + 2u)));
    vec2 facing = vec2(cos(turn), sin(turn)), root = vec2(unit(hash(h + 3u)), unit(hash(h + 4u))) * 0.34 - 0.17;
    // Two segments: a quad and the pointed tip
    const vec2 SHAPE[9] = vec2[](vec2(-1, 0), vec2(1, 0), vec2(-0.7, 0.55), vec2(1, 0), vec2(0.7, 0.55), vec2(-0.7, 0.55), vec2(-0.7, 0.55), vec2(0.7, 0.55), vec2(0, 1));
    vec2 q = SHAPE[corner];
    float t = q.y;
    vec2 wind = vec2(0.0, 0.10 + 0.06 * sin(f.time * 2.3 + dot(xz, vec2(0.21, 0.33)))) + 0.03 * vec2(sin(f.time * 5.1 + float(seed & 255u)), cos(f.time * 4.3 + float(seed & 255u)));
    vec2 fromAircraft = xz - f.propWash.xz;
    float wash = f.propWashStrength * exp(-dot(fromAircraft, fromAircraft) / 130.0);
    wind += (vec2(0.0, 1.0) + normalize(fromAircraft + 0.001) * 0.5) * wash * (0.75 + 0.35 * sin(f.time * 23.0 + dot(xz, vec2(1.7, 2.3))));
    vec2 bend = facing * lean + wind;
    vec3 offset = vec3(root.x + facing.y * q.x * 0.011 + bend.x * height * t * t, height * t * (1.0 - 0.30 * dot(bend, bend) * t), root.y - facing.x * q.x * 0.011 + bend.y * height * t * t);
    outRelative = vec3(xz.x, ground - 0.02, xz.y) + offset - f.camera;
    // Blades take most of their light like the ground below them.
    outNormal = normalize(vec3(-bend.x * 0.4 + facing.y * 0.25, 1.0, -bend.y * 0.4 - facing.x * 0.25));
    vec3 color = mix(vec3(0.060, 0.082, 0.022), vec3(0.205, 0.215, 0.080), t * 0.85 + 0.15 * unit(hash(h + 6u)));
    outColor = mix(color, vec3(0.33, 0.28, 0.13) * (0.45 + 0.75 * t), step(0.62 + 0.2 * reeds, unit(hash(h + 7u))) * 0.75) * mix(vec3(1.0), vec3(0.72, 1.0, 0.62), reeds);
    gl_Position = f.viewProjection * vec4(outRelative, 1.0);
}
