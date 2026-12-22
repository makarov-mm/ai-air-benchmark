// Textured building materials, glass, cloth and lamps.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "scenery_common.glsl"
#include "lighting.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec3 inTint;
layout(location = 4) flat in uint inLayer;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    vec3 geometric = normalize(inNormal);
    Surface s;
    s.metallic = 0.0;
    s.occlusion = 1.0;
    s.emission = vec3(0.0);
    s.translucency = 0.0;
    s.normal = geometric;
    s.geometricNormal = geometric;
    vec3 world = f.camera + inRelative;
    if (inLayer < PLAIN_LAYER) {
        vec4 color = ARR(f.textures.sceneryAlbedo, ANISO_REPEAT, vec3(inUv, inLayer));
        vec4 detail = ARR(f.textures.sceneryNormal, ANISO_REPEAT, vec3(inUv, inLayer));
        s.albedo = color.rgb * inTint;
        s.roughness = detail.z;
        s.occlusion = 0.62 + 0.38 * smoothstep(0.1, 0.6, color.a);
        if (f.simple == 0u) {
            vec3 px = dFdx(inRelative), py = dFdy(inRelative);
            vec2 ux = dFdx(inUv), uy = dFdy(inUv);
            vec3 cx = cross(py, geometric), cy = cross(geometric, px);
            vec3 t = cx * ux.x + cy * uy.x, b = cx * ux.y + cy * uy.y;
            float scale = inversesqrt(max(max(dot(t, t), dot(b, b)), 1e-20));
            vec2 tilt = (detail.xy * 2.0 - 1.0) * smoothstep(420.0, 60.0, length(inRelative));
            s.normal = normalize(t * (tilt.x * scale) + b * (tilt.y * scale) + geometric);
        }
        if (inLayer == GLAZING_LAYER) s.roughness = max(s.roughness, 0.06);
        // Large-scale weathering hides the texture repetition.
        float stain = ARR(f.textures.groundNormal, LINEAR_REPEAT, vec3((world.xz + world.y * 0.7) / 27.0, 1.0)).a;
        s.albedo *= 0.80 + 0.42 * stain;
    } else {
        s.albedo = inTint * 0.5;
        s.roughness = inLayer == CLOTH_LAYER ? 0.85 : 0.55;
        s.translucency = inLayer == CLOTH_LAYER ? 0.7 : 0.0;
        if (inLayer == LAMP_LAYER) s.emission = inTint * 6.0;
        if (inLayer == HEDGE_LAYER) {
            vec4 leaves = ARR(f.textures.foliage, ANISO_REPEAT, vec3(inUv * 2.6, 2.0));
            s.albedo = mix(vec3(0.020, 0.030, 0.010), leaves.rgb, leaves.a) * inTint * 5.0;
            s.normal = normalize(geometric + vec3(leaves.g - 0.10, leaves.a - 0.5, leaves.r - 0.10) * 1.4);
            s.roughness = 0.8;
        }
    }
    vec3 lit = shadeSurface(f, s, inRelative, 1.0);
    outColor = vec4(applyHaze(f, lit, inRelative), 1.0);
}
