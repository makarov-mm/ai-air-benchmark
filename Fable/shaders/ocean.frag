#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - ocean shading: wind-driven wave normals at several scales, Fresnel sky reflection,
// a broken sun path, depth dependent coastal color, shoreline foam and distant whitecaps.
#include "common.glsl"
layout(location = 0) in vec3 vRel;
layout(location = 0) out vec4 outColor;

// One directional wave: returns height derivative contributions (dh/dx, dh/dz).
vec2 waveSlope(vec2 p, vec2 dir, float wavelength, float amp, float speed, float t) {
    float k = 6.28318530718 / wavelength;
    float ph = dot(p, dir) * k - t * speed * k;
    return dir * (cos(ph) * k * amp);
}

void main() {
    vec3 world = vRel + u.camPos.xyz;
    float dist = length(vRel);
    vec3 V = normalize(-vRel);
    vec2 p = world.xz;
    float t = u.camPos.w;
    vec2 wind = normalize(u.windParams.xy + vec2(1e-4));

    // Pixel footprint on the water decides which wave scales are still resolved; unresolved ones
    // turn into roughness, which keeps distant highlights stable while the camera moves.
    float footprint = max(length(dFdx(p)), length(dFdy(p)));
    vec2 slope = vec2(0.0);
    float variance = 0.0;
    const int WAVES = 7;
    vec2 dirs[WAVES] = vec2[](vec2(0.0, 1.0), vec2(0.34, 0.94), vec2(-0.42, 0.91), vec2(0.71, 0.70), vec2(-0.77, 0.64), vec2(0.17, 0.98), vec2(-0.26, 0.96));
    float lens[WAVES] = float[](61.0, 34.0, 19.0, 11.3, 6.7, 3.9, 2.3);
    float amps[WAVES] = float[](0.26, 0.17, 0.11, 0.07, 0.045, 0.028, 0.017);
    // Wave groups: every wave train is modulated by slowly varying noise so that crests never form endless lines.
    vec4 groupA = texture(uNoise, p / 420.0 + wind * t * 0.006);
    vec4 groupB = texture(uNoise, p / 150.0 - wind * t * 0.010 + 0.31);
    float groups[WAVES] = float[](groupA.r, groupA.g, groupA.a, groupB.r, groupB.g, groupB.a, groupB.b);
    for (int i = 0; i < WAVES; ++i) {
        // Rotate the base directions so that the dominant direction follows the wind.
        vec2 d = vec2(dirs[i].x * wind.y + dirs[i].y * wind.x, dirs[i].y * wind.y - dirs[i].x * wind.x);
        float k = 6.28318530718 / lens[i];
        float resolved = 1.0 - smoothstep(lens[i] * 0.10, lens[i] * 0.30, footprint);
        float speed = sqrt(9.81 / k);
        float envelope = 0.25 + 1.5 * groups[i];
        slope += waveSlope(p + vec2(groupA.b, groupB.b) * lens[i] * 0.8, d, lens[i], amps[i] * envelope, speed, t) * resolved;
        variance += 0.5 * sqr(k * amps[i]) * (1.0 - resolved);
    }
    // Small ripples from two scrolling noise layers.
    float rippleFade = 1.0 - smoothstep(0.08, 0.6, footprint);
    vec2 uv1 = p / 9.0 + wind * t * 0.045, uv2 = p / 3.7 - wind.yx * t * 0.03 + 0.37;
    vec2 n1 = texture(uNoise, uv1).rg - 0.5, n2 = texture(uNoise, uv2).ba - 0.5;
    slope += (n1 * 0.22 + n2 * 0.16) * rippleFade;
    variance += 0.006 * (1.0 - rippleFade);
    // Gusts: large patches where the ripples are stronger.
    float gust = texture(uNoise, p / 900.0 + wind * t * 0.004).r;
    slope *= 0.75 + 0.5 * gust;

    vec3 N = normalize(vec3(-slope.x, 1.0, -slope.y));
    float rough = clamp(sqrt(0.0012 + variance * 2.0), 0.035, 0.5);

    // ---- Water body color from the depth below the surface ----
    float ground = terrainHeightLod(p, clamp(log2(max(footprint, 1.0) / 4.0), 0.0, 6.0));
    float depth = max(-ground, 0.0);
    vec3 deep = vec3(0.006, 0.040, 0.058);
    vec3 shallow = vec3(0.040, 0.215, 0.205);
    vec3 sandy = vec3(0.30, 0.33, 0.24);
    vec3 body = mix(shallow, deep, 1.0 - exp(-depth * 0.085));
    body = mix(sandy, body, 1.0 - exp(-depth * 0.9));
    // Scattered light inside the water follows the sun and sky.
    float sunVis = min(terrainShadow(world), 1.0) * cloudShadow(world) * sunShadowCsm(vRel, vec3(0.0, 1.0, 0.0));
    vec3 lightIn = u.sunColor.rgb * (0.10 + 0.22 * u.sunDir.y) * sunVis + ambientDiffuse(vec3(0.0, 1.0, 0.0)) * 0.55;
    vec3 color = body * lightIn;

    // ---- Reflection ----
    float NoV = max(dot(N, V), 1e-3);
    float fres = 0.02 + 0.98 * pow(1.0 - NoV, 5.0);
    fres = mix(fres, fres * 0.6 + 0.02, saturate(rough * 2.0));
    vec3 R = reflect(-V, N);
    R.y = abs(R.y) + 0.02;
    R = normalize(R);
#ifndef ENV_CAPTURE
    vec3 sky = mix(skyBase(R), envSpecular(R, rough * 1.6), 0.5);
#else
    vec3 sky = skyBase(R);
#endif
    color = mix(color, sky, fres);
    // Sun glitter: GGX lobe on the perturbed normal, broken up by the waves and widened by distance.
    vec3 L = u.sunDir.xyz;
    vec3 H = normalize(V + L);
    float NoH = saturate(dot(N, H)), NoL = saturate(dot(N, L));
    float a = rough * rough;
    float spec = distGGX(NoH, a) * visSmithGGX(NoV, NoL, a) * NoL;
    float fh = 0.02 + 0.98 * pow(1.0 - saturate(dot(V, H)), 5.0);
    color += u.sunColor.rgb * min(spec * fh, 60.0) * sunVis;

    // ---- Foam: shoreline bands, breaking waves on steep coasts, sparse whitecaps, impact rings ----
    float foam = 0.0;
    vec4 fn = texture(uNoise, p / 23.0 + wind * t * 0.01);
    float shore = 1.0 - smoothstep(0.0, 2.6, depth);
    float bands = sin(depth * 2.2 - t * 0.9 + fn.r * 5.0) * 0.5 + 0.5;
    foam += shore * smoothstep(0.35, 0.8, bands * 0.6 + fn.g * 0.6) * step(0.001, depth + 0.05);
    foam += (1.0 - smoothstep(0.0, 0.45, depth)) * 0.8;
    float cap = smoothstep(0.80, 0.93, fn.b * 0.55 + gust * 0.5 + 0.08 * sin(dot(p, wind) * 0.11 - t * 0.6));
    foam += cap * 0.33 * (1.0 - smoothstep(2500.0, 9000.0, dist));
    for (int i = 0; i < 24; ++i) {
        if (u.markInfo[i].z < 0.5 || u.markInfo[i].y < 0.5) continue;
        float age = u.markInfo[i].x;
        float d = length(p - u.marks[i].xz);
        if (u.markInfo[i].y < 1.5) {
            // Expanding foam ring that fades.
            float radius = u.marks[i].w * (1.0 + age * 0.9) + age * 2.0;
            float ring = smoothstep(radius, radius * 0.55, d) * (0.4 + 0.6 * fn.a);
            foam += ring * saturate(1.0 - age / 12.0) * 1.2;
        } else {
            // Ripples: perturb the color slightly through the reflection term.
            float radius = age * 9.0 + u.marks[i].w;
            float w = exp(-sqr((d - radius) / 2.5)) * saturate(1.0 - age / 9.0);
            color += sky * w * 0.25;
        }
    }
    foam = saturate(foam);
    vec3 foamCol = vec3(0.86, 0.90, 0.92) * (u.sunColor.rgb * (0.12 * NoL + 0.05) * sunVis + ambientDiffuse(vec3(0.0, 1.0, 0.0)) * 0.9);
    color = mix(color, foamCol, foam);

    color = applyFog(color, vRel);
#ifndef ENV_CAPTURE
    color = applyClouds(color, gl_FragCoord.xy * u.viewport.zw, dist);
#endif
    outColor = vec4(color, 1.0);
}
