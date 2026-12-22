#version 450

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec4 inParams; // x = particleKind, y = cloudTransmittance, z = softDepthScale, w = unused

layout(location = 0) out vec2 outUv;
layout(location = 1) out vec4 outColor;
layout(location = 2) out vec4 outParams;
layout(location = 3) out vec4 outClipPos;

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

void main() {
    outUv = inUv;
    outColor = inColor;
    outParams = inParams;
    vec4 clip = ubo.viewProj * vec4(inWorldPos, 1.0);
    outClipPos = clip;
    gl_Position = clip;
}
