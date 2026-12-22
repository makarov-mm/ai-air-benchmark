#version 450

layout(location = 0) in vec2 inUv;
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec4 inParams; // x = kind, y = cloudTrans, z = softDepthScale, w = ageFrac
layout(location = 3) in vec4 inClipPos;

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

layout(set = 1, binding = 0) uniform sampler2D uOpaqueDepthTex;

float LinearizeReversedZDepth(float revZ, float zNear, float zFar) {
    float A = zNear / (zFar - zNear);
    float B = (zFar * zNear) / (zFar - zNear);
    return B / max(revZ + A, 1e-7);
}

void main() {
    vec2 centered = inUv * 2.0 - 1.0;
    float r = length(centered);
    if (r > 1.0) discard;

    int kind = int(inParams.x + 0.5);
    float alphaShape = 1.0;
    vec3 rgb = inColor.rgb;

    if (kind == 6) {
        // Expanding Water Foam Ring!
        float ring1 = smoothstep(0.60, 0.80, r) * smoothstep(1.0, 0.86, r);
        float ring2 = smoothstep(0.28, 0.42, r) * smoothstep(0.56, 0.44, r) * 0.55;
        alphaShape = ring1 + ring2;
    } else if (kind == 9) {
        // Ground Scorch Mark
        alphaShape = pow(1.0 - r, 1.35);
    } else if (kind == 2 || kind == 3) {
        // Fireball Flash / Glowing Spark
        alphaShape = pow(1.0 - r, 1.85);
        rgb *= (1.0 + 0.75 * (1.0 - r));
    } else {
        // Billowy Smoke / Water Spray / Dust Plume: volumetric sphere normal shading!
        float zSphere = sqrt(max(0.0, 1.0 - r * r));
        vec3 localN = normalize(vec3(centered.x, -centered.y, zSphere));
        // Approximate world sun lighting across smoke puff
        float sunWrap = clamp(dot(localN, normalize(vec3(-0.6, 0.65, 0.45))) * 0.5 + 0.5, 0.0, 1.0);
        vec3 sunLit = ubo.sunColorExposure.xyz * (0.45 + 0.75 * sunWrap) + ubo.skyZenithColor.xyz * 0.25;
        rgb *= sunLit;
        alphaShape = smoothstep(1.0, 0.18, r);
    }

    // Soft-particle depth intersection fade against terrain/ocean/aircraft
    vec2 screenUv = (inClipPos.xy / max(inClipPos.w, 1e-6)) * 0.5 + 0.5;
    float sceneRevZ = texture(uOpaqueDepthTex, clamp(screenUv, vec2(0.001), vec2(0.999))).r;
    float partRevZ  = inClipPos.z / max(inClipPos.w, 1e-6);

    float softFade = 1.0;
    if (sceneRevZ > 1e-6 && kind != 6 && kind != 9) {
        float sceneDist = LinearizeReversedZDepth(sceneRevZ, 0.25, 65000.0);
        float partDist  = LinearizeReversedZDepth(partRevZ,  0.25, 65000.0);
        if (partDist > sceneDist) discard;
        softFade = clamp((sceneDist - partDist) / max(inParams.z, 0.15), 0.0, 1.0);
    }

    float finalAlpha = clamp(inColor.a * alphaShape * softFade * inParams.y, 0.0, 1.0);
    if (finalAlpha < 0.003) discard;

    // Premultiplied-friendly or standard alpha output
    outColor = vec4(rgb, finalAlpha);
}
