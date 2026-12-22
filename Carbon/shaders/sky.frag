#version 450

layout(location = 0) in vec2 inUv;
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

vec3 ComputeProceduralSky(vec3 dir, vec3 sunDir, float camAlt) {
    float upDot = clamp(dir.y, -1.0, 1.0);
    float sunDot = clamp(dot(dir, sunDir), -1.0, 1.0);

    // Altitude-dependent zenith darkening (richer deeper blue above 1.5 - 4 km)
    float altFactor = clamp(camAlt / 4500.0, 0.0, 1.0);
    vec3 zenith = mix(ubo.skyZenithColor.xyz, ubo.skyZenithColor.xyz * vec3(0.76, 0.80, 0.90), altFactor);
    vec3 horizon = ubo.skyHorizonColor.xyz;

    float tSky = pow(clamp(upDot, 0.0, 1.0), 0.52);
    vec3 sky = mix(horizon, zenith, tSky);

    // Below horizon (for cubemap lower hemisphere fallback): deep blue-green sea bounce
    if (upDot < 0.0) {
        vec3 seaBounce = vec3(0.025, 0.075, 0.095);
        sky = mix(horizon * 0.82, seaBounce, clamp(-upDot * 3.5, 0.0, 1.0));
    }

    // Late-afternoon Mie forward scatter glow & warm horizon aureole around 285-deg sun
    float mieGlow = pow(max(sunDot, 0.0), 6.0) * 0.36 + pow(max(sunDot, 0.0), 48.0) * 0.65;
    float horizonWarmth = exp(-abs(upDot) * 5.5) * pow(max(sunDot, 0.0), 2.2) * 0.48;
    sky += ubo.sunColorExposure.xyz * (mieGlow + horizonWarmth);

    // Crisp solar disk (~0.53 deg angular diameter -> cos ~ 0.99995, softened slightly for AA)
    float sunDisk = smoothstep(0.99978, 0.99993, sunDot) * smoothstep(-0.02, 0.02, upDot);
    sky += ubo.sunColorExposure.xyz * (sunDisk * 26.0);

    // In-cloud whiteout veil when camera flies directly through a cumulus cloud
    float inCloud = clamp(ubo.qualityParams.w, 0.0, 1.0);
    if (inCloud > 0.001) {
        vec3 cloudFogCol = mix(vec3(0.62, 0.66, 0.72), vec3(0.95, 0.90, 0.84), 0.45);
        sky = mix(sky, cloudFogCol, clamp(inCloud * 0.92, 0.0, 0.94));
    }
    return sky;
}

void main() {
    vec2 ndc = inUv * 2.0 - 1.0;
    // Unproject point on Reversed-Z far/mid plane (z = 0.5) to world space
    vec4 worldH = ubo.invViewProj * vec4(ndc, 0.5, 1.0);
    vec3 worldPos = worldH.xyz / max(worldH.w, 1e-6);
    vec3 rayDir = normalize(worldPos - ubo.cameraPosTime.xyz);

    vec3 col = ComputeProceduralSky(rayDir, normalize(ubo.sunDirIntensity.xyz), ubo.cameraPosTime.y);
    outColor = vec4(col, 1.0);
}
