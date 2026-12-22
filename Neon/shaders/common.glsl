// Shared Global UBO and atmosphere/shadow/cloud helper functions for BREAKWATER
#ifndef BW_COMMON_GLSL
#define BW_COMMON_GLSL

#define MAX_FLASH_LIGHTS 8
#define MAX_CLOUD_CELLS  48

layout(set = 0, binding = 0) uniform GlobalUBO {
    mat4 viewProj;
    mat4 invViewProj;
    mat4 prevViewProj;
    mat4 view;
    mat4 proj;
    vec4 cameraPosTime;      // xyz = camera world pos, w = simTimeSec
    vec4 sunDirIntensity;    // xyz = unit dir TO sun, w = intensity
    vec4 sunColorExposure;   // rgb = warm sun color, w = exposure
    vec4 skyHorizonColor;    // rgb = horizon scatter color, w = haze density
    vec4 skyZenithColor;     // rgb = zenith sky color, w = aspect
    vec4 windAndScreen;      // xy = screenWidth, screenHeight; zw = wind world XZ
    vec4 qualityParams;      // x = shadowQual(0..2), y = cloudQual(0..2), z = reflQual(0..2), w = historyCut
    mat4 cascadeViewProj[4];
    vec4 cascadeSplits;      // view-space far split distances (meters)
    vec4 flashPosRad[MAX_FLASH_LIGHTS];
    vec4 flashColInt[MAX_FLASH_LIGHTS];
    vec4 cloudCells[MAX_CLOUD_CELLS];        // xyz = center at t=0, w = radiusXZ
    vec4 cloudCellHeights[MAX_CLOUD_CELLS];  // x = baseY, y = topY, z = density, w = seed
    ivec4 counts;            // x = flashCount, y = cloudCellCount, z = flags, w = frameIndex
    vec4 playerShadowInfo;   // xyz = player world pos, w = groundHeight under player
} g;

layout(set = 0, binding = 1) uniform sampler2DArrayShadow uShadowMap;
layout(set = 0, binding = 2) uniform samplerCube uEnvCubemap;
layout(set = 0, binding = 3) uniform sampler3D uCloudNoise3D;
layout(set = 0, binding = 4) uniform sampler2D uParticleTex;

const float PI = 3.14159265359;

// Procedural late-afternoon coastal archipelago sky radiance along ray dir
vec3 EvalProceduralSky(vec3 dir, bool includeSunDisk) {
    vec3 d = normalize(dir);
    vec3 sunDir = normalize(g.sunDirIntensity.xyz);
    float up = clamp(d.y, -0.25, 1.0);

    // Rich late-afternoon zenith-to-pale-coastal-horizon gradient
    float hFactor = pow(1.0 - clamp(max(up, 0.0), 0.0, 1.0), 3.4);
    vec3 sky = mix(g.skyZenithColor.rgb, g.skyHorizonColor.rgb, hFactor);

    // Warm golden afternoon scattering glow toward sun (azimuth 285, elev 22)
    float cosTheta = dot(d, sunDir);
    float mieForward = pow(max(cosTheta, 0.0), 6.0) * 0.46 + pow(max(cosTheta, 0.0), 42.0) * 0.85;
    vec3 warmScatter = vec3(1.12, 0.72, 0.36) * mieForward * (0.50 + 0.50 * hFactor);
    sky += warmScatter;

    if (d.y < 0.0) {
        vec3 seaRefl = vec3(0.05, 0.14, 0.21);
        sky = mix(sky, seaRefl, smoothstep(0.0, -0.18, d.y));
    }

    if (includeSunDisk) {
        float sunDisk = smoothstep(0.99945, 0.99982, cosTheta);
        float sunCorona = pow(max(cosTheta, 0.0), 420.0) * 4.2;
        sky += g.sunColorExposure.rgb * (sunDisk * 26.0 + sunCorona);
    }
    return max(sky, vec3(0.0));
}

// Aerial perspective atmospheric haze matching sky horizon
vec3 ApplyAerialPerspective(vec3 color, vec3 worldPos) {
    vec3 camToPos = worldPos - g.cameraPosTime.xyz;
    float dist = length(camToPos);
    vec3 dir = camToPos / max(dist, 0.001);

    float avgAlt = 0.5 * (g.cameraPosTime.y + worldPos.y);
    float altFalloff = exp(-max(avgAlt, 0.0) * 0.00045);
    float fogAmount = 1.0 - exp(-dist * 0.000038 * (0.50 + 0.50 * altFalloff));
    fogAmount = clamp(fogAmount, 0.0, 0.88);

    vec3 fogColor = EvalProceduralSky(vec3(dir.x, max(dir.y, 0.02), dir.z), false);
    return mix(color, fogColor, fogAmount);
}

