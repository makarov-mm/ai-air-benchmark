#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inLocalPos;
layout(location = 2) in vec3 inNormal;
layout(location = 3) in vec4 inTangent;
layout(location = 4) in vec2 inUv;
layout(location = 5) in vec4 inColor;
layout(location = 6) in vec4 inPbr;

layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform SceneUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 invViewProj;
    mat4 prevViewProj;
    mat4 shadowViewProj[3];
    vec4 shadowSplits;
    vec4 cameraPosTime;
    vec4 sunDirIntensity;
    vec4 sunColorExposure;
    vec4 skyHorizonColor;
    vec4 skyZenithColor;
    vec4 viewportParams;
    vec4 qualityParams;
    vec4 wheelContactWorld[3];
    vec4 flashLightPosRadius[8];
    vec4 flashLightColorIntensity[8];
} ubo;

layout(set = 0, binding = 1) uniform sampler2D uAlbedoTex;
layout(set = 0, binding = 2) uniform sampler2D uNormalTex;
layout(set = 0, binding = 3) uniform sampler2D uPbrTex;
layout(set = 0, binding = 4) uniform sampler2DArrayShadow uShadowCascades;
layout(set = 0, binding = 5) uniform samplerCube uEnvCubemap;

layout(set = 0, binding = 6) uniform DecalUBO {
    vec4 decals[128]; // xyz = localPos, w = packed (radius + scorch * 10.0)
} uDecals;

layout(push_constant) uniform ObjectPush {
    mat4 model;
    vec4 tintAndMode;    // xyz = tint, w = alphaMul
    vec4 customParams;   // x = envReflectScale, y = propAngleRad, z = decalStart, w = decalCount
} pc;

const float PI = 3.14159265359;

// Fast 2D hash & value noise for procedural distance terrain & cloud shadow modulation
float Hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float ValueNoise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = Hash21(i);
    float b = Hash21(i + vec2(1.0, 0.0));
    float c = Hash21(i + vec2(0.0, 1.0));
    float d = Hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

float Fbm2D(vec2 p) {
    float s = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; ++i) {
        s += a * ValueNoise2D(p);
        p *= 2.05;
        a *= 0.5;
    }
    return s / 0.875;
}

// Evaluate moving cloud shadow projected onto worldPos along sunDir
float SampleCloudShadow(vec3 worldPos, vec3 sunDir) {
    if (worldPos.y > 1650.0) return 1.0;
    float tHit = (950.0 - worldPos.y) / max(sunDir.y, 0.12);
    vec3 cloudSamplePos = worldPos + sunDir * max(0.0, tHit);

    float advX = cloudSamplePos.x;
    float advZ = cloudSamplePos.z - ubo.skyZenithColor.w * ubo.cameraPosTime.w;

    // Clear opening over home runway
    float rwyDist = length(vec2(cloudSamplePos.x / 950.0, (-cloudSamplePos.z) / 1350.0));
    float rwyClear = smoothstep(0.70, 1.25, rwyDist);
    if (rwyClear <= 0.01) return 1.0;

    float east = advX;
    float north = -advZ;
    float westBoost = 0.42 * smoothstep(1.25, 0.25, length(vec2((east + 1350.0) / 1350.0, (north - 3400.0) / 1850.0)));
    float eastBoost = 0.45 * smoothstep(1.25, 0.25, length(vec2((east - 1450.0) / 1250.0, (north - 6350.0) / 1650.0)));
    float macro = Fbm2D(vec2(advX, advZ) * 0.00045);
    float cov = clamp((macro + westBoost + eastBoost - 0.54) * 2.1, 0.0, 1.0) * rwyClear;
    return 1.0 - cov * ubo.skyHorizonColor.w;
}

