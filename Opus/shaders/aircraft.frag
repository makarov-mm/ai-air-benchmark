// Metal, paint, rubber and fabric of the aircraft with persistent damage marks.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "aircraft_common.glsl"
#include "lighting.glsl"
#include "noise.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; Vertices vertices; Aircraft aircraft; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec3 inBody;
layout(location = 4) flat in uint inData;
layout(location = 5) in vec3 inBodyNormal;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    uint finish = (inData >> 8) & 255u;
    vec4 color = TEX(pc.aircraft.albedo, ANISO_CLAMP, inUv);
    vec4 surface = TEX(pc.aircraft.surface, ANISO_CLAMP, inUv);
    vec3 geometric = normalize(inNormal);

    // Tangent frame from screen-space derivatives
    vec3 px = dFdx(inRelative), py = dFdy(inRelative);
    vec2 ux = dFdx(inUv), uy = dFdy(inUv);
    vec3 cx = cross(py, geometric), cy = cross(geometric, px);
    vec3 tangent = cx * ux.x + cy * uy.x, bitangent = cx * ux.y + cy * uy.y;
    float scale = inversesqrt(max(max(dot(tangent, tangent), dot(bitangent, bitangent)), 1e-20));
    vec2 tilt = surface.xy * 2.0 - 1.0;
    if (finish == RUBBER || finish == CLOTH) tilt = vec2(0.0);
    vec3 normal = normalize(tangent * (tilt.x * scale) + bitangent * (tilt.y * scale) + geometric);

    Surface s;
    s.albedo = color.rgb;
    s.metallic = surface.w;
    s.roughness = surface.z;
    s.occlusion = color.a;
    s.emission = vec3(0.0);
    s.translucency = 0.0;
    s.geometricNormal = geometric;

    // Bullet holes, chipped paint and scorch marks are stored in body coordinates.
    float hole = 0.0;
    uint part = inData & 255u;
    for (uint i = 0u; i < pc.aircraft.markCount; ++i) {
        DamageMark mark = pc.aircraft.marks[i];
        vec3 d = inBody - mark.position;
        float r2 = dot(d, d), reach = mark.radius * 3.2;
        if (r2 > reach * reach) continue;
        float angle = atan(d.y + d.x * 0.7, d.z + d.x * 0.3);
        float jag = valueNoise(vec2(angle * 2.6 + float(i) * 13.1, float(i))) + 0.5 * valueNoise(vec2(angle * 7.3, float(i) * 3.7));
        float r = sqrt(r2) / mark.radius;
        uint kind = mark.kind & 255u;
        if (kind == 0u) {
            float open = smoothstep(0.62 + 0.30 * jag, 0.46 + 0.30 * jag, r), bare = smoothstep(1.7 + 0.8 * jag, 1.1 + 0.5 * jag, r), smoke = smoothstep(3.1, 0.8, r);
            s.albedo = mix(s.albedo, s.albedo * vec3(0.42, 0.40, 0.38), smoke * 0.6);
            s.albedo = mix(s.albedo, vec3(0.66, 0.66, 0.64), bare * 0.85);
            s.metallic = mix(s.metallic, 1.0, bare * 0.85);
            s.roughness = mix(s.roughness, 0.40, bare);
            hole = max(hole, open);
        } else if (kind == 1u) {
            float bare = smoothstep(1.2 + 0.7 * jag, 0.6 + 0.5 * jag, r);
            s.albedo = mix(s.albedo, vec3(0.60, 0.60, 0.58), bare * 0.8);
            s.metallic = mix(s.metallic, 1.0, bare * 0.8);
        } else {
            float burn = smoothstep(1.35 + 0.35 * jag, 0.25, r);
            s.albedo = mix(s.albedo, vec3(0.012, 0.011, 0.010), burn * 0.88);
            s.metallic *= 1.0 - 0.85 * burn;
            s.roughness = mix(s.roughness, 0.88, burn);
        }
    }
    s.albedo = mix(s.albedo, vec3(0.004), hole);
    s.metallic *= 1.0 - hole;
    s.occlusion *= 1.0 - 0.8 * hole;

    // Fine normal detail that no longer fits into a pixel turns into roughness.
    vec3 nx = dFdx(normal), ny = dFdy(normal);
    float a = s.roughness * s.roughness;
    s.roughness = sqrt(sqrt(saturate(a * a + min(0.5 * (dot(nx, nx) + dot(ny, ny)), 0.12))));
    s.normal = normal;

    if (finish == EXHAUST) s.emission = vec3(1.0, 0.20, 0.04) * square(pc.aircraft.exhaustHeat) * 0.05;
    else if (finish == LIGHT_RED) s.emission = vec3(9.0, 0.25, 0.12) * pc.aircraft.lights;
    else if (finish == LIGHT_GREEN) s.emission = vec3(0.15, 5.0, 1.4) * pc.aircraft.lights;
    else if (finish == LIGHT_WHITE) s.emission = vec3(5.0, 4.8, 4.2) * pc.aircraft.lights;

    vec3 lit = shadeSurface(f, s, inRelative, 1.0);
    float alpha = finish == BLADE ? pc.aircraft.bladeFade : 1.0;
    outColor = vec4(applyHaze(f, lit, inRelative), alpha * pc.aircraft.fade);
}