// Evaluate coarse cloud macro envelope (identical macro cells to CPU World::SampleCloudDensity!)
float SampleCloudMacro(vec3 worldPos, float timeSec, out float outHeightFrac) {
    outHeightFrac = 0.5;
    if (worldPos.y < 640.0 || worldPos.y > 2180.0) return 0.0;

    vec3 adv = worldPos;
    adv.x -= g.windAndScreen.z * timeSec;
    adv.z -= g.windAndScreen.w * timeSec;

    // Keep immediate airfield overhead clear
    float rDist = length(worldPos.xz);
    float clearFade = smoothstep(1200.0, 1600.0, rDist);
    if (clearFade <= 0.001) return 0.0;

    float maxMacro = 0.0;
    int cnt = min(g.counts.y, MAX_CLOUD_CELLS);
    for (int i = 0; i < cnt; ++i) {
        vec4 cell = g.cloudCells[i];
        vec4 hinfo = g.cloudCellHeights[i];
        if (adv.y < hinfo.x || adv.y > hinfo.y) continue;
        vec2 d = adv.xz - cell.xz;
        float r2 = dot(d, d);
        float R = cell.w;
        if (r2 >= R * R) continue;

        float hNorm = (adv.y - hinfo.x) / max(1.0, (hinfo.y - hinfo.x));
        // Cumulus cauliflower silhouette: broad flat condensation base, billowing dome turrets above
        float horizScale = 1.0 - 0.45 * pow(hNorm, 1.8);
        float radialNorm = sqrt(r2) / (R * max(0.30, horizScale));
        if (radialNorm >= 1.0) continue;

        float radialShape = 1.0 - radialNorm * radialNorm;
        float vertShape = smoothstep(0.0, 0.16, hNorm) * (1.0 - smoothstep(0.55, 1.0, hNorm));
        float m = radialShape * vertShape * hinfo.z;
        if (m > maxMacro) {
            maxMacro = m;
            outHeightFrac = hNorm;
        }
    }
    return maxMacro * clearFade;
}

// Richly sculpted multi-octave Worley/cauliflower 3D cumulus density!
float SampleCloudDensityDetailed(vec3 worldPos, float timeSec, out float outHFrac) {
    float macro = SampleCloudMacro(worldPos, timeSec, outHFrac);
    if (macro <= 0.025) return 0.0;

    vec3 adv = worldPos;
    adv.x -= g.windAndScreen.z * timeSec;
    adv.z -= g.windAndScreen.w * timeSec;

    // Domain-warp turbulence breaks smooth ellipsoidal shapes into organic billowing cloud towers!
    vec4 warpN = texture(uCloudNoise3D, adv * 0.00055);
    vec3 warped = adv + (warpN.rgb - 0.5) * 320.0;

    // 3 scales of 3D Worley billow lobes (macro turrets + medium cauliflower + wispy fine edge erosion)
    vec4 nBase = texture(uCloudNoise3D, warped * 0.00088);
    vec4 nMid  = texture(uCloudNoise3D, warped * 0.0024 + vec3(0.27, 0.41, 0.13));
    vec4 nFine = texture(uCloudNoise3D, adv    * 0.0062 + vec3(0.71, 0.19, 0.53));

    float billow = nBase.r * 0.52 + nBase.g * 0.24 + nMid.g * 0.16 + nFine.b * 0.08;
    // Carve aggressively near cloud edges & turrets while keeping dense sunlit cores
    float edgeMask = 1.0 - clamp(macro * 1.15, 0.0, 1.0);
    float carved = macro - (1.0 - billow) * (0.58 + 0.28 * edgeMask);
    // Fine fluffy edge erosion wisps
    carved -= (1.0 - nFine.b) * 0.14 * (0.35 + 0.65 * outHFrac);
    return clamp(carved * 2.85, 0.0, 1.0);
}

