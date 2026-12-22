#version 450
#include "common.glsl"

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUV;
layout(location = 4) in vec4 inColor;

layout(push_constant) uniform TransPC {
    mat4 model;
    vec4 colorAlpha;     // rgb = tint/color, a = opacity/alpha
    vec4 params;         // x = mode (0=canopy, 1=propDisk, 2=particle/tracer, 3=decal, 4=waterRipple), y = spinPhase/emissive, z = softDepth, w = cloudAtten
} pc;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUV;
layout(location = 3) out vec4 outColor;

void main() {
    vec4 wp = pc.model * vec4(inPos, 1.0);
    outWorldPos = wp.xyz;
    int mode = int(pc.params.x + 0.5);
    if (mode == 2) {
        // Pre-evaluate macro cloud shadow & in-cloud density once per billboard vertex instead of per fragment!
        float hf;
        float cloudSh = EvalCloudShadow(wp.xyz);
        float inCloud = SampleCloudMacro(wp.xyz, g.cameraPosTime.w, hf);
        outNormal = vec3(inNormal.x, cloudSh, inCloud); // x = per-particle emissive, y = cloudSh, z = inCloud
    } else if (mode == 5) {
        float hf;
        float cloudDens = SampleCloudMacro(wp.xyz, g.cameraPosTime.w, hf);
        outNormal = vec3(0.0, 1.0, cloudDens);
    } else {
        outNormal = normalize(mat3(pc.model) * inNormal);
    }
    outUV = inUV;
    outColor = inColor * pc.colorAlpha;
    gl_Position = g.viewProj * wp;
}
