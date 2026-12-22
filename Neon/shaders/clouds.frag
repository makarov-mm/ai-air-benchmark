#version 450
#include "common.glsl"

layout(set = 1, binding = 0) uniform sampler2D uSceneDepth;
layout(set = 1, binding = 1) uniform sampler2D uPrevCloud;
layout(set = 1, binding = 2) uniform sampler2D uPrevDepth;

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outCloud; // rgb = in-scattered HDR radiance, a = transmittance T

float InterleavedGradientNoise(vec2 pixel) {
    vec3 magic = vec3(0.06711056, 0.00583715, 52.9829189);
    return fract(magic.z * fract(dot(pixel, magic.xy)));
}

float HenyeyGreenstein(float cosTheta, float gParam) {
    float g2 = gParam * gParam;
    return (1.0 - g2) / (4.0 * PI * pow(max(1.0 + g2 - 2.0 * gParam * cosTheta, 0.001), 1.5));
}

vec3 ReconstructWorldPos(vec2 uv, float depthVal) {
    vec2 ndc = uv * 2.0 - 1.0;
    vec4 wp = g.invViewProj * vec4(ndc, depthVal, 1.0);
    return wp.xyz / wp.w;
}

void main() {
    vec3 camPos = g.cameraPosTime.xyz;
    float timeSec = g.cameraPosTime.w;

    float sceneDepth = texture(uSceneDepth, inUV).r;
    vec3 rayFar = ReconstructWorldPos(inUV, 0.0001);
    vec3 rayDir = normalize(rayFar - camPos);

    float maxDist = 42000.0;
    if (sceneDepth > 0.00001) {
        vec3 hitWorld = ReconstructWorldPos(inUV, sceneDepth);
        maxDist = min(maxDist, length(hitWorld - camPos));
    }

    const float slabMinY = 640.0;
    const float slabMaxY = 2180.0;
    float tStart = 0.0;
    float tEnd = maxDist;

    if (abs(rayDir.y) > 1e-4) {
        float t0 = (slabMinY - camPos.y) / rayDir.y;
        float t1 = (slabMaxY - camPos.y) / rayDir.y;
        tStart = max(0.0, min(t0, t1));
        tEnd   = min(maxDist, max(t0, t1));
    } else if (camPos.y < slabMinY || camPos.y > slabMaxY) {
        outCloud = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    vec3 accumLight = vec3(0.0);
    float transmittance = 1.0;

    if (tEnd > tStart + 2.0) {
        int cloudQual = int(g.qualityParams.y + 0.5);
        int maxSteps = (cloudQual >= 2) ? 56 : ((cloudQual == 1) ? 40 : 28);
        float marchLen = min(tEnd - tStart, 22000.0);
        float stepLen = marchLen / float(maxSteps);

        float jitter = fract(InterleavedGradientNoise(gl_FragCoord.xy) + float(g.counts.w & 63) * 0.61803399);
        float t = tStart + jitter * stepLen;

        vec3 sunDir = normalize(g.sunDirIntensity.xyz);
        float cosTheta = dot(rayDir, sunDir);
        float phase = mix(HenyeyGreenstein(cosTheta, 0.68), HenyeyGreenstein(cosTheta, -0.25), 0.28);

        vec3 sunCol = g.sunColorExposure.rgb * g.sunDirIntensity.w * 0.92;
        vec3 skyTopAmb = vec3(0.32, 0.44, 0.64);
        vec3 skyBotAmb = vec3(0.11, 0.15, 0.23); // Deeper cool slate-blue shadowed cumulus bases!
        vec3 horizCol = EvalProceduralSky(vec3(rayDir.x, max(rayDir.y, 0.04), rayDir.z), false);

        const float sigmaT = 0.0115;

        for (int i = 0; i < maxSteps; ++i) {
            if (t >= tEnd || transmittance < 0.025) break;
            vec3 pos = camPos + rayDir * t;
            float hFrac = 0.5;
            float dens = SampleCloudDensityDetailed(pos, timeSec, hFrac);

            if (dens > 0.004) {
                float softEdge = clamp((tEnd - t) / 48.0, 0.0, 1.0);
                float nearClear = smoothstep(8.0, 34.0, t);
                dens *= softEdge * nearClear;

                if (dens > 0.003) {
                    // 5-step directional self-shadowing toward sun (detailed near folds, macro broad occlusion far)
                    float sunOD = 0.0;
                    float sDist = 32.0;
                    for (int s = 0; s < 5; ++s) {
                        vec3 sp = pos + sunDir * sDist;
                        float shf;
                        float sd = (s < 3) ? SampleCloudDensityDetailed(sp, timeSec, shf)
                                           : SampleCloudMacro(sp, timeSec, shf) * 0.85;
                        sunOD += sd * sDist * sigmaT * 0.72;
                        sDist *= 1.85;
                    }
                    float beer = exp(-sunOD);
                    float powder = 1.0 - exp(-sunOD * 1.9);
                    // Multi-scattering energy: crisp sunlit cauliflower ridges + deep shadowed underbellies
                    float directEnergy = max(beer * mix(0.68, 1.48, powder), exp(-sunOD * 0.25) * 0.34);

                    vec3 ambientCol = mix(skyBotAmb, skyTopAmb, smoothstep(0.05, 0.85, hFrac));
                    vec3 directCol  = sunCol * directEnergy * (0.42 + 1.95 * phase);

                    vec3 stepScatter = directCol + ambientCol * (0.55 + 0.45 * hFrac);
                    float distFog = 1.0 - exp(-t * 0.000032);
                    stepScatter = mix(stepScatter, horizCol, distFog * 0.68);

                    float stepExt = dens * sigmaT * stepLen;
                    float stepTrans = exp(-stepExt);
                    accumLight += transmittance * stepScatter * (1.0 - stepTrans);
                    transmittance *= stepTrans;
                }
            }
            t += stepLen;
        }
    }

    vec4 currCloud = vec4(accumLight, transmittance);

    bool allowTemporal = (g.qualityParams.w < 0.5) && (g.qualityParams.y >= 1.0);
    if (allowTemporal) {
        float reprDist = (sceneDepth > 0.00001) ? maxDist : 3200.0;
        vec3 reprWorld = camPos + rayDir * reprDist;
        vec4 prevClip = g.prevViewProj * vec4(reprWorld, 1.0);
        if (prevClip.w > 0.01) {
            vec2 prevUV = (prevClip.xy / prevClip.w) * 0.5 + 0.5;
            if (prevUV.x > 0.01 && prevUV.x < 0.99 && prevUV.y > 0.01 && prevUV.y < 0.99) {
                float prevD = texture(uPrevDepth, prevUV).r;
                float depthDiff = abs(sceneDepth - prevD);
                float reject = smoothstep(0.0004, 0.003, depthDiff);
                float uvMove = length(prevUV - inUV);
                reject = max(reject, smoothstep(0.015, 0.06, uvMove));
                if (sceneDepth > 0.003) reject = 1.0;

                vec4 hist = texture(uPrevCloud, prevUV);
                float blend = mix(0.72, 0.0, reject);
                currCloud = mix(currCloud, hist, blend);
            }
        }
    }

    outCloud = currCloud;
}
