// BREAKWATER - shared GLSL: frame constants, sky, atmosphere, shadows, surface lighting, cloud compositing.
//
// Spaces: "rel" is world space relative to the camera position (world = rel + u.camPos.xyz).
// World axes: +X east, +Y up, +Z south. Clip space is Vulkan style with reversed Z (near = 1, far = 0).

layout(set = 0, binding = 0, std140) uniform FrameUbo {
    mat4 viewProj;       // rel -> clip
    mat4 invViewProj;    // clip -> rel
    mat4 prevViewProj;   // previous frame: (world - prevCamPos) -> clip
    mat4 shadowMat[4];   // rel -> shadow clip, one per cascade
    vec4 camPos;         // xyz, w = simulation time
    vec4 prevCamPos;     // xyz, w = frame index
    vec4 camForward;     // xyz, w = near plane distance
    vec4 sunDir;         // xyz (toward the sun), w = unused
    vec4 sunColor;       // rgb, w = exposure multiplier
    vec4 skyZenith;      // rgb
    vec4 skyHorizon;     // rgb
    vec4 groundColor;    // rgb (bounce light)
    vec4 fogParams;      // x density at sea level, y height falloff, z max opacity, w sun scatter
    vec4 viewport;       // w, h, 1/w, 1/h
    vec4 cascadeSplits;  // far distance of each cascade (view depth)
    vec4 shadowParams;   // x 1/allocated size, y cascade count, z shadows enabled, w used fraction of the map
    vec4 terrainFine;    // originX, originZ, extent, size (samples)
    vec4 terrainCoarse;  // originX, originZ, extent, size (samples)
    vec4 heightCode;     // x min height, y height range
    vec4 weatherParams;  // x, z offset of the advected weather map, z = 1/extent, w = cloud time
    vec4 cloudParams;    // x base min, y top max, z extinction, w march steps
    vec4 windParams;     // xz wind velocity, z speed, w unused
    vec4 misc;           // x env mip count, y cloud rt valid, z quality flags, w aspect
    vec4 lights[8];      // xyz rel position, w radius
    vec4 lightColors[8]; // rgb, w unused
    vec4 marks[24];      // xyz world position, w radius
    vec4 markInfo[24];   // x age, y kind (0 scorch, 1 foam ring, 2 ripple), z active
    vec4 paved[8];       // cx, cz, hx, hz (world)
    vec4 pavedInfo[8];   // x kind (0 runway, 1 taxiway, 2 apron), y active
    vec4 digitRects[4];  // font atlas rectangles (u0, v0, u1, v1) for the runway numerals 3, 6, 1, 8
    vec4 occPos[5];      // aircraft close to the ground: xyz world position, w = strength
    vec4 occRight[5];    // xyz right axis, w = half span
    vec4 occForward[5];  // xyz forward axis, w = half length
} u;

layout(set = 0, binding = 1) uniform sampler2DArrayShadow uShadowMap;
layout(set = 0, binding = 2) uniform samplerCube uEnvMap;
layout(set = 0, binding = 3) uniform sampler2D uCloudColor;   // rgb scattered light, a transmittance
layout(set = 0, binding = 4) uniform sampler2D uCloudDepth;   // r front distance, g back distance
layout(set = 0, binding = 5) uniform sampler2D uWeather;      // r coverage, g top, b base
layout(set = 0, binding = 6) uniform sampler2D uHeightFine;
layout(set = 0, binding = 7) uniform sampler2D uHeightCoarse;
layout(set = 0, binding = 8) uniform sampler2D uFeature;      // r road, g field tone, b forest, a bare ground
layout(set = 0, binding = 9) uniform sampler2D uShadowFine;   // terrain shadow height
layout(set = 0, binding = 10) uniform sampler2D uShadowCoarse;
layout(set = 0, binding = 11) uniform sampler2D uNoise;       // tiling RGBA noise
layout(set = 0, binding = 12) uniform sampler3D uCloudNoise;  // low frequency cloud shapes
layout(set = 0, binding = 13) uniform sampler3D uCloudDetail; // erosion detail
layout(set = 0, binding = 14) uniform sampler2D uFont;        // signed distance font atlas

