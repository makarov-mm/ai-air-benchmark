#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uHdrColor;
layout(set = 1, binding = 1) uniform sampler2D uBloomTex;
layout(set = 1, binding = 2) uniform sampler2D uSceneDepth;
layout(set = 1, binding = 3) uniform sampler2D uCloudTex;

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outColor;

// ACES Filmic Tone Mapping (preserves bright cloud detail & crisp dark aircraft silhouettes!)
vec3 ACESFilm(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 ToneAndGamma(vec3 hdr) {
    vec3 mapped = ACESFilm(max(hdr, vec3(0.0)));
    return pow(mapped, vec3(1.0 / 2.2));
}

float Luma(vec3 rgb) {
    return dot(rgb, vec3(0.299, 0.587, 0.114));
}

// Restrained sun halo & subtle optical lens flares occluded by opaque depth AND cloud transmittance!
vec3 EvalSunFlares(vec2 uv) {
    vec3 sunDir = normalize(g.sunDirIntensity.xyz);
    vec4 sunClip = g.viewProj * vec4(g.cameraPosTime.xyz + sunDir * 25000.0, 1.0);
    if (sunClip.w <= 0.001) return vec3(0.0); // Behind camera!

    vec2 sunNDC = sunClip.xy / sunClip.w;
    vec2 sunUV = sunNDC * 0.5 + 0.5;
    // Fade smoothly when sun moves outside viewport
    float edgeFade = smoothstep(1.15, 0.85, max(abs(sunNDC.x), abs(sunNDC.y)));
    if (edgeFade <= 0.001) return vec3(0.0);

    // Evaluate sun visibility via 5-point depth check + cloud transmittance at sun screen UV!
    vec2 px = 1.0 / max(g.windAndScreen.xy, vec2(1.0));
    float visDepth = 0.0;
    vec2 taps[5] = vec2[](vec2(0,0), vec2(-6,0), vec2(6,0), vec2(0,-6), vec2(0,6));
    for (int i = 0; i < 5; ++i) {
        vec2 suv = clamp(sunUV + taps[i] * px, vec2(0.002), vec2(0.998));
        float d = texture(uSceneDepth, suv).r;
        // Reversed-Z: sky has depth ~0.0; terrain/aircraft/wings have depth > 0.00002
        visDepth += (d < 0.00002) ? 0.2 : 0.0;
    }
    float cloudTrans = texture(uCloudTex, clamp(sunUV, vec2(0.002), vec2(0.998))).a;
    float sunVis = visDepth * cloudTrans * edgeFade;
    if (sunVis <= 0.01) return vec3(0.0);

    float aspect = g.skyZenithColor.w;
    vec2 d = (uv - sunUV) * vec2(aspect, 1.0);
    float r = length(d);

    // Subtle warm sun halo
    vec3 flare = vec3(1.0, 0.78, 0.45) * exp(-r * 6.5) * 0.24;

    // 3 restrained ghost rings opposite screen center
    vec2 axis = vec2(0.5) - sunUV;
    float g1 = length((uv - (sunUV + axis * 0.65)) * vec2(aspect, 1.0));
    float g2 = length((uv - (sunUV + axis * 1.25)) * vec2(aspect, 1.0));
    float g3 = length((uv - (sunUV + axis * 1.75)) * vec2(aspect, 1.0));
    flare += vec3(0.95, 0.68, 0.35) * smoothstep(0.09, 0.02, g1) * 0.06;
    flare += vec3(0.55, 0.80, 0.95) * smoothstep(0.06, 0.01, g2) * 0.05;
    flare += vec3(0.95, 0.58, 0.32) * smoothstep(0.14, 0.04, g3) * 0.04;

    return flare * sunVis;
}

void main() {
    float exposure = g.sunColorExposure.w;
    vec2 texel = 1.0 / max(g.windAndScreen.xy, vec2(1.0));

    // Fetch center + 4 diagonal neighbors for crisp FXAA 3.11 edge anti-aliasing!
    vec3 hdrC  = texture(uHdrColor, inUV).rgb + texture(uBloomTex, inUV).rgb * 0.22 + EvalSunFlares(inUV);
    vec3 rgbM  = ToneAndGamma(hdrC * exposure);
    vec3 rgbNW = ToneAndGamma((texture(uHdrColor, inUV + vec2(-1, -1) * texel).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure);
    vec3 rgbNE = ToneAndGamma((texture(uHdrColor, inUV + vec2( 1, -1) * texel).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure);
    vec3 rgbSW = ToneAndGamma((texture(uHdrColor, inUV + vec2(-1,  1) * texel).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure);
    vec3 rgbSE = ToneAndGamma((texture(uHdrColor, inUV + vec2( 1,  1) * texel).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure);

    float lumaM  = Luma(rgbM);
    float lumaNW = Luma(rgbNW);
    float lumaNE = Luma(rgbNE);
    float lumaSW = Luma(rgbSW);
    float lumaSE = Luma(rgbSE);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));
    float contrast = lumaMax - lumaMin;

    vec3 finalRgb = rgbM;
    if (contrast >= max(0.045, lumaMax * 0.11)) {
        vec2 dir;
        dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
        dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));
        float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * 0.03125, 1.0 / 128.0);
        float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
        dir = clamp(dir * rcpDirMin, vec2(-4.0), vec2(4.0)) * texel;

        vec3 rgbA = 0.5 * (
            ToneAndGamma((texture(uHdrColor, inUV + dir * (1.0 / 3.0 - 0.5)).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure) +
            ToneAndGamma((texture(uHdrColor, inUV + dir * (2.0 / 3.0 - 0.5)).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure)
        );
        vec3 rgbB = rgbA * 0.5 + 0.25 * (
            ToneAndGamma((texture(uHdrColor, inUV + dir * -0.5).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure) +
            ToneAndGamma((texture(uHdrColor, inUV + dir *  0.5).rgb + texture(uBloomTex, inUV).rgb * 0.22) * exposure)
        );
        float lumaB = Luma(rgbB);
        finalRgb = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
    }

    // Subtle filmic grain (anti-banding on smooth sky gradients)
    outColor = vec4(finalRgb, 1.0);
}
