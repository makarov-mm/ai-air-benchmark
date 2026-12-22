#version 450
#include "common.glsl"

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUV;
layout(location = 4) in vec4 inColor;

layout(push_constant) uniform MeshPC {
    mat4 model;
    vec4 tintAndFlags;   // rgb = tint, w = emissive/damageFlash
    vec4 extraParams;    // x = uvScale, y = roughBias, z = windFlutter, w = flags (1=runway, 2=aircraft, 3=prop)
} pc;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec4 outTangent;
layout(location = 3) out vec2 outUV;
layout(location = 4) out vec4 outColor;

void main() {
    vec3 localPos = inPos;
    // Animate windsock cloth fluttering smoothly in the 3 m/s north wind!
    if (pc.extraParams.z > 0.01) {
        float dist = max(localPos.z, 0.0);
        float t = g.cameraPosTime.w;
        float sway = sin(t * 5.2 - dist * 2.1) * 0.14 * (dist / 3.5) * pc.extraParams.z;
        float droop = -0.09 * dist * (0.75 + 0.25 * cos(t * 3.7 - dist * 1.4));
        localPos.x += sway;
        localPos.y += droop;
    }

    vec4 wp = pc.model * vec4(localPos, 1.0);
    mat3 normMat = mat3(pc.model);
    outWorldPos = wp.xyz;
    outNormal = normalize(normMat * inNormal);
    outTangent = vec4(normalize(normMat * inTangent.xyz), inTangent.w);
    outUV = inUV * max(pc.extraParams.x, 0.001);
    outColor = vec4(inColor.rgb * pc.tintAndFlags.rgb, inColor.a);

    gl_Position = g.viewProj * wp;
}
