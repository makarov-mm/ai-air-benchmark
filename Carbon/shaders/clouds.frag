#version 450

layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outCloudPremulTrans; // rgb = scattered light, a = transmittance

layout(set = 0, binding = 0) uniform SceneUBO {
    mat4 view;
    mat4 proj;
    mat4 viewProj;
    mat4 invViewProj;
    mat4 prevViewProj;
    mat4 shadowViewProj[3];
    vec4 shadowSplits;
    vec4 cameraPosTime;
    vec4 sunDirIntensity;
    vec4 sunColorExposure;
    vec4 skyHorizonColor;
    vec4 skyZenithColor;
    vec4 viewportParams;
    vec4 qualityParams;
    vec4 wheelContactWorld[3];
    vec4 flashLightPosRadius[8];
    vec4 flashLightColorIntensity[8];
} ubo;

layout(set = 1, binding = 0) uniform sampler2D uOpaqueDepthTex;
layout(set = 1, binding = 1) uniform sampler2D uPrevCloudTex;

float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.23);
    return fract(p.x * p.y);
}

float Hash31(vec3 p) {
    p = fract(p * vec3(127.1, 311.7, 74.7));
    p += dot(p, p.yzx + 19.19);
    return fract((p.x + p.y) * p.z);
}

float ValueNoise2D(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(
        mix(Hash21(i), Hash21(i + vec2(1.0, 0.0)), f.x),
        mix(Hash21(i + vec2(0.0, 1.0)), Hash21(i + vec2(1.0, 1.0)), f.x),
        f.y);
}

float ValueNoise3D(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float n000 = Hash31(i + vec3(0, 0, 0));
    float n100 = Hash31(i + vec3(1, 0, 0));
    float n010 = Hash31(i + vec3(0, 1, 0));
    float n110 = Hash31(i + vec3(1, 1, 0));
    float n001 = Hash31(i + vec3(0, 0, 1));
    float n101 = Hash31(i + vec3(1, 0, 1));
    float n011 = Hash31(i + vec3(0, 1, 1));
    float n111 = Hash31(i + vec3(1, 1, 1));
    return mix(
        mix(mix(n000, n100, f.x), mix(n010, n110, f.x), f.y),
        mix(mix(n001, n101, f.x), mix(n011, n111, f.x), f.y),
        f.z);
}

float Fbm2D(vec2 p) {
    float s = 0.0;
    float a = 0.5;
    for (int i = 0; i < 4; ++i) {
        s += a * ValueNoise2D(p);
        p *= 2.05;
        a *= 0.52;
    }
    return s / 0.945;
}

float Fbm3D(vec3 p) {
    float s = 0.0;
    float a = 0.5;
    for (int i = 0; i < 3; ++i) {
        s += a * ValueNoise3D(p);
        p *= 2.12;
        a *= 0.5;
    }
    return s / 0.875;
}

// Mirrors World::SampleCloudDensity in C++ (clear runway, West Channel bank, East Ridge bank, 35% cumulus, 3 m/s north wind)
float SampleCloudDensity(vec3 worldPos, float timeSec) {
    if (worldPos.y < 650.0 || worldPos.y > 2150.0) return 0.0;

    float advX = worldPos.x;
    float advZ = worldPos.z - ubo.skyZenithColor.w * timeSec;
    float east = advX;
    float north = -advZ;

    // Clear opening directly over home runway
    float rwyDist = length(vec2(worldPos.x / 950.0, (-worldPos.z) / 1350.0));
    float rwyClear = smoothstep(0.70, 1.25, rwyDist);
    if (rwyClear <= 0.001) return 0.0;

    // Hero cloud banks: West of channel & over Eastern Ridge of North Island + North horizon towers
    float westBankBoost  = 0.42 * smoothstep(1.25, 0.25, length(vec2((east + 1350.0) / 1350.0, (north - 3400.0) / 1850.0)));
    float eastBankBoost  = 0.45 * smoothstep(1.25, 0.25, length(vec2((east - 1450.0) / 1250.0, (north - 6350.0) / 1650.0)));
    float northHorizBoost = 0.26 * smoothstep(1.25, 0.35, length(vec2((east - 150.0) / 2200.0, (north - 6800.0) / 1800.0)));

    float macro = Fbm2D(vec2(advX, advZ) * 0.00028);
    float coverage = clamp((macro + westBankBoost + eastBankBoost + northHorizBoost - 0.54) * 2.25, 0.0, 1.0) * rwyClear;
    if (coverage <= 0.001) return 0.0;

    float baseVar = ValueNoise2D(vec2(advX, advZ) * 0.0007) * 2.0 - 1.0;
    float cloudBase = 750.0 + 85.0 * baseVar - 60.0 * coverage;
    float cloudTop  = 1480.0 + 600.0 * coverage;
    if (worldPos.y <= cloudBase || worldPos.y >= cloudTop) return 0.0;

    float hFrac = (worldPos.y - cloudBase) / max(cloudTop - cloudBase, 1.0);
    float vertProfile = smoothstep(0.0, 0.16, hFrac) * smoothstep(1.0, 0.52, hFrac);

    // 3D cumulus billow shapes + fine edge erosion
    float billow = Fbm3D(vec3(advX, worldPos.y * 1.15, advZ) * 0.00145);
    float erosion = ValueNoise3D(vec3(advX, worldPos.y, advZ) * 0.0056);

    float raw = coverage * vertProfile * (0.68 * billow + 0.32 * erosion);
    return clamp((raw - 0.14) * 2.15, 0.0, 1.0);
}