const float PI = 3.14159265358979;
const float SEA_LEVEL = 0.0;

float saturate(float v) { return clamp(v, 0.0, 1.0); }
vec3 saturate(vec3 v) { return clamp(v, vec3(0.0), vec3(1.0)); }
float sqr(float v) { return v * v; }
float luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// ---- Hash helpers (integer mixing with constants taken from the fractional parts of square roots) ----
uint hashU(uint x) {
    x ^= x >> 15;
    x *= 0x6A09E667u;
    x ^= x >> 13;
    x *= 0xBB67AE85u;
    x ^= x >> 16;
    return x;
}
float hashToUnit(uint h) { return float(h >> 8) * (1.0 / 16777216.0); }
// Hash of an integer lattice point (the input is floored).
float hash12(vec2 p) {
    ivec2 q = ivec2(floor(p));
    return hashToUnit(hashU(uint(q.x) ^ hashU(uint(q.y) + 0x3C6EF373u)));
}
float hash13(vec3 p) {
    ivec3 q = ivec3(floor(p));
    return hashToUnit(hashU(uint(q.x) ^ hashU(uint(q.y) + 0x3C6EF373u) ^ hashU(uint(q.z) + 0xA54FF53Bu)));
}

// ---- Sky ------------------------------------------------------------------------------------------
vec3 skyBase(vec3 dir) {
    float mu = dot(dir, u.sunDir.xyz);
    float h = max(dir.y, 0.0);
    float horizonWeight = pow(1.0 - h, 4.0);
    vec3 col = mix(u.skyZenith.rgb, u.skyHorizon.rgb, horizonWeight);
    // Late afternoon warmth near the horizon on the sun side.
    float sunSide = pow(max(mu, 0.0), 3.0);
    col += vec3(0.95, 0.50, 0.18) * sunSide * horizonWeight * 0.85;
    // Forward scattering glow around the sun.
    float g = 0.80;
    float phase = (1.0 - g * g) / pow(1.0 + g * g - 2.0 * g * mu, 1.5);
    col += u.sunColor.rgb * phase * 0.012;
    // Slight darkening toward the anti-solar zenith.
    col *= 1.0 - 0.18 * pow(max(-mu, 0.0), 2.0) * (1.0 - horizonWeight);
    if (dir.y < 0.0) {
        // Below the horizon: hazy sea toward the far distance.
        vec3 seaHaze = mix(u.skyHorizon.rgb, vec3(0.05, 0.13, 0.19), 0.72) + vec3(0.9, 0.5, 0.2) * sunSide * 0.12;
        vec3 horizonCol = mix(u.skyZenith.rgb, u.skyHorizon.rgb, 1.0) + vec3(0.95, 0.50, 0.18) * sunSide * 0.85;
        col = mix(horizonCol, seaHaze, smoothstep(0.0, -0.06, dir.y));
    }
    return col;
}

vec3 sunDisk(vec3 dir) {
    float mu = dot(dir, u.sunDir.xyz);
    // Angular radius of about 0.5 degrees with a soft limb.
    float disk = smoothstep(0.99990, 0.99997, mu);
    float corona = pow(max(mu, 0.0), 2600.0) * 0.6;
    return u.sunColor.rgb * (disk * 28.0 + corona * 2.0);
}

// ---- Atmosphere ------------------------------------------------------------------------------------
// Exponential height fog integrated analytically along the view ray.
float fogTransmittance(vec3 rel) {
    float dist = length(rel);
    float y0 = u.camPos.y;
    float y1 = u.camPos.y + rel.y;
    float k = u.fogParams.y;
    float dy = y1 - y0;
    float avg = abs(dy) > 1.0 ? (exp(-k * y0) - exp(-k * y1)) / (k * dy) : exp(-k * y0);
    float tau = u.fogParams.x * dist * max(avg, 0.0);
    return max(exp(-tau), 1.0 - u.fogParams.z);
}

