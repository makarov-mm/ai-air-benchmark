#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uAlbedoMap;
layout(set = 1, binding = 1) uniform sampler2D uNormalMap;
layout(set = 1, binding = 2) uniform sampler2D uOrmMap;

layout(push_constant) uniform MeshPC {
    mat4 model;
    vec4 tintAndFlags;   // rgb = tint, w = emissive/damageFlash
    vec4 extraParams;    // x = uvScale, y = roughBias, z = windFlutter, w = mode (0=prop, 1=runway, 2=aircraft)
} pc;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUV;
layout(location = 4) in vec4 inColor;

layout(location = 0) out vec4 outColor;

float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.5);
    return fract(p.x * p.y);
}

float ValueNoise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(Hash21(i), Hash21(i + vec2(1, 0)), f.x),
               mix(Hash21(i + vec2(0, 1)), Hash21(i + vec2(1, 1)), f.x), f.y);
}

void main() {
    vec4 texAlb = texture(uAlbedoMap, inUV);
    vec3 orm = texture(uOrmMap, inUV).rgb;
    vec3 nMap = texture(uNormalMap, inUV).xyz * 2.0 - 1.0;

    vec3 N = normalize(inNormal);
    vec3 T = normalize(inTangent.xyz - N * dot(N, inTangent.xyz));
    vec3 B = cross(N, T) * inTangent.w;
    mat3 TBN = mat3(T, B, N);
    N = normalize(TBN * nMap);

    vec3 albedo = texAlb.rgb * inColor.rgb;
    float ao = orm.r;
    float roughness = clamp(orm.g + pc.extraParams.y, 0.06, 0.98);
    float metallic = clamp(orm.b, 0.0, 1.0);

    float viewDist = length(g.cameraPosTime.xyz - inWorldPos);

    // Isotropic world-space matte asphalt aggregate grain for Runway & Apron (crisp, realistic dry tarmac!)
    if (pc.extraParams.w > 0.5 && pc.extraParams.w < 1.5) {
        float closeFade = 1.0 - smoothstep(35.0, 260.0, viewDist);
        float grainFine  = ValueNoise2D(inWorldPos.xz * 9.5);
        float grainMicro = ValueNoise2D(inWorldPos.xz * 28.0);
        float grainPatch = ValueNoise2D(inWorldPos.xz * 0.14);
        float modVal = 0.93 + 0.08 * grainPatch + (grainFine - 0.5) * 0.10 * closeFade + (grainMicro - 0.5) * 0.08 * closeFade;
        albedo *= modVal;
        roughness = clamp(0.84 + (0.5 - grainPatch) * 0.12, 0.72, 0.96);

        // Subtle dry aggregate micro-bump normal (never wet/bumpy cobblestone!)
        float nx = (ValueNoise2D(inWorldPos.xz * 12.0 + vec2(0.12, 0.0)) - grainFine) * 0.045 * closeFade;
        float nz = (ValueNoise2D(inWorldPos.xz * 12.0 + vec2(0.0, 0.12)) - grainFine) * 0.045 * closeFade;
        N = normalize(vec3(nx, 1.0, nz));

        // Ground contact shadow beneath player aircraft wheels on runway/apron!
        vec2 dp = inWorldPos.xz - g.playerShadowInfo.xz;
        float hAbove = max(0.0, g.playerShadowInfo.y - inWorldPos.y);
        if (hAbove < 14.0) {
            float rad = 4.8 + hAbove * 0.45;
            float d = length(dp * vec2(0.85, 1.0));
            float contact = 1.0 - smoothstep(rad * 0.20, rad, d);
            float fade = 1.0 - smoothstep(1.5, 12.0, hAbove);
            ao *= (1.0 - contact * fade * 0.58);
        }
    }

    vec3 V = normalize(g.cameraPosTime.xyz - inWorldPos);
    vec3 L = normalize(g.sunDirIntensity.xyz);
    vec3 H = normalize(V + L);

    float shadow = SampleCascadedShadow(inWorldPos, N, viewDist);
    float cloudSh = EvalCloudShadow(inWorldPos);
    float vis = shadow * cloudSh;

    vec3 F0 = mix(vec3(0.04), albedo, metallic);
    float ndl = max(dot(N, L), 0.0);
    float ndv = max(dot(N, V), 0.001);

    float NDF = DistributionGGX(N, H, roughness);
    float G = GeometrySmith(N, V, L, roughness);
    vec3 F = FresnelSchlickRoughness(max(dot(H, V), 0.0), F0, roughness);

    vec3 spec = (NDF * G * F) / max(4.0 * ndv * ndl, 0.001);
    vec3 kD = (vec3(1.0) - F) * (1.0 - metallic);
    vec3 sunRadiance = g.sunColorExposure.rgb * g.sunDirIntensity.w;
    vec3 direct = (kD * albedo / PI + spec) * sunRadiance * ndl * vis;

    // Cool blue shadow fill + warm ground bounce + prefiltered dynamic cubemap IBL reflections!
    vec3 skyDiffuse = mix(vec3(0.11, 0.13, 0.14), vec3(0.24, 0.37, 0.62), N.y * 0.5 + 0.5);
    vec3 R = reflect(-V, N);
    float maxMip = 4.0;
    vec3 envSpec = textureLod(uEnvCubemap, R, roughness * maxMip).rgb;
    if (g.qualityParams.z < 0.5) {
        envSpec = EvalProceduralSky(R, false) * 0.62;
    }
    vec3 Fenv = FresnelSchlickRoughness(ndv, F0, roughness);
    vec3 kDenv = (vec3(1.0) - Fenv) * (1.0 - metallic);
    vec3 ambient = (kDenv * albedo * skyDiffuse * 0.62 + envSpec * Fenv * (1.0 - roughness * 0.42)) * ao;

    vec3 flashes = EvalDynamicFlashes(inWorldPos, N, albedo);
    vec3 emissive = (pc.tintAndFlags.w > 0.01) ? (albedo * pc.tintAndFlags.w) : vec3(0.0);

    vec3 color = direct + ambient + flashes + emissive;
    color = ApplyAerialPerspective(color, inWorldPos);
    outColor = vec4(color, 1.0);
}
