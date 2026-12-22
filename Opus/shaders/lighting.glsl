// Physically based shading shared by every lit surface: sun, shadows, clouds, sky, local lights and haze.
#ifndef LIGHTING_GLSL
#define LIGHTING_GLSL

#include "atmosphere.glsl"

// Cloud field placement, identical to src/world/clouds.h
const float CLOUD_PERIOD = 40960.0;
const vec2 CLOUD_ORIGIN = vec2(-20480.0, -23980.0);
const float CLOUD_BOTTOM = 480.0;
const float CLOUD_TOP = 2400.0;
const float CLOUD_SHADOW_DEPTH = 0.9;       // Part of the optical depth that removes light below the clouds

vec3 skyRadiance(FrameData f, vec3 direction) {
    // The table runs from the sun to the opposite side, so both ends must be clamped.
    return TEX_LOD(f.textures.skyView, LINEAR_CLAMP, skyViewUv(direction, f.sunDirection), 0.0).rgb;
}

/// Mean extinction along a segment that starts at the camera.
vec3 hazeTransmittance(FrameData f, vec3 relative) {
    float d = length(relative);
    float h0 = max(f.camera.y, 0.0) * 1e-3, h1 = max(f.camera.y + relative.y, 0.0) * 1e-3;
    float dh = h1 - h0;
    vec2 scale = vec2(RAYLEIGH_HEIGHT, MIE_HEIGHT);
    vec2 density = abs(dh) < 1e-3 ? exp(-vec2(h0) / scale) : scale * (exp(-vec2(h0) / scale) - exp(-vec2(h1) / scale)) / dh;
    return exp(-(RAYLEIGH * density.x + MIE_EXTINCTION * 1.15 * density.y) * d * 1e-3);
}

vec3 hazeColor(FrameData f, vec3 direction) {
    vec3 d = normalize(vec3(direction.x, max(direction.y, 0.012), direction.z));
    return skyRadiance(f, d);
}

/// Atmospheric perspective between the camera and a point.
vec3 applyHaze(FrameData f, vec3 color, vec3 relative) {
    vec3 t = hazeTransmittance(f, relative);
    return color * t + hazeColor(f, normalize(relative)) * (1.0 - t);
}

/// Smooth interpolation of a repeating texture with cubic weights gathered in four bilinear samples.
float sampleSmooth(uint image, vec2 uv) {
    vec2 size = vec2(textureSize(gTextures[image], 0)), p = uv * size - 0.5, i = floor(p), t = p - i, t2 = t * t, t3 = t2 * t;
    vec2 w0 = (1.0 - 3.0 * t + 3.0 * t2 - t3) / 6.0, w1 = (4.0 - 6.0 * t2 + 3.0 * t3) / 6.0, w3 = t3 / 6.0;
    vec2 g0 = w0 + w1, g1 = 1.0 - g0;
    vec2 a = (i - 0.5 + w1 / g0) / size, b = (i + 1.5 + w3 / g1) / size;
    return mix(mix(TEX_LOD(image, LINEAR_REPEAT, b, 0.0).r, TEX_LOD(image, LINEAR_REPEAT, vec2(a.x, b.y), 0.0).r, g0.x),
               mix(TEX_LOD(image, LINEAR_REPEAT, vec2(b.x, a.y), 0.0).r, TEX_LOD(image, LINEAR_REPEAT, a, 0.0).r, g0.x), g0.y);
}

/// Fraction of sunlight that passes the cloud layer above a world position.
float cloudShadow(FrameData f, vec3 world) {
    if (world.y >= CLOUD_TOP) return 1.0;
    float through;
    if (world.y < CLOUD_BOTTOM) {
        vec3 p = world + f.sunDirection * ((CLOUD_BOTTOM - world.y) / f.sunDirection.y);
        through = sampleSmooth(f.textures.cloudShadow, (p.xz - f.wind.xz * f.cloudTime - CLOUD_ORIGIN) / CLOUD_PERIOD);
    } else {
        vec2 uv = (world.xz - f.wind.xz * f.cloudTime - CLOUD_ORIGIN) / CLOUD_PERIOD;
        float height = clamp((world.y - CLOUD_BOTTOM) / (CLOUD_TOP - CLOUD_BOTTOM), 0.02, 0.98);
        through = exp(-VOL_LOD(f.textures.cloudLight, LINEAR_REPEAT, vec3(uv, height), 0.0).r * CLOUD_SHADOW_DEPTH);
    }
    return 0.20 + 0.80 * through;
}