float SampleCascadedShadow(vec3 worldPos, vec3 N, vec3 L) {
    float viewDist = length(worldPos - ubo.cameraPosTime.xyz);
    int cascade = 2;
    if (viewDist < ubo.shadowSplits.x) cascade = 0;
    else if (viewDist < ubo.shadowSplits.y) cascade = 1;
    else if (viewDist > ubo.shadowSplits.z) return 1.0;

    float normalBiasScale = (cascade == 0) ? 0.035 : ((cascade == 1) ? 0.14 : 0.48);
    float ndotl = clamp(dot(N, L), 0.0, 1.0);
    vec3 biasedPos = worldPos + N * (normalBiasScale * (1.15 - 0.65 * ndotl));

    vec4 sc = ubo.shadowViewProj[cascade] * vec4(biasedPos, 1.0);
    vec3 projCoords = sc.xyz / max(sc.w, 1e-6);
    vec2 uv = projCoords.xy * 0.5 + 0.5;
    if (uv.x < 0.002 || uv.x > 0.998 || uv.y < 0.002 || uv.y > 0.998 || projCoords.z < 0.0 || projCoords.z > 1.0) {
        return 1.0;
    }

    float depthBias = (cascade == 0) ? 0.00045 : ((cascade == 1) ? 0.0009 : 0.0016);
    float refZ = projCoords.z - depthBias;

    // 3x3 rotated Poisson/PCF filter
    vec2 texelSize = vec2(1.0 / 2048.0);
    float sum = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            sum += texture(uShadowCascades, vec4(uv + vec2(x, y) * texelSize, float(cascade), refZ));
        }
    }
    return mix(1.0, sum / 9.0, ubo.shadowSplits.w);
}

float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float NdotH = max(dot(N, H), 0.0);
    float NdotH2 = NdotH * NdotH;
    float denom = (NdotH2 * (a2 - 1.0) + 1.0);
    return a2 / max(PI * denom * denom, 1e-6);
}