vec3 fogColor(vec3 dir) {
    float mu = dot(dir, u.sunDir.xyz);
    vec3 base = mix(u.skyHorizon.rgb, u.skyZenith.rgb, 0.25 + 0.35 * saturate(dir.y * 2.0));
    return base + vec3(1.0, 0.62, 0.30) * pow(max(mu, 0.0), 5.0) * u.fogParams.w;
}

vec3 applyFog(vec3 color, vec3 rel) {
    float t = fogTransmittance(rel);
    return color * t + fogColor(normalize(rel)) * (1.0 - t);
}

// ---- Clouds: compositing of the sampled cloud layer onto a surface at a given distance ---------------
vec4 cloudSample(vec2 screenUv, float dist) {
    vec4 c = texture(uCloudColor, screenUv);
    vec2 d = texture(uCloudDepth, screenUv).rg;
    float f = saturate((dist - d.x) / max(d.y - d.x, 1.0));
    float t = pow(max(c.a, 1e-4), f);
    vec3 s = c.rgb * (1.0 - t) / max(1.0 - c.a, 1e-4);
    return vec4(s, t);
}

vec3 applyClouds(vec3 color, vec2 screenUv, float dist) {
    if (u.misc.y < 0.5) return color;
    vec4 c = cloudSample(screenUv, dist);
    return color * c.a + c.rgb;
}

// ---- Weather / cloud layout (shared with the CPU side) ----------------------------------------------
vec3 weatherAt(vec2 xz) {
    vec2 uv = (xz - u.weatherParams.xy) * u.weatherParams.z + 0.5;
    return texture(uWeather, uv).rgb;
}

// Soft shadow of the cloud layer on a point (the sun ray is intersected with the middle of the layer).
float cloudShadow(vec3 world) {
    vec3 L = u.sunDir.xyz;
    float mid = 1150.0;
    if (world.y > mid) return 1.0;
    float t = (mid - world.y) / max(L.y, 0.05);
    vec3 w = weatherAt(world.xz + L.xz * t);
    float cover = smoothstep(0.28, 0.75, w.r);
    return 1.0 - 0.62 * cover;
}

// ---- Terrain height field ---------------------------------------------------------------------------
float decodeHeight(float v) { return u.heightCode.x + v * u.heightCode.y; }

vec2 fineUv(vec2 xz) { return (xz - u.terrainFine.xy) / u.terrainFine.z * (1.0 - 1.0 / u.terrainFine.w) + 0.5 / u.terrainFine.w; }
vec2 coarseUv(vec2 xz) { return (xz - u.terrainCoarse.xy) / u.terrainCoarse.z * (1.0 - 1.0 / u.terrainCoarse.w) + 0.5 / u.terrainCoarse.w; }

// Blend weight of the fine map (1 well inside the fine region, 0 outside).
float fineWeight(vec2 xz) {
    vec2 d = min(xz - u.terrainFine.xy, u.terrainFine.xy + u.terrainFine.z - xz);
    return saturate(min(d.x, d.y) / 96.0);
}

float terrainHeightLod(vec2 xz, float lod) {
    float w = fineWeight(xz);
    float hc = decodeHeight(textureLod(uHeightCoarse, coarseUv(xz), max(lod - 3.0, 0.0)).r);
    if (w <= 0.0) return hc;
    float hf = decodeHeight(textureLod(uHeightFine, fineUv(xz), lod).r);
    return mix(hc, hf, w);
}

// Sun visibility from the terrain itself (precomputed shadow-height sweep).
float terrainShadow(vec3 world) {
    float w = fineWeight(world.xz);
    float sc = decodeHeight(texture(uShadowCoarse, coarseUv(world.xz)).r);
    float sh = sc;
    float soft = 9.0;
    if (w > 0.0) {
        sh = mix(sc, decodeHeight(texture(uShadowFine, fineUv(world.xz)).r), w);
        soft = mix(9.0, 2.5, w);
    }
    return smoothstep(-soft, soft * 0.4, world.y - sh);
}