vec2 terrainUv(vec2 xz) { return (xz - vec2(-12288.0, -15788.0)) / 24576.0; }

/// Shadows cast by distant ridges for the fixed sun.
float ridgeShadow(FrameData f, vec3 world) {
    vec2 uv = terrainUv(world.xz);
    if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return 1.0;
    float boundary = TEX_LOD(f.textures.terrainShadow, LINEAR_CLAMP, uv, 0.0).r;
    return smoothstep(-1.0, 7.0, world.y - boundary);
}

float sampleCascade(FrameData f, vec3 relative, int cascade) {
    vec3 p = (f.shadowMatrix[cascade] * vec4(relative, 1.0)).xyz;
    vec2 uv = p.xy * 0.5 + 0.5;
    float size = float(textureSize(gArrays[f.textures.shadowMap], 0).x);
    // Tent filter over a 5 x 5 texel footprint assembled from nine bilinear comparisons
    vec2 st = uv * size + 0.5, base = floor(st), t = st - base;
    base = (base - 0.5) / size;
    if (f.shadowQuality == 0u) return texture(sampler2DArrayShadow(gArrays[f.textures.shadowMap], gShadowSamplers[SHADOW_COMPARE]), vec4(uv, cascade, p.z));
    vec3 wu = vec3(4.0 - 3.0 * t.x, 7.0, 1.0 + 3.0 * t.x), wv = vec3(4.0 - 3.0 * t.y, 7.0, 1.0 + 3.0 * t.y);
    vec3 ou = vec3((3.0 - 2.0 * t.x) / wu.x - 2.0, (3.0 + t.x) / wu.y, t.x / wu.z + 2.0) / size;
    vec3 ov = vec3((3.0 - 2.0 * t.y) / wv.x - 2.0, (3.0 + t.y) / wv.y, t.y / wv.z + 2.0) / size;
    float sum = 0.0;
    for (int j = 0; j < 3; ++j) {
        for (int i = 0; i < 3; ++i) {
            sum += wu[i] * wv[j] * texture(sampler2DArrayShadow(gArrays[f.textures.shadowMap], gShadowSamplers[SHADOW_COMPARE]), vec4(base + vec2(ou[i], ov[j]), cascade, p.z));
        }
    }
    return sum / 144.0;
}

/// Filtered sun visibility from the cascaded shadow maps.
float sunShadow(FrameData f, vec3 relative, vec3 normal) {
    if (f.simple != 0u) return 1.0;
    float slope = saturate(1.0 - dot(normal, f.sunDirection));
    for (int c = 0; c < 4; ++c) {
        vec3 offset = relative + normal * f.cascadeTexel[c] * (0.8 + 1.8 * slope);
        vec3 p = (f.shadowMatrix[c] * vec4(offset, 1.0)).xyz;
        float edge = max(abs(p.x), abs(p.y));
        if (edge > 0.97 || p.z <= 0.0 || p.z >= 1.0) continue;
        float shadow = sampleCascade(f, offset, c);
        float blend = smoothstep(0.82, 0.96, edge);
        if (blend > 0.0) {
            float next = c < 3 ? sampleCascade(f, relative + normal * f.cascadeTexel[c + 1] * (0.8 + 1.8 * slope), c + 1) : 1.0;
            shadow = mix(shadow, next, blend);
        }
        return shadow;
    }
    return 1.0;
}

struct Surface {
    vec3 albedo;
    float metallic;
    vec3 normal;
    float roughness;
    vec3 geometricNormal;
    float occlusion;
    vec3 emission;
    float translucency;     // Light passing through thin leaves and fabric
};

