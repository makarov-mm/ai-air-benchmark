// Camera-facing puffs, flames, sprays, streaks and flashes. Lighting and fog are evaluated per corner.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "lighting.glsl"
#include "cloud_fog.glsl"
#include "particle_common.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; Particles particles; uint depth; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec2 outCorner;
layout(location = 2) flat out uint outIndex;
layout(location = 3) out vec3 outSun;
layout(location = 4) out vec3 outAmbient;
layout(location = 5) out float outVisible;

void main() {
    FrameData f = pc.frame;
    Particle p = pc.particles.v[gl_InstanceIndex];
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    vec2 c = CORNERS[gl_VertexIndex];
    vec3 toward = normalize(-p.position), right, up;
    float stretch = length(p.stretch);
    if (p.kind != KIND_STREAK && stretch > 1e-4) {
        // Puffs of a trail reach toward their neighbors. They stay round when seen along the trail.
        vec3 across = p.stretch - toward * dot(p.stretch, toward);
        float seen = length(across);
        up = seen > 1e-3 ? across / seen : normalize(f.cameraUp - toward * dot(f.cameraUp, toward));
        right = cross(up, toward);
        outRelative = p.position + right * (c.x * p.size) + up * (c.y * (seen + p.size));
    } else if (stretch > 1e-4) {
        // Long axis along the motion, short axis perpendicular to the line of sight
        up = p.stretch / stretch;
        right = cross(up, toward);
        float l = length(right);
        right = l > 1e-3 ? right / l : f.cameraRight;
        outRelative = p.position + right * (c.x * p.size) + up * (c.y * (stretch + p.size));
    } else {
        right = normalize(cross(f.cameraUp, toward));
        up = cross(toward, right);
        float s = sin(p.rotation), k = cos(p.rotation);
        vec3 r = right * k + up * s, u = up * k - right * s;
        right = r;
        up = u;
        outRelative = p.position + (right * c.x + up * c.y) * p.size;
    }
    outCorner = c;
    outIndex = gl_InstanceIndex;
    outSun = vec3(0.0);
    outAmbient = vec3(0.0);
    if (p.kind == KIND_SMOKE || p.kind == KIND_SPRAY || p.kind == KIND_DUST) {
        vec3 world = f.camera + p.position;
        float light = cloudShadow(f, world) * ridgeShadow(f, world);
        if (light > 0.02) light *= sunShadow(f, p.position + f.sunDirection * p.size * 0.8, f.sunDirection);
        outSun = f.sunColor * light;
        outAmbient = ambientDiffuse(f, vec3(0.0, 1.0, 0.0)) * 0.62 + ambientDiffuse(f, vec3(0.0, -1.0, 0.0)) * 0.38;
        for (uint i = 0u; i < f.lightCount; ++i) {
            vec3 offset = f.lights[i].position - p.position;
            float d2 = dot(offset, offset), r2 = square(f.lights[i].radius);
            if (d2 < r2) outAmbient += f.lights[i].color * square(saturate(1.0 - square(d2 / r2))) / max(d2, 9.0) * 0.12;
        }
    }
    outVisible = cloudVisibility(f, p.position);
    gl_Position = f.viewProjection * vec4(outRelative, 1.0);
}