// Fast moving cloud shadow projected onto terrain, runway & ocean
float EvalCloudShadow(vec3 worldPos) {
    vec3 sunDir = normalize(g.sunDirIntensity.xyz);
    if (sunDir.y < 0.08) return 1.0;
    float t1 = (840.0 - worldPos.y) / sunDir.y;
    float t2 = (1320.0 - worldPos.y) / sunDir.y;
    if (t2 <= 0.0) return 1.0;
    float hf1, hf2;
    float d1 = SampleCloudMacro(worldPos + sunDir * max(0.0, t1), g.cameraPosTime.w, hf1);
    float d2 = SampleCloudMacro(worldPos + sunDir * t2, g.cameraPosTime.w, hf2);
    float d = max(d1, d2);
    return mix(1.0, 0.45, clamp(d * 1.25, 0.0, 1.0));
}

// Filtered 4-cascade PCF shadow lookup
float SampleCascadedShadow(vec3 worldPos, vec3 worldNormal, float viewDist) {
    int cascade = 3;
    if (viewDist < g.cascadeSplits.x) cascade = 0;
    else if (viewDist < g.cascadeSplits.y) cascade = 1;
    else if (viewDist < g.cascadeSplits.z) cascade = 2;

    if (viewDist > g.cascadeSplits.w) return 1.0;

    float biasScale = (cascade == 0) ? 0.045 : (cascade == 1 ? 0.16 : (cascade == 2 ? 0.52 : 1.5));
    vec3 sunDir = normalize(g.sunDirIntensity.xyz);
    float ndl = max(dot(worldNormal, sunDir), 0.0);
    vec3 biasedPos = worldPos + worldNormal * (biasScale * (1.1 - 0.65 * ndl)) + sunDir * (biasScale * 0.25);

    vec4 sc = g.cascadeViewProj[cascade] * vec4(biasedPos, 1.0);
    vec3 projCoords = sc.xyz / sc.w;
    vec2 uv = projCoords.xy * 0.5 + 0.5;
    float depthRef = projCoords.z;

    if (uv.x <= 0.002 || uv.x >= 0.998 || uv.y <= 0.002 || uv.y >= 0.998 || depthRef <= 0.0 || depthRef >= 1.0) {
        return 1.0;
    }

    vec2 texelSize = 1.0 / vec2(textureSize(uShadowMap, 0).xy);
    float sum = 0.0;
    int qual = int(g.qualityParams.x + 0.5);
    if (qual >= 1) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                sum += texture(uShadowMap, vec4(uv + vec2(dx, dy) * texelSize * 1.15, float(cascade), depthRef));
            }
        }
        sum /= 9.0;
    } else {
        sum = texture(uShadowMap, vec4(uv, float(cascade), depthRef));
    }

    float edgeFade = smoothstep(g.cascadeSplits.w * 0.85, g.cascadeSplits.w, viewDist);
    return mix(sum, 1.0, edgeFade);
}

// Dynamic explosion flash illumination
vec3 EvalDynamicFlashes(vec3 worldPos, vec3 N, vec3 albedo) {
    vec3 total = vec3(0.0);
    int cnt = min(g.counts.x, MAX_FLASH_LIGHTS);
    for (int i = 0; i < cnt; ++i) {
        vec3 toL = g.flashPosRad[i].xyz - worldPos;
        float dist = length(toL);
        float rad = g.flashPosRad[i].w;
        if (dist >= rad || rad <= 0.01) continue;
        vec3 L = toL / max(dist, 0.001);
        float atten = pow(1.0 - dist / rad, 2.0);
        float ndl = max(dot(N, L), 0.15);
        total += albedo * g.flashColInt[i].rgb * (g.flashColInt[i].w * atten * ndl * 0.42);
    }
    return total;
}

float DistributionGGX(vec3 N, vec3 H, float roughness) {
    float a = roughness * roughness;
    float a2 = a * a;
    float ndh = max(dot(N, H), 0.0);
    float denom = (ndh * ndh * (a2 - 1.0) + 1.0);
    return a2 / max(PI * denom * denom, 1e-6);
}

float GeometrySchlickGGX(float ndv, float roughness) {
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return ndv / max(ndv * (1.0 - k) + k, 1e-6);
}

float GeometrySmith(vec3 N, vec3 V, vec3 L, float roughness) {
    return GeometrySchlickGGX(max(dot(N, V), 0.0), roughness) *
           GeometrySchlickGGX(max(dot(N, L), 0.0), roughness);
}

vec3 FresnelSchlickRoughness(float cosTheta, vec3 F0, float roughness) {
    return F0 + (max(vec3(1.0 - roughness), F0) - F0) * pow(clamp(1.0 - cosTheta, 0.0, 1.0), 5.0);
}

#endif
