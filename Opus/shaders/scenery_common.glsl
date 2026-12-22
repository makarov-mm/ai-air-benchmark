// Vertex layout and small motions of buildings, vessels and vegetation.
#ifndef SCENERY_COMMON_GLSL
#define SCENERY_COMMON_GLSL

struct SceneryVertex { vec3 position; uint normal; vec2 uv; uint material; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer SceneryVertices { SceneryVertex v[]; };

const uint GLAZING_LAYER = 9u, PLAIN_LAYER = 10u, CLOTH_LAYER = 11u, LAMP_LAYER = 12u, HEDGE_LAYER = 13u;

vec3 octahedralNormal(uint v) {
    vec2 e = vec2(float(int(v << 16) >> 16), float(int(v) >> 16)) / 32767.0;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}
vec3 vertexTint(uint material) { return vec3((material >> 8) & 255u, (material >> 16) & 255u, material >> 24) / 127.5; }

/// Windsock cloth and moored boats move with the steady northerly breeze.
vec3 sceneryMotion(vec3 p, vec2 uv, uint motion, float time) {
    if (motion == 1u) {
        float t = uv.x;
        float gust = 0.75 + 0.25 * sin(time * 0.7) + 0.12 * sin(time * 1.9 + 1.0);
        p.y -= t * t * 1.9 * (1.25 - gust) + sin(time * 5.2 - t * 5.0) * 0.07 * t;
        p.z -= t * t * 0.7 * (1.25 - gust);
        p.x += sin(time * 0.9) * 0.55 * t + sin(time * 6.1 - t * 6.0) * 0.09 * t;
    } else if (motion >= 2u) {
        float phase = float(motion) * 1.7;
        p.y += sin(time * 0.95 + phase) * 0.11 + sin(time * 1.6 + phase * 2.0 + p.x * 0.12) * 0.05;
    }
    return p;
}

#endif