float HenyeyGreenstein(float cosTheta, float g) {
    float g2 = g * g;
    return (1.0 - g2) / (4.0 * 3.14159265 * pow(max(1.0 + g2 - 2.0 * g * cosTheta, 1e-4), 1.5));
}

float LinearizeReversedZDepth(float revZ, float zNear, float zFar) {
    float A = zNear / (zFar - zNear);
    float B = (zFar * zNear) / (zFar - zNear);
    return B / max(revZ + A, 1e-7);
}

void main() {
    vec2 ndc = inUv * 2.0 - 1.0;
    vec4 farWorldH = ubo.invViewProj * vec4(ndc, 0.5, 1.0);
    vec3 farWorld = farWorldH.xyz / max(farWorldH.w, 1e-6);

    vec3 rayOrigin = ubo.cameraPosTime.xyz;
    vec3 toFar = farWorld - rayOrigin;
    vec3 rayDir = normalize(toFar);

    // Reconstruct exact world distance to opaque geometry at this pixel
    float revZ = texture(uOpaqueDepthTex, inUv).r;
    const float zNear = 0.25;
    const float zFar = 65000.0;
    float maxSceneDist = zFar;
    if (revZ > 1e-6) {
        // Linear view-space Z depth -> convert along rayDir via dot(rayDir, camForward)
        vec3 camFwd = -normalize(vec3(ubo.view[0][2], ubo.view[1][2], ubo.view[2][2]));
        float viewZ = LinearizeReversedZDepth(revZ, zNear, zFar);
        maxSceneDist = viewZ / max(dot(rayDir, camFwd), 0.05);
    }

    // Intersect ray with horizontal cloud altitude slab [650, 2150]
    const float slabBot = 650.0;
    const float slabTop = 2150.0;
    float tEnter = 0.0;
    float tExit = 0.0;

    if (abs(rayDir.y) < 1e-5) {
        if (rayOrigin.y < slabBot || rayOrigin.y > slabTop) {
            outCloudPremulTrans = vec4(0.0, 0.0, 0.0, 1.0);
            return;
        }
        tEnter = 0.0;
        tExit = 26000.0;
    } else {
        float t0 = (slabBot - rayOrigin.y) / rayDir.y;
        float t1 = (slabTop - rayOrigin.y) / rayDir.y;
        tEnter = max(0.0, min(t0, t1));
        tExit  = min(28000.0, max(t0, t1));
    }

    tExit = min(tExit, maxSceneDist);
    if (tExit <= tEnter + 1.0) {
        outCloudPremulTrans = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    int numSteps = clamp(int(ubo.qualityParams.x + 0.5), 16, 56);
    float marchSpan = min(tExit - tEnter, 16000.0);
    float stepSize = marchSpan / float(numSteps);

    // Subtle spatial interleaved gradient jitter (static in world/screen without crawling!)
    float ign = fract(52.9829189 * fract(dot(floor(gl_FragCoord.xy), vec2(0.06711056, 0.00583715))));
    float tCurr = tEnter + ign * stepSize;

    vec3 sunDir = normalize(ubo.sunDirIntensity.xyz);
    float cosAngle = dot(rayDir, sunDir);
    // Dual-lobe Henyey-Greenstein phase for silver-lined sun-facing edges + soft back-scatter
    float phase = mix(HenyeyGreenstein(cosAngle, -0.25), HenyeyGreenstein(cosAngle, 0.72), 0.72);
    phase = clamp(phase * 2.4 + 0.35, 0.25, 3.6);

    vec3 sunLightColor = ubo.sunColorExposure.xyz * (ubo.sunDirIntensity.w * 0.52);
    vec3 skyBaseColor  = mix(vec3(0.20, 0.26, 0.35), ubo.skyZenithColor.xyz * 0.75 + ubo.skyHorizonColor.xyz * 0.45, 0.55);

    vec3 accumLight = vec3(0.0);
    float transmittance = 1.0;
    float timeSec = ubo.cameraPosTime.w;
    float weightedCloudDist = tEnter;
    float weightSum = 0.0;

    for (int i = 0; i < numSteps; ++i) {
        if (tCurr >= tExit || transmittance < 0.015) break;
        vec3 pos = rayOrigin + rayDir * tCurr;

        float density = SampleCloudDensity(pos, timeSec);
        if (density > 0.002) {
            // 3-step directional sun self-shadowing toward (az=285, el=22)
            float sunOptical = 0.0;
            sunOptical += SampleCloudDensity(pos + sunDir * 45.0,  timeSec) * 45.0;
            sunOptical += SampleCloudDensity(pos + sunDir * 125.0, timeSec) * 80.0;
            sunOptical += SampleCloudDensity(pos + sunDir * 290.0, timeSec) * 165.0;

            float sunTrans = exp(-sunOptical * 0.0068);
            // Powder sugar dark-crevice / bright-rim effect
            float powder = 1.0 - 0.55 * exp(-density * 6.5);
            float heightGrad = clamp((pos.y - 680.0) / 1200.0, 0.0, 1.0);

            vec3 ambientCloud = skyBaseColor * mix(0.42, 1.05, heightGrad);
            vec3 directCloud  = sunLightColor * (sunTrans * powder * phase);
            vec3 sampleRadiance = ambientCloud + directCloud;

            // Distance atmospheric haze blend on distant clouds (> 12 km)
            float distHaze = 1.0 - exp(-tCurr * 0.000038);
            sampleRadiance = mix(sampleRadiance, ubo.skyHorizonColor.xyz * 1.15, clamp(distHaze, 0.0, 0.82));

            float sigmaE = density * 0.0085;
            float stepTrans = exp(-sigmaE * stepSize);
            // Analytic energy-conserving step integration
            vec3 stepScatter = sampleRadiance * (1.0 - stepTrans);

            accumLight += transmittance * stepScatter;
            weightedCloudDist += tCurr * (transmittance * (1.0 - stepTrans));
            weightSum += transmittance * (1.0 - stepTrans);
            transmittance *= stepTrans;
        }

        // Soft depth transition right before opaque terrain/aircraft intersection
        tCurr += stepSize;
    }

    vec4 currentRes = vec4(accumLight, transmittance);

    // Temporal stabilization with strict disocclusion, foreground-object & camera-cut rejection
    // (Prevents ghost trails behind wings & propellers!)
    bool cameraCut = (ubo.qualityParams.z > 0.5);
    bool hasCloseForeground = (maxSceneDist < 320.0);
    if (!cameraCut && !hasCloseForeground && weightSum > 0.02) {
        float avgDist = weightedCloudDist / max(weightSum, 1e-4);
        vec3 cloudWorldRep = rayOrigin + rayDir * avgDist + vec3(0.0, 0.0, ubo.skyZenithColor.w * 0.016);
        vec4 prevClip = ubo.prevViewProj * vec4(cloudWorldRep, 1.0);
        if (prevClip.w > 0.0) {
            vec2 prevUv = (prevClip.xy / prevClip.w) * 0.5 + 0.5;
            if (prevUv.x > 0.01 && prevUv.x < 0.99 && prevUv.y > 0.01 && prevUv.y < 0.99) {
                vec4 history = texture(uPrevCloudTex, prevUv);
                currentRes = mix(currentRes, history, 0.72);
            }
        }
    }

    outCloudPremulTrans = currentRes;
}
