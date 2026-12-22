#version 450

layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outSwapchainColor;

layout(set = 0, binding = 0) uniform sampler2D uHdrColorTex;
layout(set = 0, binding = 1) uniform sampler2D uBloomTex;
layout(set = 0, binding = 2) uniform sampler2D uOpaqueDepthTex;

layout(push_constant) uniform TonemapPush {
    vec4 exposureBloomSrgb; // x = exposure, y = bloomStrength, z = encodeSrgbManually (1 if UNORM swapchain), w = aspect
    vec4 sunScreenParams;   // xy = sunScreenUv, z = sunVisibility * cloudTransmittance, w = sunOnFrontSide
} pc;

vec3 AcesFilmic(vec3 x) {
    const float a = 2.51;
    const float b = 0.03;
    const float c = 2.43;
    const float d = 0.59;
    const float e = 0.14;
    return clamp((x * (a * x + b)) / (x * (c * x + d) + e), 0.0, 1.0);
}

vec3 LinearToSrgb(vec3 c) {
    vec3 lo = c * 12.92;
    vec3 hi = 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055;
    return mix(lo, hi, step(vec3(0.0031308), c));
}

vec3 SampleHdrWithBloom(vec2 uv) {
    vec3 hdr = texture(uHdrColorTex, uv).rgb;
    vec3 blm = texture(uBloomTex, uv).rgb;
    return (hdr + blm * pc.exposureBloomSrgb.y) * pc.exposureBloomSrgb.x;
}

void main() {
    vec2 invRes = 1.0 / vec2(textureSize(uHdrColorTex, 0));

    // Fast Subpixel Edge Anti-Aliasing (FXAA-lite preserving sharp aircraft edges & gunsight)
    vec3 rgbM  = AcesFilmic(SampleHdrWithBloom(inUv));
    vec3 rgbNW = AcesFilmic(SampleHdrWithBloom(inUv + vec2(-1.0, -1.0) * invRes));
    vec3 rgbNE = AcesFilmic(SampleHdrWithBloom(inUv + vec2( 1.0, -1.0) * invRes));
    vec3 rgbSW = AcesFilmic(SampleHdrWithBloom(inUv + vec2(-1.0,  1.0) * invRes));
    vec3 rgbSE = AcesFilmic(SampleHdrWithBloom(inUv + vec2( 1.0,  1.0) * invRes));

    const vec3 lumaW = vec3(0.299, 0.587, 0.114);
    float lumaM  = dot(rgbM,  lumaW);
    float lumaNW = dot(rgbNW, lumaW);
    float lumaNE = dot(rgbNE, lumaW);
    float lumaSW = dot(rgbSW, lumaW);
    float lumaSE = dot(rgbSE, lumaW);

    float lumaMin = min(lumaM, min(min(lumaNW, lumaNE), min(lumaSW, lumaSE)));
    float lumaMax = max(lumaM, max(max(lumaNW, lumaNE), max(lumaSW, lumaSE)));

    vec3 finalLdr = rgbM;
    if (lumaMax - lumaMin > max(0.035, lumaMax * 0.11)) {
        vec2 dir;
        dir.x = -((lumaNW + lumaNE) - (lumaSW + lumaSE));
        dir.y =  ((lumaNW + lumaSW) - (lumaNE + lumaSE));
        float dirReduce = max((lumaNW + lumaNE + lumaSW + lumaSE) * (0.25 * 0.125), 1.0 / 128.0);
        float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
        dir = clamp(dir * rcpDirMin, vec2(-6.0), vec2(6.0)) * invRes;

        vec3 rgbA = 0.5 * (
            AcesFilmic(SampleHdrWithBloom(inUv + dir * (1.0 / 3.0 - 0.5))) +
            AcesFilmic(SampleHdrWithBloom(inUv + dir * (2.0 / 3.0 - 0.5))));
        vec3 rgbB = rgbA * 0.5 + 0.25 * (
            AcesFilmic(SampleHdrWithBloom(inUv + dir * -0.5)) +
            AcesFilmic(SampleHdrWithBloom(inUv + dir *  0.5)));
        float lumaB = dot(rgbB, lumaW);
        finalLdr = (lumaB < lumaMin || lumaB > lumaMax) ? rgbA : rgbB;
    }

    // Subtle Sun Halo & Depth/Cloud-Transmittance-Occluded Lens Flares
    if (pc.sunScreenParams.w > 0.01 && pc.sunScreenParams.z > 0.01) {
        vec2 sunUv = pc.sunScreenParams.xy;
        // Sample 5 depth taps around sun screen UV to verify sun is at far plane (Reversed-Z == 0.0)!
        float depthVis = 0.0;
        const vec2 dOff[5] = vec2[5](vec2(0,0), vec2(-2,0), vec2(2,0), vec2(0,-2), vec2(0,2));
        for (int i = 0; i < 5; ++i) {
            vec2 suv = sunUv + dOff[i] * invRes * 2.0;
            if (suv.x >= 0.0 && suv.x <= 1.0 && suv.y >= 0.0 && suv.y <= 1.0) {
                float d = texture(uOpaqueDepthTex, suv).r;
                if (d < 1e-5) depthVis += 0.2;
            }
        }

        float flareVis = depthVis * pc.sunScreenParams.z;
        if (flareVis > 0.01) {
            float aspect = pc.exposureBloomSrgb.w;
            vec2 toCenter = vec2(0.5) - sunUv;

            // Subtle warm halo around sun
            vec2 dSun = (inUv - sunUv) * vec2(aspect, 1.0);
            float halo = exp(-length(dSun) * 9.5) * 0.14;

            // 3 restrained lens flare ghosts along optical axis
            const float ghostScales[3] = float[3](0.45, 0.95, 1.48);
            const float ghostRadii[3]  = float[3](0.042, 0.068, 0.052);
            const vec3 ghostTints[3]   = vec3[3](
                vec3(1.0, 0.72, 0.36),
                vec3(0.45, 0.82, 1.0),
                vec3(1.0, 0.58, 0.28)
            );
            vec3 ghosts = vec3(0.0);
            for (int g = 0; g < 3; ++g) {
                vec2 gPos = sunUv + toCenter * ghostScales[g];
                float dg = length((inUv - gPos) * vec2(aspect, 1.0)) / ghostRadii[g];
                float disk = smoothstep(1.0, 0.45, dg) * (0.5 + 0.5 * smoothstep(0.65, 0.95, dg));
                ghosts += ghostTints[g] * (disk * 0.055);
            }

            finalLdr = clamp(finalLdr + (vec3(1.0, 0.82, 0.54) * halo + ghosts) * flareVis, 0.0, 1.0);
        }
    }

    if (pc.exposureBloomSrgb.z > 0.5) {
        finalLdr = LinearToSrgb(finalLdr);
    }
    outSwapchainColor = vec4(finalLdr, 1.0);
}
