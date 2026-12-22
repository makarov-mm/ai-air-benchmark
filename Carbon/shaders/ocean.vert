#version 450

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUv;
layout(location = 4) in vec4 inColor;
layout(location = 5) in vec4 inPbr;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec4 outClipPos;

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
    // Center concentric radial grid under camera XZ so ocean extends seamlessly to 62 km horizon!
    vec3 wp = vec3(inPos.x + ubo.cameraPosTime.x, 0.0, inPos.z + ubo.cameraPosTime.z);
    float dist = length(wp.xz - ubo.cameraPosTime.xz);
    float waveFade = 1.0 - smoothstep(400.0, 4500.0, dist);
    float t = ubo.cameraPosTime.w;

    if (waveFade > 0.005) {
        // Wind-driven wave displacement moving southward (+Z) with 3 m/s north wind
        float w1 = sin(wp.z * 0.095 - t * 1.65 + wp.x * 0.022) * 0.24;
        float w2 = sin(wp.z * 0.210 - t * 2.35 - wp.x * 0.085) * 0.11;
        float w3 = cos(wp.x * 0.340 + wp.z * 0.280 - t * 3.10) * 0.05;
        wp.y += (w1 + w2 + w3) * waveFade;
    }

    outWorldPos = wp;
    vec4 clip = ubo.viewProj * vec4(wp, 1.0);
    outClipPos = clip;
    gl_Position = clip;
}
