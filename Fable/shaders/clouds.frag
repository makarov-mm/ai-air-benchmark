#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - volumetric clouds. A finite number of density samples is taken along each view ray through
// the cloud layer; sun light is attenuated by a short second march toward the sun. The coarse density
// field is the same one the simulation uses for visibility between aircraft.
#include "common.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor; // rgb in-scattered light, a transmittance
layout(location = 1) out vec2 outDepth; // distance to the first cloud, distance to the back of the cloud
layout(push_constant) uniform Push { vec4 params; } pc; // xy target size, z frame counter

vec3 weatherLod(vec2 xz) {
    vec2 uv = (xz - u.weatherParams.xy) * u.weatherParams.z + 0.5;
    return textureLod(uWeather, uv, 0.0).rgb;
}

float density(vec3 p, float detail, out float hfrac) {
    hfrac = 0.0;
    vec3 w = weatherLod(p.xz);
    float base = mix(u.cloudParams.x, u.cloudParams.y, w.b);
    float top = mix(u.cloudParams.x, u.cloudParams.y, w.g);
    // The billows may rise somewhat above the nominal top of the coarse field.
    if (w.r < 0.05 || p.y < base || p.y > top + 0.3 * (top - base)) return 0.0;
    hfrac = (p.y - base) / max(top - base, 1.0);
    // The noise drifts with the wind together with the cloud layout.
    vec3 q = p - vec3(u.windParams.x, 0.0, u.windParams.y) * u.weatherParams.w;
    // Coarse profile shared with the simulation (flat base, domed top). Positive inside the cloud.
    float edge = w.r - (0.20 + 0.80 * hfrac * hfrac * hfrac);
    // Billows: lumpy noise at two scales pushes the boundary in and out, more strongly toward the top,
    // which turns the smooth lobes of the coarse field into cauliflower-like heaps.
    // (The noise texture has a mean of about 0.36 and most of its values within 0.19 of it.)
    float lumps = (textureLod(uCloudNoise, q * (1.0 / 1500.0), 0.0).r - 0.36) * 2.7;
    float puffs = (textureLod(uCloudNoise, q * (1.0 / 540.0) + vec3(0.31, 0.17, 0.73), 0.0).r - 0.36) * 2.7;
    edge += (lumps * 0.56 + puffs * 0.34) * (0.30 + 0.70 * hfrac);
    float d = saturate(edge * 4.5) * smoothstep(0.0, 0.07, hfrac);
    if (d > 0.0 && detail > 0.0) {
        // Fine erosion of the rim; the dense core is left alone.
        float e = textureLod(uCloudDetail, q * (1.0 / 250.0) + vec3(0.0, u.weatherParams.w * 0.004, 0.0), 0.0).r;
        float e2 = textureLod(uCloudNoise, q * (1.0 / 330.0) + vec3(0.63, 0.41, 0.07), 0.0).g;
        d = saturate(d - ((0.62 - e) * 0.42 + (0.60 - e2) * 0.34) * detail * (1.0 - d * 0.62));
    }
    return d;
}

float phaseHG(float mu, float g) {
    float k = 1.0 + g * g - 2.0 * g * mu;
    return (1.0 - g * g) / (k * sqrt(k)); // scaled so that an isotropic phase function equals 1
}

void main() {
    vec4 rel4 = u.invViewProj * vec4(vUv * 2.0 - 1.0, 0.0001, 1.0);
    vec3 dir = normalize(rel4.xyz / rel4.w);
    vec3 ro = u.camPos.xyz;
    float yb = u.cloudParams.x, yt = u.cloudParams.y;
    float t0 = 0.0, t1 = -1.0;
    if (abs(dir.y) < 1e-4) {
        if (ro.y > yb && ro.y < yt) { t0 = 0.0; t1 = 42000.0; }
    } else {
        float ta = (yb - ro.y) / dir.y, tb = (yt - ro.y) / dir.y;
        t0 = max(min(ta, tb), 0.0);
        t1 = max(ta, tb);
    }
    t1 = min(t1, 42000.0);
    if (t1 <= t0) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        outDepth = vec2(1.0e6);
        return;
    }
    int steps = int(u.cloudParams.w);
    // Start offset of the samples: a fixed random phase per pixel, advanced by the golden ratio every frame.
    // The offsets of one pixel over successive frames are evenly spread, so the temporal filter converges
    // with far less grain than with independent random offsets, and no regular pattern appears on screen.
    float jitter = fract(hash12(gl_FragCoord.xy) + pc.params.z * 0.6180339887);
    float sigma = u.cloudParams.z;
    vec3 L = u.sunDir.xyz;
    float mu = dot(dir, L);
    float phase = 0.50 * phaseHG(mu, 0.70) + 0.50 * phaseHG(mu, -0.10);
    phase = min(phase, 9.0);
    vec3 scatter = vec3(0.0);
    float T = 1.0;
    float front = 1.0e6, back = t0;
    float span = t1 - t0;
    float prevT = t0;
    for (int i = 0; i < steps; ++i) {
        // Samples are denser close to the camera.
        float f = (float(i) + jitter) / float(steps);
        float t = t0 + span * f * sqrt(f);
        float dt = t - prevT;
        prevT = t;
        vec3 p = ro + dir * t;
        float hfrac;
        float d = density(p, t < 9000.0 ? 1.0 : 0.0, hfrac);
        if (d < 0.004) continue;
        // Light reaching this point from the sun.
        float tauL = 0.0, prevS = 0.0;
        const float ls[5] = float[5](45.0, 110.0, 220.0, 400.0, 680.0);
        for (int k = 0; k < 5; ++k) {
            float hh;
            float dl = density(p + L * ls[k], 0.0, hh);
            tauL += dl * (ls[k] - prevS) * sigma;
            prevS = ls[k];
        }
        float sunT = exp(-tauL) * 0.82 + exp(-tauL * 0.16) * 0.18;
        // Edges scatter less than the dense interior (few scattering events).
        float depthIn = 1.0 - exp(-d * 5.0);
        vec3 sunL = u.sunColor.rgb * (sunT * phase * 0.30) * mix(0.75, 1.0, depthIn);
        vec3 amb = mix(u.groundColor.rgb * 0.9 + u.skyHorizon.rgb * 0.22, u.skyZenith.rgb * 0.55 + u.skyHorizon.rgb * 0.50, hfrac);
        vec3 S = sunL + amb * 0.42;
        float stepT = exp(-sigma * d * dt);
        scatter += T * S * (1.0 - stepT);
        T *= stepT;
        if (front > 9.0e5 && T < 0.985) front = t;
        back = t;
        if (T < 0.015) { T = 0.0; break; }
    }
    if (front > 9.0e5) {
        outColor = vec4(0.0, 0.0, 0.0, 1.0);
        outDepth = vec2(1.0e6);
        return;
    }
    // Aerial perspective between the camera and the cloud.
    float ft = fogTransmittance(dir * front);
    scatter = scatter * ft + fogColor(dir) * (1.0 - T) * (1.0 - ft);
    outColor = vec4(scatter, T);
    outDepth = vec2(front, max(back, front + 10.0));
}
