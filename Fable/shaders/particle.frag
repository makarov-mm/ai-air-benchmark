#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - particle shading: lit smoke and spray, glowing fire, soft intersection with the scene.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 1) in vec2 vAtlasUv;
layout(location = 2) in vec4 vColor;
layout(location = 3) in vec3 vParams;
layout(location = 4) flat in vec3 vRight;
layout(location = 5) flat in vec3 vUp;
layout(location = 0) out vec4 outColor; // premultiplied
layout(set = 1, binding = 0) uniform sampler2D uSceneDepth;
layout(set = 1, binding = 1) uniform sampler2D uAtlas;
void main() {
    vec4 tex = texture(uAtlas, vAtlasUv);
    float a = tex.a * vColor.a;
    if (a < 0.004) discard;
    float near = u.camForward.w;
    float sceneZ = texelFetch(uSceneDepth, ivec2(gl_FragCoord.xy), 0).r;
    float sceneDepth = sceneZ > 1e-7 ? near / sceneZ : 1.0e9;
    float fragDepth = near / max(gl_FragCoord.z, 1e-7);
    if (vParams.y > 0.0) a *= saturate((sceneDepth - fragDepth) / vParams.y);
    a *= saturate((fragDepth - 0.5) / 1.2);
    float dist = length(vRel);
    vec3 f = vRel / max(dist, 1e-3);
    vec3 world = vRel + u.camPos.xyz;
    float heat = vParams.x;
    // Lit part: wrapped sun light from the sprite's slope map, sky light, coarse shadowing.
    vec3 n = normalize(vRight * (tex.r * 2.0 - 1.0) + vUp * (tex.g * 2.0 - 1.0) - f * 0.8);
    vec3 L = u.sunDir.xyz;
    float wrap = saturate(dot(n, L) * 0.6 + 0.4);
    float vis = terrainShadow(world) * cloudShadow(world);
    float forward = pow(saturate(dot(f, L)), 6.0) * (1.0 - tex.b * 0.7);
    vec3 light = u.sunColor.rgb * vis * (wrap / PI + forward * 0.35) + ambientDiffuse(n);
    for (int i = 0; i < 8; ++i) {
        float radius = u.lights[i].w;
        if (radius <= 0.0) continue;
        vec3 toL = u.lights[i].xyz - vRel;
        float d2 = dot(toL, toL);
        light += u.lightColors[i].rgb * sqr(saturate(1.0 - d2 / (radius * radius))) / (1.0 + d2 * 0.02) * 0.6;
    }
    vec3 lit = vColor.rgb * light * mix(1.0, 0.72, tex.b * tex.b);
    // Glowing part.
    vec3 fire = mix(vec3(1.0, 0.20, 0.02), vec3(1.0, 0.80, 0.42), saturate(heat * 0.45)) * (heat * 2.4) * (0.35 + 0.65 * tex.b);
    float glow = saturate(heat);
    vec3 col = mix(lit, vColor.rgb * fire, glow);
    float alpha = a * mix(1.0, 0.25, saturate(heat * 0.6));
    float fogT = fogTransmittance(vRel);
    col = col * fogT + fogColor(f) * (1.0 - fogT) * (1.0 - glow);
    float cloudT = u.misc.y > 0.5 ? cloudSample(gl_FragCoord.xy * u.viewport.zw, dist).a : 1.0;
    outColor = vec4(col * a, alpha) * cloudT;
}