float distributionGgx(float nh, float a) {
    float a2 = a * a, d = nh * nh * (a2 - 1.0) + 1.0;
    return a2 / (PI * d * d);
}
float visibilitySmith(float nv, float nl, float a) {
    float a2 = a * a;
    return 0.5 / max(nl * sqrt(nv * nv * (1.0 - a2) + a2) + nv * sqrt(nl * nl * (1.0 - a2) + a2), 1e-5);
}
vec3 fresnelSchlick(vec3 f0, float vh) { return f0 + (1.0 - f0) * pow(1.0 - vh, 5.0); }

/// Analytic fit of the integrated environment BRDF.
vec3 environmentBrdf(vec3 f0, float roughness, float nv) {
    vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a = min(r.x * r.x, exp2(-9.28 * nv)) * r.x + r.y;
    vec2 ab = vec2(-1.04, 1.04) * a + r.zw;
    return f0 * ab.x + ab.y;
}

/// Reflected radiance for one light direction, multiplied by the cosine term.
vec3 evaluateLight(Surface s, vec3 view, vec3 light, float sourceRadius) {
    float nl = saturate(dot(s.normal, light)), nv = max(dot(s.normal, view), 1e-3);
    vec3 h = normalize(view + light);
    float nh = saturate(dot(s.normal, h)), vh = saturate(dot(view, h));
    float a = max(s.roughness * s.roughness, 0.0016);
    float widened = min(a + sourceRadius, 1.0);
    vec3 f0 = mix(vec3(0.04), s.albedo, s.metallic);
    vec3 fresnel = fresnelSchlick(f0, vh) * (s.translucency > 0.0 ? 0.25 : 1.0);     // Leaves and cloth scatter their gloss
    vec3 specular = fresnel * (distributionGgx(nh, widened) * visibilitySmith(nv, nl, a) * square(a / widened));
    vec3 diffuse = s.albedo * (1.0 - s.metallic) * (1.0 - fresnel) / PI;
    vec3 through = s.albedo * s.translucency * saturate(dot(-s.normal, light)) / PI;
    return (diffuse + specular) * nl + through;
}

vec3 ambientDiffuse(FrameData f, vec3 normal) { return CUBE_LOD(f.textures.environment, normal, 6.0).rgb; }
vec3 ambientSpecular(FrameData f, vec3 direction, float roughness) { return CUBE_LOD(f.textures.environment, direction, roughness * 5.0).rgb; }

/// Complete lighting of an opaque surface without haze. `relative` is the position relative to the camera.
vec3 shadeSurface(FrameData f, Surface s, vec3 relative, float shadowScale) {
    vec3 view = normalize(-relative), world = f.camera + relative;
    float sunlight = shadowScale * cloudShadow(f, world) * ridgeShadow(f, world);
    if (dot(s.geometricNormal, f.sunDirection) > -0.05 || s.translucency > 0.0) sunlight *= sunShadow(f, relative, s.geometricNormal);
    vec3 color = evaluateLight(s, view, f.sunDirection, f.sunAngularRadius) * f.sunColor * sunlight;

    float nv = max(dot(s.normal, view), 1e-3);
    vec3 f0 = mix(vec3(0.04), s.albedo, s.metallic);
    vec3 energy = environmentBrdf(f0, s.roughness, nv) * (s.translucency > 0.0 ? 0.25 : 1.0);
    vec3 reflection = reflect(-view, s.normal);
    // Reflections must not see through the surface itself.
    float horizon = square(saturate(1.0 + 1.3 * dot(reflection, s.geometricNormal)));
    color += ambientSpecular(f, reflection, s.roughness) * energy * horizon * mix(s.occlusion, 1.0, 0.3 * s.metallic);
    color += ambientDiffuse(f, s.normal) * s.albedo * (1.0 - s.metallic) * (1.0 - energy) * s.occlusion;

    for (uint i = 0u; i < f.lightCount; ++i) {
        vec3 offset = f.lights[i].position - relative;
        float d2 = dot(offset, offset), r2 = square(f.lights[i].radius);
        if (d2 >= r2) continue;
        float falloff = square(saturate(1.0 - square(d2 / r2))) / max(d2, 1.0);
        color += evaluateLight(s, view, offset / sqrt(max(d2, 1e-4)), 0.1) * f.lights[i].color * falloff;
    }
    return color + s.emission;
}

#endif