float GeometrySchlickGGX(float NdotV, float roughness) {
    float r = (roughness + 1.0);
    float k = (r * r) / 8.0;
    return NdotV / max(NdotV * (1.0 - k) + k, 1e-6);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
           GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 FresnelSchlick(float cosTheta, vec3 F0) {
    return F0 + (1.0 - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

vec3 FresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

void main() {
    vec3 V = normalize(ubo.cameraPosTime.xyz - inWorldPos);
    vec3 L = normalize(ubo.sunDirIntensity.xyz);

    // Special mode: High-RPM Swept Propeller Blur Disk (inPbr.z == 2.0)
    if (abs(inPbr.z - 2.0) < 0.1) {
        float rNorm = clamp(inUv.x, 0.0, 1.0);
        float theta = inUv.y * 2.0 * PI;
        // Subtle 3-blade harmonic modulation without reverse-looking aliasing + faint painted tip ring!
        float sweepWave = 0.82 + 0.18 * cos(theta * 3.0 - pc.customParams.y * 2.0);
        float radialAlpha = smoothstep(0.16, 0.32, rNorm) * (1.0 - 0.45 * smoothstep(0.45, 0.92, rNorm));
        float tipRing = smoothstep(0.90, 0.955, rNorm) * smoothstep(1.00, 0.97, rNorm);

        vec3 bladeShade = vec3(0.08, 0.09, 0.10) * (0.45 + 0.55 * max(dot(normalize(inNormal), L), 0.2));
        vec3 col = mix(bladeShade, inColor.rgb * 0.90, tipRing * 0.75);
        float alpha = clamp((radialAlpha * 0.12 * sweepWave + tipRing * 0.11) * pc.tintAndMode.a, 0.0, 0.35);
        outColor = vec4(col, alpha);
        return;
    }

    vec3 baseAlbedo = inColor.rgb;
    float metallic = clamp(inPbr.x, 0.0, 1.0);
    float roughness = clamp(inPbr.y, 0.05, 1.0);
    float ao = clamp(inPbr.w, 0.0, 1.0);
    vec3 N = normalize(inNormal);

    float atlasBlend = clamp(inPbr.z, 0.0, 1.0);
    if (atlasBlend > 0.01 && inPbr.z < 1.5) {
        vec3 texAlbedo = texture(uAlbedoTex, inUv).rgb;
        vec3 texPbr = texture(uPbrTex, inUv).rgb;
        vec3 texN = texture(uNormalTex, inUv).xyz * 2.0 - 1.0;

        baseAlbedo = mix(baseAlbedo, baseAlbedo * texAlbedo, atlasBlend);
        metallic = mix(metallic, texPbr.r, atlasBlend);
        roughness = mix(roughness, texPbr.g, atlasBlend);
        ao *= mix(1.0, texPbr.b, atlasBlend);

        vec3 T = normalize(inTangent.xyz - N * dot(N, inTangent.xyz));
        vec3 B = cross(N, T) * inTangent.w;
        mat3 TBN = mat3(T, B, N);
        N = normalize(mix(N, TBN * texN, atlasBlend * 0.85));
    } else if (inPbr.z < 0.01) {
        // Distance-dependent procedural terrain micro/macro detail without repeating tile edges!
        float dist = length(inWorldPos - ubo.cameraPosTime.xyz);
        float nearFade = 1.0 - smoothstep(40.0, 550.0, dist);
        if (nearFade > 0.01) {
            float detailN = Fbm2D(inWorldPos.xz * 0.45) - 0.5;
            baseAlbedo *= (1.0 + detailN * 0.16 * nearFade);
            roughness = clamp(roughness + detailN * 0.08 * nearFade, 0.25, 0.98);
        }
        float midDetail = Fbm2D(inWorldPos.xz * 0.045) - 0.5;
        baseAlbedo *= (1.0 + midDetail * 0.12);
    }

    // Persistent Local Bullet Holes, Chipped Paint & Scorch Decals on Aircraft & Detached Debris!
    int decalStart = int(pc.customParams.z + 0.5);
    int decalCount = int(pc.customParams.w + 0.5);
    for (int i = 0; i < decalCount; ++i) {
        vec4 d = uDecals.decals[decalStart + i];
        float radius = fract(d.w);
        if (radius < 0.001) radius = 0.13;
        float scorch = floor(d.w) * 0.1;
        float distLocal = length(inLocalPos - d.xyz);
        if (distLocal < radius * 2.2) {
            float holeCore = smoothstep(radius * 0.38, radius * 0.18, distLocal);
            float metalChipRim = smoothstep(radius * 0.65, radius * 0.42, distLocal) * (1.0 - holeCore);
            float sootHalo = smoothstep(radius * 2.1, radius * 0.35, distLocal) * clamp(scorch, 0.2, 1.0);

            baseAlbedo = mix(baseAlbedo, vec3(0.05, 0.045, 0.04), sootHalo * 0.78);
            roughness = mix(roughness, 0.88, sootHalo * 0.7);
            // Bright chipped aluminum rim around bullet hole!
            baseAlbedo = mix(baseAlbedo, vec3(0.76, 0.78, 0.80), metalChipRim * 0.85);
            metallic = mix(metallic, 0.92, metalChipRim * 0.85);
            roughness = mix(roughness, 0.25, metalChipRim * 0.85);
            // Dark punctured interior hole
            baseAlbedo = mix(baseAlbedo, vec3(0.015, 0.015, 0.018), holeCore);
            ao *= (1.0 - 0.85 * holeCore);
        }
    }

    // Contact shadows directly under wheels on runway/apron
    float contactOcclusion = 1.0;
    for (int w = 0; w < 3; ++w) {
        float cr = ubo.wheelContactWorld[w].w;
        if (cr > 0.01) {
            vec3 dVec = inWorldPos - ubo.wheelContactWorld[w].xyz;
            // Elliptical contact shadow stretched slightly along wheel footprint
            float dEllip = length(vec3(dVec.x * 1.15, dVec.y * 2.5, dVec.z * 0.85)) / cr;
            contactOcclusion *= mix(0.22, 1.0, smoothstep(0.35, 1.35, dEllip));
        }
    }
    ao *= contactOcclusion;

    // Shadows (3-Cascade PCF * Moving Cloud Shadow)
    float csmShadow = SampleCascadedShadow(inWorldPos, N, L);
    float cloudShadow = SampleCloudShadow(inWorldPos, L);
    float shadow = csmShadow * cloudShadow;

    // Cook-Torrance GGX Direct Sun Illumination
    vec3 H = normalize(V + L);
    vec3 F0 = mix(vec3(0.04), baseAlbedo, metallic);
    float NdotL = max(dot(N, L), 0.0);
    float NdotV = max(dot(N, V), 1e-4);

    float NDF = DistributionGGX(N, H, roughness);
    float G = GeometrySmith(N, V, L, roughness);
    vec3 F = FresnelSchlick(max(dot(H, V), 0.0), F0);

    vec3 numerator = NDF * G * F;
    float denominator = 4.0 * NdotV * NdotL + 1e-5;
    vec3 specular = numerator / denominator;

    vec3 kS = F;
    vec3 kD = (vec3(1.0) - kS) * (1.0 - metallic);
    vec3 sunRadiance = ubo.sunColorExposure.xyz * ubo.sunDirIntensity.w;
    vec3 directLo = (kD * baseAlbedo / PI + specular) * sunRadiance * NdotL * shadow;

    // Dynamic Point Flash Lights (explosions, rocket launches, gunfire)
    for (int f = 0; f < 8; ++f) {
        float fInt = ubo.flashLightColorIntensity[f].w;
        float fRad = ubo.flashLightPosRadius[f].w;
        if (fInt > 0.01 && fRad > 0.1) {
            vec3 toLight = ubo.flashLightPosRadius[f].xyz - inWorldPos;
            float d = length(toLight);
            if (d < fRad) {
                vec3 fL = toLight / max(d, 0.05);
                float atten = pow(1.0 - d / fRad, 2.0) / (1.0 + 0.08 * d * d);
                float fNdotL = max(dot(N, fL), 0.0);
                directLo += baseAlbedo * ubo.flashLightColorIntensity[f].xyz * (fInt * atten * fNdotL);
            }
        }
    }

    // Hemisphere Sky & Ground Diffuse + Roughness-Prefiltered Dynamic Cubemap Specular Reflection!
    float hemi = N.y * 0.5 + 0.5;
    vec3 skyDiffuse = mix(vec3(0.11, 0.13, 0.14), ubo.skyZenithColor.xyz * 0.52 + ubo.skyHorizonColor.xyz * 0.36, hemi);
    vec3 F_ibl = FresnelSchlickRoughness(NdotV, F0, roughness);
    vec3 kD_ibl = (1.0 - F_ibl) * (1.0 - metallic);
    vec3 diffuseAmbient = kD_ibl * baseAlbedo * skyDiffuse * ao;

    vec3 R = reflect(-V, N);
    float maxMip = max(0.0, ubo.qualityParams.y - 1.0);
    vec3 envPrefiltered = textureLod(uEnvCubemap, R, roughness * maxMip).rgb;
    float envScale = pc.customParams.x;
    vec3 specAmbient = envPrefiltered * (F_ibl * (1.0 - roughness * 0.45)) * ao * envScale;

    vec3 color = directLo + diffuseAmbient + specAmbient;

    // Self-emissive elements (navigation lights, glowing lighthouse lantern, tracers where color > 1.0)
    vec3 emissive = max(inColor.rgb - vec3(1.0), vec3(0.0));
    color += emissive * 2.2;

    // Transparent Canopy Glazing Fresnel boost so glass reflects sky while revealing cockpit & pilot underneath!
    float outAlpha = inColor.a;
    if (outAlpha < 0.92) {
        float glassFresnel = 0.16 + 0.78 * pow(1.0 - NdotV, 4.0);
        color = envPrefiltered * glassFresnel + specular * sunRadiance * shadow;
        outAlpha = clamp(max(outAlpha, glassFresnel * 0.85), 0.18, 0.95);
    }

    // Pale Afternoon Atmospheric Perspective Haze + In-Cloud Visibility Attenuation
    float distCam = length(inWorldPos - ubo.cameraPosTime.xyz);
    float hazeAmount = 1.0 - exp(-distCam * 0.000042);
    vec3 hazeColor = mix(ubo.skyHorizonColor.xyz, ubo.sunColorExposure.xyz * 0.85,
                         pow(max(dot(-V, L), 0.0), 4.0) * 0.35);
    color = mix(color, hazeColor, clamp(hazeAmount, 0.0, 0.88));

    // Inside a cloud: nearby player aircraft stays sharp, distant silhouettes attenuate gradually!
    float inCloud = clamp(ubo.qualityParams.w, 0.0, 1.0);
    if (inCloud > 0.001) {
        float cloudFog = 1.0 - exp(-max(0.0, distCam - 22.0) * (0.0042 * inCloud));
        vec3 cloudVeil = mix(vec3(0.64, 0.69, 0.76), vec3(0.96, 0.90, 0.82), 0.48);
        color = mix(color, cloudVeil, clamp(cloudFog, 0.0, 0.90));
    }

    outColor = vec4(color, outAlpha);
}
