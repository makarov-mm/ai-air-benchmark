#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec4 inClipPos;

layout(location = 0) out vec4 outColor;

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

layout(set = 0, binding = 5) uniform samplerCube uEnvCubemap;
layout(set = 1, binding = 0) uniform sampler2D uOpaqueDepthTex;

float Hash21(vec2 p) {
    p = fract(p * vec2(127.1, 311.7));
    p += dot(p, p + 34.23);
    return fract(p.x * p.y);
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

float LinearizeReversedZDepth(float revZ, float zNear, float zFar) {
    // revZ = (zFar * zNear / (zFar - zNear)) / dist - zNear / (zFar - zNear) ...
    // Actually from Proj: A = n / (f - n), B = (f * n) / (f - n), z_ndc = (-A * d + B) / d = B / d - A
    // => d = B / (revZ + A)!
    float A = zNear / (zFar - zNear);
    float B = (zFar * zNear) / (zFar - zNear);
    return B / max(revZ + A, 1e-7);
}

void main() {
    vec2 screenUv = (inClipPos.xy / max(inClipPos.w, 1e-6)) * 0.5 + 0.5;
    float sceneRevZ = texture(uOpaqueDepthTex, clamp(screenUv, vec2(0.001), vec2(0.999))).r;
    float waterRevZ = inClipPos.z / max(inClipPos.w, 1e-6);

    const float zNear = 0.25;
    const float zFar = 65000.0;
    float sceneDist = (sceneRevZ > 1e-6) ? LinearizeReversedZDepth(sceneRevZ, zNear, zFar) : zFar;
    float waterDist = LinearizeReversedZDepth(waterRevZ, zNear, zFar);
    float waterDepthRay = max(0.0, sceneDist - waterDist);

    vec3 V = normalize(ubo.cameraPosTime.xyz - inWorldPos);
    vec3 L = normalize(ubo.sunDirIntensity.xyz);
    float distCam = length(inWorldPos - ubo.cameraPosTime.xyz);
    float t = ubo.cameraPosTime.w;

    // Multi-scale wind-driven wave normals (blowing southward +Z at 3 m/s)
    // Attenuate high frequencies smoothly with distance so distant sun highlights stay rock-stable!
    float nearWeight = 1.0 - smoothstep(250.0, 3800.0, distCam);
    float midWeight  = 1.0 - smoothstep(1400.0, 15000.0, distCam);
    float farWeight  = 1.0 - smoothstep(6000.0, 36000.0, distCam);

    vec2 p = inWorldPos.xz;
    float dHx = 0.0;
    float dHz = 0.0;

    // Macro swell
    dHx += cos(p.y * 0.095 - t * 1.65 + p.x * 0.022) * (0.28 * 0.022) * farWeight;
    dHz += cos(p.y * 0.095 - t * 1.65 + p.x * 0.022) * (0.28 * 0.095) * farWeight;

    // Medium chop
    dHx += -cos(p.y * 0.21 - t * 2.35 - p.x * 0.085) * (0.16 * 0.085) * midWeight;
    dHz +=  cos(p.y * 0.21 - t * 2.35 - p.x * 0.085) * (0.16 * 0.210) * midWeight;

    // Fine wind ripples
    vec2 rUv1 = p * 0.36 + vec2(0.0, -t * 1.15);
    vec2 rUv2 = p * 1.05 + vec2(t * 0.25, -t * 1.85);
    float eps = 0.16;
    float n1x = ValueNoise2D(rUv1 + vec2(eps, 0.0)) - ValueNoise2D(rUv1 - vec2(eps, 0.0));
    float n1z = ValueNoise2D(rUv1 + vec2(0.0, eps)) - ValueNoise2D(rUv1 - vec2(0.0, eps));
    float n2x = ValueNoise2D(rUv2 + vec2(eps, 0.0)) - ValueNoise2D(rUv2 - vec2(eps, 0.0));
    float n2z = ValueNoise2D(rUv2 + vec2(0.0, eps)) - ValueNoise2D(rUv2 - vec2(0.0, eps));

    dHx += (n1x * 0.24 * midWeight + n2x * 0.18 * nearWeight);
    dHz += (n1z * 0.24 * midWeight + n2z * 0.18 * nearWeight);

    vec3 N = normalize(vec3(-dHx, 1.0, -dHz));

    // Moving cloud shadow over ocean
    float advX = p.x;
    float advZ = p.y - ubo.skyZenithColor.w * t;
    float rwyClear = smoothstep(0.70, 1.25, length(vec2(p.x / 950.0, (-p.y) / 1350.0)));
    float macroCloud = ValueNoise2D(vec2(advX, advZ) * 0.00045);
    float cloudCov = clamp((macroCloud - 0.52) * 1.9, 0.0, 1.0) * rwyClear;
    float cloudShadow = 1.0 - cloudCov * ubo.skyHorizonColor.w;

    // Depth-dependent coastal water color: turquoise shallows -> deep temperate blue-green ocean!
    float verticalDepthEst = waterDepthRay * max(abs(V.y), 0.14);
    vec3 shallowTurquoise = vec3(0.032, 0.235, 0.245);
    vec3 deepBlueGreen    = vec3(0.010, 0.058, 0.088);
    float deepFactor = 1.0 - exp(-verticalDepthEst * 0.16);
    vec3 waterBodyColor = mix(shallowTurquoise, deepBlueGreen, deepFactor) * (0.50 + 0.50 * cloudShadow);

    // Restrained Schlick Fresnel sky & dynamic cubemap reflection so deep blue-green sea reads richly!
    float NdotV = max(dot(N, V), 1e-4);
    float fresnel = 0.02 + 0.66 * pow(1.0 - NdotV, 4.5);
    vec3 R = reflect(-V, N);
    R.y = max(R.y, 0.03);
    vec3 envSky = textureLod(uEnvCubemap, R, 1.2).rgb * vec3(0.78, 0.88, 0.96);

    // Broken glittering sun-path GGX specular highlight (distance variance-filtered so horizon never shimmers!)
    float distRoughness = mix(0.065, 0.20, smoothstep(120.0, 14000.0, distCam));
    vec3 H = normalize(V + L);
    float a2 = pow(distRoughness, 4.0);
    float NdotH = max(dot(N, H), 0.0);
    float dTerm = (NdotH * NdotH * (a2 - 1.0) + 1.0);
    float D = a2 / max(3.14159265 * dTerm * dTerm, 1e-5);
    vec3 sunGlitter = ubo.sunColorExposure.xyz * ubo.sunDirIntensity.w * (D * 0.34 * max(dot(N, L), 0.04) * cloudShadow);

    // Breaking shoreline waves, cliff surf, breakwater/cargo-ship foam & subtle distant whitecaps!
    float foamNoise = ValueNoise2D(p * 0.16 + vec2(0.0, -t * 0.55)) * 0.6 +
                      ValueNoise2D(p * 0.52 + vec2(t * 0.2, -t * 0.9)) * 0.4;
    float surfWaveBand = sin(verticalDepthEst * 3.2 - t * 2.6 + foamNoise * 3.0);
    float shoreFoam = smoothstep(3.0, 0.15, verticalDepthEst) *
                      (smoothstep(0.18, 0.68, surfWaveBand * 0.5 + 0.5) * 0.72 + smoothstep(0.55, 0.05, verticalDepthEst));
    shoreFoam *= smoothstep(0.0, 0.35, foamNoise + 0.25);

    // Subtle organic multi-octave open-water whitecaps ONLY on breaking wave crests (no grid squares!)
    mat2 rotM = mat2(0.80, -0.60, 0.60, 0.80);
    vec2 wp1 = rotM * (p * 0.085 + vec2(0.0, -t * 0.45));
    vec2 wp2 = rotM * (wp1 * 2.35 + vec2(17.3, -t * 0.65));
    float wcFbm = ValueNoise2D(wp1) * 0.55 + ValueNoise2D(wp2) * 0.45;
    float swellCrest = 0.5 + 0.5 * sin(p.y * 0.095 - t * 1.65 + p.x * 0.022);
    float whitecap = smoothstep(0.80, 0.96, wcFbm * (0.72 + 0.34 * swellCrest)) * nearWeight * 0.22;
    float totalFoam = clamp(shoreFoam + whitecap, 0.0, 1.0);

    vec3 color = mix(waterBodyColor, envSky, clamp(fresnel, 0.0, 0.68)) + sunGlitter;
    vec3 foamColor = (ubo.sunColorExposure.xyz * 0.55 + ubo.skyHorizonColor.xyz * 0.45) * (0.55 + 0.45 * cloudShadow);
    color = mix(color, foamColor, totalFoam);

    // Dynamic explosion flash reflections on water!
    for (int f = 0; f < 8; ++f) {
        float fInt = ubo.flashLightColorIntensity[f].w;
        float fRad = ubo.flashLightPosRadius[f].w;
        if (fInt > 0.01 && fRad > 0.1) {
            vec3 toLight = ubo.flashLightPosRadius[f].xyz - inWorldPos;
            float d = length(toLight);
            if (d < fRad * 1.8) {
                float atten = pow(max(0.0, 1.0 - d / (fRad * 1.8)), 2.0);
                color += ubo.flashLightColorIntensity[f].xyz * (fInt * atten * 0.18);
            }
        }
    }

    // Soft shoreline alpha edge (< 0.18 m depth) + atmospheric perspective haze to horizon
    float edgeAlpha = clamp(verticalDepthEst / 0.14 + totalFoam * 0.8, 0.0, 1.0);
    if (sceneRevZ <= 1e-6) edgeAlpha = 1.0;

    float hazeAmount = 1.0 - exp(-distCam * 0.000042);
    vec3 hazeColor = mix(ubo.skyHorizonColor.xyz, ubo.sunColorExposure.xyz * 0.85,
                         pow(max(dot(-V, L), 0.0), 4.0) * 0.35);
    color = mix(color, hazeColor, clamp(hazeAmount, 0.0, 0.94));

    float inCloud = clamp(ubo.qualityParams.w, 0.0, 1.0);
    if (inCloud > 0.001) {
        float cloudFog = 1.0 - exp(-max(0.0, distCam - 18.0) * (0.0085 * inCloud));
        color = mix(color, vec3(0.76, 0.78, 0.80), clamp(cloudFog, 0.0, 0.96));
    }

    outColor = vec4(color, edgeAlpha);
}