// ---- Cascaded shadow maps ----------------------------------------------------------------------------
float sampleCascade(int cascade, vec3 rel, vec3 normal) {
    float texel = u.shadowParams.x;
    // Normal offset grows with the cascade size.
    float worldTexel = (cascade == 0 ? 0.03 : (cascade == 1 ? 0.12 : (cascade == 2 ? 0.6 : 2.4)));
    vec3 p = rel + normal * worldTexel * 1.6;
    vec4 sc = u.shadowMat[cascade] * vec4(p, 1.0);
    vec3 c = sc.xyz / sc.w;
    vec2 uv = c.xy * 0.5 + 0.5;
    if (uv.x < 0.0 || uv.x > 1.0 || uv.y < 0.0 || uv.y > 1.0 || c.z > 1.0) return 1.0;
    float z = c.z - 0.0006;
    float sum = 0.0;
    // The shadow quality setting uses a corner of the allocated map: scale into it and stay inside it.
    float used = u.shadowParams.w;
    vec2 base = uv * used;
    vec2 lo = vec2(0.5 * texel), hi = vec2(used - 0.5 * texel);
    // 3 x 3 taps on bilinear comparison samples.
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            sum += texture(uShadowMap, vec4(clamp(base + vec2(x, y) * texel * 1.25, lo, hi), float(cascade), z));
        }
    }
    return sum / 9.0;
}

float sunShadowCsm(vec3 rel, vec3 normal) {
    if (u.shadowParams.z < 0.5) return 1.0;
    float depth = dot(rel, u.camForward.xyz);
    int count = int(u.shadowParams.y);
    for (int i = 0; i < count; ++i) {
        float split = u.cascadeSplits[i];
        if (depth < split) {
            float s = sampleCascade(i, rel, normal);
            // Blend into the next cascade over the last 12% of the range.
            float fade = smoothstep(split * 0.88, split, depth);
            if (fade > 0.0) {
                float next = (i + 1 < count) ? sampleCascade(i + 1, rel, normal) : 1.0;
                s = mix(s, next, fade);
            }
            return s;
        }
    }
    return 1.0;
}

float sunVisibility(vec3 rel, vec3 normal) {
    vec3 world = rel + u.camPos.xyz;
    float v = min(sunShadowCsm(rel, normal), terrainShadow(world));
    return v * cloudShadow(world);
}

// ---- Contact occlusion ---------------------------------------------------------------------------------
// Soft ambient shadow under aircraft that are on or near the ground (analytic: wing and fuselage footprints).
float contactOcclusion(vec3 world) {
    float occ = 1.0;
    for (int i = 0; i < 5; ++i) {
        float strength = u.occPos[i].w;
        if (strength <= 0.0) continue;
        vec3 d = world - u.occPos[i].xyz;
        if (dot(d, d) > 900.0) continue;
        float lx = dot(d, u.occRight[i].xyz), lz = dot(d, u.occForward[i].xyz);
        float drop = max(-d.y, 0.0);
        float spread = 1.0 + drop * 0.35;
        float wing = exp(-sqr(lx / (u.occRight[i].w * 0.62 * spread)) - sqr((lz - 0.3) / (1.15 * spread)));
        float body = exp(-sqr(lx / (0.75 * spread)) - sqr((lz + 1.2) / (u.occForward[i].w * 0.72 * spread)));
        float tail = exp(-sqr(lx / (1.5 * spread)) - sqr((lz + u.occForward[i].w * 1.15) / (0.8 * spread)));
        occ *= 1.0 - strength * 0.62 * clamp(max(max(wing, body), tail * 0.8), 0.0, 1.0);
    }
    return occ;
}

// ---- Physically based surface lighting ----------------------------------------------------------------
float distGGX(float NoH, float a) {
    float a2 = a * a;
    float d = NoH * NoH * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d + 1e-7);
}
float visSmithGGX(float NoV, float NoL, float a) {
    float a2 = a * a;
    float gv = NoL * sqrt(NoV * NoV * (1.0 - a2) + a2);
    float gl = NoV * sqrt(NoL * NoL * (1.0 - a2) + a2);
    return 0.5 / (gv + gl + 1e-5);
}
vec3 fresnelSchlick(float cosTheta, vec3 f0) {
    float f = pow(1.0 - cosTheta, 5.0);
    return f0 + (vec3(1.0) - f0) * f;
}
// Fresnel term for pre-filtered environment light, accounting for roughness.
vec3 fresnelRough(float NoV, vec3 f0, float rough) {
    vec3 fmax = max(vec3(1.0 - rough), f0);
    return f0 + (fmax - f0) * pow(1.0 - NoV, 5.0);
}

