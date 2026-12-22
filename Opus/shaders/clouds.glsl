// Cumulus density built from the shared coarse field, billowing volume noise and edge erosion.
#ifndef CLOUDS_GLSL
#define CLOUDS_GLSL

const float CLOUD_EXTINCTION = 0.034;       // Per meter, identical to CloudField::kExtinction
const float CLOUD_SKIP_RANGE = 2550.0;

vec3 cloudUv(FrameData f, vec3 p) {
    return vec3((p.xz - f.wind.xz * f.cloudTime - CLOUD_ORIGIN) / CLOUD_PERIOD, clamp((p.y - CLOUD_BOTTOM) / (CLOUD_TOP - CLOUD_BOTTOM), 0.016, 0.984));
}
float cloudShape(FrameData f, vec3 p) { return VOL_LOD(f.textures.cloudField, LINEAR_REPEAT, cloudUv(f, p), 0.0).r; }
float cloudClearance(FrameData f, vec3 p) { return VOL_LOD(f.textures.cloudSkip, LINEAR_REPEAT, cloudUv(f, p), 0.0).r * CLOUD_SKIP_RANGE; }

/// Density in [0, 1]. `detail` fades the fine erosion with distance. The range from one to two adds curls close to the camera.
float cloudDensity(FrameData f, vec3 p, float detail) {
    float shape = cloudShape(f, p);
    if (shape < 0.03) return 0.0;
    vec3 q = p - f.wind * f.cloudTime;
    // Slow internal motion keeps the towers alive.
    vec3 rise = vec3(0.0, f.cloudTime * 0.9, 0.0);
    vec4 billow = VOL_LOD(f.textures.cloudNoise, LINEAR_REPEAT, (q - rise * 0.35) / 1150.0, 0.0);
    float body = shape + (billow.r - 0.52) * 0.56;
    if (body < 0.02) return 0.0;
    // Rounded lobes of about one hundred meters down to cauliflower heads of twenty-five meters
    vec4 lobes = VOL_LOD(f.textures.cloudNoise, LINEAR_REPEAT, (q - rise * 0.6) / 392.0, 0.0);
    body += (lobes.g - 0.50) * 0.34 + (lobes.b - 0.5) * 0.16;
    float height = saturate((p.y - 640.0) / 1400.0);
    if (detail > 0.0 && body > 0.10 && body < 0.75) {
        vec3 fine = VOL_LOD(f.textures.cloudDetail, LINEAR_REPEAT, (q - rise) / 148.0, 0.0).rgb;
        // Wispy near the base, crisp toward the top
        float erosion = mix(1.0 - fine.r, 1.0 - fine.g, saturate(height * 3.0));
        float edge = 1.0 - smoothstep(0.38, 0.75, body);
        body -= min(detail, 1.0) * (erosion - 0.32) * 0.26 * edge;
        if (detail > 1.0) {
            vec3 curls = VOL_LOD(f.textures.cloudDetail, LINEAR_REPEAT, (q - rise * 1.3) / 47.0 + fine.xyz * 0.10, 0.0).rgb;
            body -= (detail - 1.0) * (0.56 - curls.r) * 0.16 * edge;
        }
    }
    return smoothstep(0.235, 0.365, body) * mix(0.72, 1.15, height);
}

#endif
