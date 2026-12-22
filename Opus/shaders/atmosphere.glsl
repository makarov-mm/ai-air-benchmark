// Single and approximate multiple scattering in a spherical atmosphere, after the classic
// Rayleigh and Mie formulation. Distances are in kilometers inside this file.
#ifndef ATMOSPHERE_GLSL
#define ATMOSPHERE_GLSL

const float GROUND_RADIUS = 6360.0;
const float TOP_RADIUS = 6420.0;
const vec3 RAYLEIGH = vec3(5.802e-3, 13.558e-3, 33.1e-3);
const float RAYLEIGH_HEIGHT = 8.0;
const float MIE_SCATTER = 13.0e-3;      // Slightly hazy maritime air
const float MIE_EXTINCTION = 14.4e-3;
const float MIE_HEIGHT = 1.15;
const vec3 OZONE = vec3(0.650e-3, 1.881e-3, 0.085e-3);
const float MIE_G = 0.78;

struct Medium {
    vec3 rayleigh;
    float mie;
    vec3 extinction;
};

Medium mediumAt(float altitude) {
    Medium m;
    m.rayleigh = RAYLEIGH * exp(-altitude / RAYLEIGH_HEIGHT);
    float dust = exp(-altitude / MIE_HEIGHT);
    m.mie = MIE_SCATTER * dust;
    m.extinction = m.rayleigh + MIE_EXTINCTION * dust + OZONE * max(0.0, 1.0 - abs(altitude - 25.0) / 15.0);
    return m;
}

float rayleighPhase(float c) { return 3.0 / (16.0 * PI) * (1.0 + c * c); }
float miePhase(float c) {
    float g = MIE_G, k = 3.0 / (8.0 * PI) * (1.0 - g * g) / (2.0 + g * g);
    return k * (1.0 + c * c) / pow(1.0 + g * g - 2.0 * g * c, 1.5);
}

/// Distance to the outer shell along a ray that starts inside it.
float distanceToTop(float r, float mu) { return max(0.0, -r * mu + sqrt(max(r * r * (mu * mu - 1.0) + TOP_RADIUS * TOP_RADIUS, 0.0))); }
bool hitsGround(float r, float mu) { return mu < 0.0 && r * r * (mu * mu - 1.0) + GROUND_RADIUS * GROUND_RADIUS >= 0.0; }
float distanceToGround(float r, float mu) { return max(0.0, -r * mu - sqrt(max(r * r * (mu * mu - 1.0) + GROUND_RADIUS * GROUND_RADIUS, 0.0))); }

vec2 transmittanceUv(float r, float mu) {
    float h = sqrt(TOP_RADIUS * TOP_RADIUS - GROUND_RADIUS * GROUND_RADIUS);
    float rho = sqrt(max(r * r - GROUND_RADIUS * GROUND_RADIUS, 0.0));
    float d = distanceToTop(r, mu), dMin = TOP_RADIUS - r, dMax = rho + h;
    return vec2((d - dMin) / (dMax - dMin), rho / h);
}
void transmittanceParameters(vec2 uv, out float r, out float mu) {
    float h = sqrt(TOP_RADIUS * TOP_RADIUS - GROUND_RADIUS * GROUND_RADIUS);
    float rho = h * uv.y;
    r = sqrt(rho * rho + GROUND_RADIUS * GROUND_RADIUS);
    float dMin = TOP_RADIUS - r, dMax = rho + h, d = dMin + uv.x * (dMax - dMin);
    mu = d == 0.0 ? 1.0 : clamp((h * h - rho * rho - d * d) / (2.0 * r * d), -1.0, 1.0);
}

/// Sky view table: azimuth relative to the sun and elevation with extra resolution near the horizon.
vec2 skyViewUv(vec3 direction, vec3 sun) {
    float elevation = asin(clamp(direction.y, -1.0, 1.0));
    vec2 a = normalize(direction.xz + vec2(1e-6, 0.0)), b = normalize(sun.xz);
    float azimuth = acos(clamp(dot(a, b), -1.0, 1.0)) / PI;
    float v = 0.5 + 0.5 * sign(elevation) * sqrt(abs(elevation) / (0.5 * PI));
    return vec2(sqrt(azimuth), v);
}

#endif
