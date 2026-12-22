#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uSceneDepth;

layout(push_constant) uniform TransPC {
    mat4 model;
    vec4 colorAlpha;
    vec4 params; // x = mode (0=canopy, 1=propDisk, 2=particle, 3=decal, 4=waterRipple, 5=tracer), y = spin/emissive, z = softDepth, w = extra
} pc;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec4 inColor;

layout(location = 0) out vec4 outColor;

void main() {
    int mode = int(pc.params.x + 0.5);
    vec3 V = normalize(g.cameraPosTime.xyz - inWorldPos);
    vec3 L = normalize(g.sunDirIntensity.xyz);

    if (mode == 0) {
        // Curved transparent canopy glazing with Fresnel sky + cubemap reflection & crisp sun highlight!
        vec3 N = normalize(inNormal);
        if (!gl_FrontFacing) N = -N;
        float ndv = max(dot(N, V), 0.001);
        float fresnel = 0.06 + 0.90 * pow(1.0 - ndv, 4.0);
        vec3 R = reflect(-V, N);
        vec3 envRefl = (g.qualityParams.z >= 0.5) ? textureLod(uEnvCubemap, R, 0.25).rgb : EvalProceduralSky(R, false);
        vec3 H = normalize(V + L);
        float spec = pow(max(dot(N, H), 0.0), 180.0) * 3.2;
        vec3 col = mix(inColor.rgb * 0.25, envRefl, fresnel) + g.sunColorExposure.rgb * spec;
        float alpha = clamp(0.18 + fresnel * 0.68, 0.18, 0.88);
        outColor = vec4(ApplyAerialPerspective(col, inWorldPos), alpha);
        return;
    }

    if (mode == 1) {
        // Restrained high-RPM swept propeller motion-blur disk with a FAINT tip ring (no neon halo!)
        vec2 p = inUV * 2.0 - 1.0;
        float r = length(p);
        if (r > 1.0 || r < 0.18) discard;

        float ang = atan(p.y, p.x);
        float phase = pc.params.y;
        float streak = 0.74 + 0.26 * sin(ang * 3.0 + phase * 0.14) * (1.0 - smoothstep(0.55, 1.0, r));
        float innerFade = smoothstep(0.18, 0.30, r);
        float outerFade = 1.0 - smoothstep(0.93, 1.0, r);
        float tipRing = smoothstep(0.88, 0.92, r) * (1.0 - smoothstep(0.96, 0.99, r));

        float sunLit = 0.35 + 0.65 * max(abs(dot(normalize(inNormal), L)), 0.25);
        vec3 baseCol = vec3(0.05, 0.055, 0.06) * sunLit;
        vec3 tipCol  = inColor.rgb * (0.48 * sunLit); // Subtle painted tip ring, never glowing!
        vec3 col = mix(baseCol, tipCol, tipRing * 0.75);
        float alpha = pc.colorAlpha.a * innerFade * outerFade * (0.14 * streak + 0.11 * tipRing);
        outColor = vec4(ApplyAerialPerspective(col, inWorldPos), clamp(alpha, 0.0, 0.28));
        return;
    }

    if (mode == 3) {
        // Persistent local aircraft bullet hole / chipped aluminum / blast scorch decal!
        vec2 p = inUV * 2.0 - 1.0;
        float r = length(p);
        if (r > 1.0) discard;
        float scorchMode = pc.params.y;
        float coreHole = 1.0 - smoothstep(0.18, 0.34, r);
        float chipRing = smoothstep(0.28, 0.42, r) * (1.0 - smoothstep(0.55, 0.75, r));
        float sootHalo = 1.0 - smoothstep(0.25, 1.0, r);

        vec3 col = mix(vec3(0.04, 0.04, 0.045), vec3(0.75, 0.78, 0.80), chipRing * (1.0 - scorchMode * 0.85));
        col = mix(col, vec3(0.06, 0.055, 0.05), sootHalo * scorchMode);
        float alpha = max(coreHole * 0.95, max(chipRing * 0.75 * (1.0 - scorchMode * 0.6), sootHalo * (0.45 + 0.45 * scorchMode)));
        outColor = vec4(ApplyAerialPerspective(col, inWorldPos), alpha * pc.colorAlpha.a);
        return;
    }

    if (mode == 4) {
        // Expanding water impact foam ring & concentric ripples
        vec2 p = inUV * 2.0 - 1.0;
        float r = length(p);
        if (r > 1.0) discard;
        float ring1 = exp(-pow((r - 0.82) / 0.11, 2.0));
        float ring2 = exp(-pow((r - 0.52) / 0.09, 2.0)) * 0.55;
        float core  = (1.0 - smoothstep(0.0, 0.45, r)) * 0.45;
        float foam = clamp(ring1 + ring2 + core, 0.0, 1.0);
        vec3 col = g.sunColorExposure.rgb * 0.75 + g.skyHorizonColor.rgb * 0.45;
        outColor = vec4(ApplyAerialPerspective(col, inWorldPos), foam * inColor.a);
        return;
    }

    if (mode == 5) {
        // Glowing gun tracer streak / muzzle flash
        vec2 p = inUV * 2.0 - 1.0;
        float core = exp(-dot(p * vec2(2.6, 1.15), p * vec2(2.6, 1.15)));
        vec3 col = inColor.rgb * pc.params.y;
        float atten = exp(-inNormal.z * 2.2);
        outColor = vec4(col * atten, clamp(core * inColor.a, 0.0, 1.0));
        return;
    }

    // Mode 2: Soft volumetric billboard particles (smoke, explosions, rocket trail, water spray, dust, tire smoke)
    vec4 sprite = texture(uParticleTex, inUV);
    float alpha = sprite.a * inColor.a;
    if (alpha < 0.008) discard;

    vec2 screenUV = gl_FragCoord.xy / max(g.windAndScreen.xy, vec2(1.0));
    float sceneD = texture(uSceneDepth, screenUV).r;
    if (sceneD > 0.00001 && pc.params.z > 0.01) {
        vec4 sClip = g.invViewProj * vec4(screenUV * 2.0 - 1.0, sceneD, 1.0);
        vec3 sWorld = sClip.xyz / sClip.w;
        float distDiff = length(sWorld - g.cameraPosTime.xyz) - length(inWorldPos - g.cameraPosTime.xyz);
        alpha *= smoothstep(0.0, pc.params.z, distDiff);
    }

    float emissiveAmt = inNormal.x;
    float cloudSh = inNormal.y;
    float inCloud = inNormal.z;

    float sunBias = 0.55 + 0.45 * sprite.r;
    vec3 lit = inColor.rgb * (g.sunColorExposure.rgb * g.sunDirIntensity.w * 0.45 * sunBias * cloudSh +
                              g.skyHorizonColor.rgb * 0.38);
    lit += EvalDynamicFlashes(inWorldPos, vec3(0.0, 1.0, 0.0), inColor.rgb * 1.4);
    vec3 emissive = inColor.rgb * emissiveAmt;
    vec3 col = lit + emissive;

    if (inCloud > 0.05) {
        vec3 cloudFog = g.skyHorizonColor.rgb * 0.9;
        col = mix(col, cloudFog, clamp(inCloud * 0.55, 0.0, 0.65));
    }

    col = ApplyAerialPerspective(col, inWorldPos);
    outColor = vec4(col, clamp(alpha, 0.0, 1.0));
}