vec3 ambientDiffuse(vec3 n) {
    float up = n.y * 0.5 + 0.5;
    vec3 sky = mix(u.skyHorizon.rgb, u.skyZenith.rgb, saturate(n.y)) * 0.9;
    // A little directional warmth from the sun side of the sky.
    sky += vec3(0.55, 0.33, 0.15) * saturate(dot(n, normalize(vec3(u.sunDir.x, 0.25, u.sunDir.z)))) * 0.35;
    return mix(u.groundColor.rgb, sky, up);
}

vec3 envSpecular(vec3 r, float rough) {
    float mips = max(u.misc.x - 1.0, 0.0);
    return textureLod(uEnvMap, r, rough * mips).rgb;
}

struct Surface {
    vec3 albedo;
    vec3 normal;
    float roughness;
    float metallic;
    float ao;
    vec3 emissive;
};

// Full lighting of an opaque surface: sun, sky, bounce, environment reflections and flash lights.
vec3 shadeSurface(Surface s, vec3 rel, float sunVis, bool useEnv) {
    vec3 V = normalize(-rel);
    vec3 N = s.normal;
    vec3 L = u.sunDir.xyz;
    float NoV = max(dot(N, V), 1e-3);
    float NoL = saturate(dot(N, L));
    vec3 H = normalize(V + L);
    float NoH = saturate(dot(N, H));
    float VoH = saturate(dot(V, H));
    float rough = clamp(s.roughness, 0.045, 1.0);
    float a = rough * rough;
    vec3 f0 = mix(vec3(0.04), s.albedo, s.metallic);
    vec3 diffuseColor = s.albedo * (1.0 - s.metallic);

    vec3 F = fresnelSchlick(VoH, f0);
    vec3 spec = F * (distGGX(NoH, a) * visSmithGGX(NoV, NoL, a));
    vec3 diff = diffuseColor * (vec3(1.0) - F) / PI;
    vec3 color = (diff + spec) * u.sunColor.rgb * (NoL * sunVis);

    // Sky and bounce light.
    color += diffuseColor * ambientDiffuse(N) * s.ao;
    // Environment reflections.
    vec3 R = reflect(-V, N);
    vec3 env = useEnv ? envSpecular(R, rough) : mix(u.groundColor.rgb, skyBase(vec3(R.x, abs(R.y), R.z)), smoothstep(-0.2, 0.1, R.y));
    float horizon = saturate(1.0 + dot(R, N));
    // Weathered sheet metal scatters a broad band of the sky and the haze: keep part of the reflected
    // brightness but less of its hue, so bare aluminum reads as silver instead of sky blue.
    env = mix(env, vec3(dot(env, vec3(0.2126, 0.7152, 0.0722))) * vec3(1.03, 1.0, 0.96), 0.5 * s.metallic);
    color += env * fresnelRough(NoV, f0, rough) * s.ao * horizon * horizon * (useEnv ? 1.0 : 0.6);

    // Short-lived flash lights (explosions).
    for (int i = 0; i < 8; ++i) {
        float radius = u.lights[i].w;
        if (radius <= 0.0) continue;
        vec3 toL = u.lights[i].xyz - rel;
        float d2 = dot(toL, toL);
        float att = sqr(saturate(1.0 - d2 / (radius * radius))) / (1.0 + d2 * 0.02);
        if (att <= 0.0) continue;
        float nl = saturate(dot(N, toL * inversesqrt(d2 + 1e-4)) * 0.8 + 0.2);
        color += diffuseColor * u.lightColors[i].rgb * (att * nl);
    }
    return color + s.emissive;
}
