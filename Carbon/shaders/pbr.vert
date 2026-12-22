#version 450

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUv;
layout(location = 4) in vec4 inColor;
layout(location = 5) in vec4 inPbr;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outLocalPos;
layout(location = 2) out vec3 outNormal;
layout(location = 3) out vec4 outTangent;
layout(location = 4) out vec2 outUv;
layout(location = 5) out vec4 outColor;
layout(location = 6) out vec4 outPbr;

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

layout(push_constant) uniform ObjectPush {
    mat4 model;
    vec4 tintAndMode;    // xyz = tint, w = alphaMul
    vec4 customParams;   // x = envReflectScale, y = propAngleOrRpm, z = decalStart, w = decalCount
} pc;

void main() {
    vec3 localP = inPos;

    // Live wind flutter on windsock fabric mesh (flagged by inPbr.z == 3.0)
    if (abs(inPbr.z - 3.0) < 0.1) {
        float tSock = clamp(inUv.y, 0.0, 1.0);
        float t = ubo.cameraPosTime.w;
        localP.x += sin(t * 6.5 - tSock * 5.2) * (0.16 * tSock * tSock);
        localP.y += cos(t * 8.2 - tSock * 6.0) * (0.09 * tSock * tSock);
    }

    vec4 wp = pc.model * vec4(localP, 1.0);
    mat3 normalMat = mat3(pc.model);

    outWorldPos = wp.xyz;
    outLocalPos = localP;
    outNormal = normalize(normalMat * inNormal);
    outTangent = vec4(normalize(normalMat * inTangent.xyz), inTangent.w);
    outUv = inUv;
    outColor = vec4(inColor.rgb * pc.tintAndMode.rgb, inColor.a * pc.tintAndMode.a);
    outPbr = inPbr;

    gl_Position = ubo.viewProj * wp;
}
