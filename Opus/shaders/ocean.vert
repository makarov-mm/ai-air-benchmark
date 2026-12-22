// Nested ocean grid around the camera, displaced near the viewer.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "terrain_common.glsl"
#include "ocean_common.glsl"

struct Ring { vec2 origin; float cell; float unused; };
layout(buffer_reference, scalar) readonly buffer Rings { Ring items[]; };
layout(push_constant, scalar) uniform Push { FrameData frame; Rings rings; } pc;

layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec2 outFlat;      // Undisplaced world position

const int GRID = 128;

void main() {
    FrameData f = pc.frame;
    Ring r = pc.rings.items[gl_InstanceIndex];
    ivec2 grid = ivec2(gl_VertexIndex % (GRID + 1), gl_VertexIndex / (GRID + 1));
    vec2 xz = r.origin + vec2(grid) * r.cell;
    // Morph the outer border of each ring onto the coarser neighbor.
    vec2 middle = r.origin + r.cell * float(GRID) * 0.5;
    float edge = max(abs(xz.x - middle.x), abs(xz.y - middle.y)) / (r.cell * float(GRID) * 0.5);
    float morph = smoothstep(0.80, 0.94, edge);
    xz -= vec2(grid & 1) * r.cell * morph;
    float away = length(vec3(xz.x, 0.0, xz.y) - f.camera);
    vec3 d = vec3(0.0);
    if (away < 1400.0 && f.simple == 0u) {
        float shallow = smoothstep(0.2, 7.0, -terrainHeight(f, xz));
        for (int c = 0; c < 2; ++c) {
            float reach = c == 0 ? 1400.0 : 260.0;
            float fade = smoothstep(reach, reach * 0.45, away);
            if (fade > 0.0) d += ARR_LOD(f.textures.oceanDisplacement, LINEAR_REPEAT, vec3(xz / OCEAN_LENGTH[c], c), max(log2(r.cell * float(OCEAN_SIZE) / OCEAN_LENGTH[c]), 0.0)).xyz * fade;
        }
        d *= 0.25 + 0.75 * shallow;
    }
    outFlat = xz;
    outRelative = vec3(xz.x, 0.0, xz.y) + d - f.camera;
    gl_Position = f.viewProjection * vec4(outRelative, 1.0);
}
