#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - fixed scenery and movable objects that share the scenery vertex format.
#include "common.glsl"
layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec4 inColor;
layout(location = 0) out vec3 vRel;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec2 vUv;
layout(location = 3) out vec3 vColor;
layout(location = 4) flat out int vMaterial;
layout(push_constant) uniform Push { mat4 model; vec4 params; } pc; // params: x fabric flutter, y time, z debris paint, w tone
void main() {
    vec3 p = inPos;
    if (pc.params.x > 0.5) {
        // Cloth flutter grows toward the free end of the sleeve.
        float k = p.z * 0.035;
        p.x += sin(p.z * 3.1 - pc.params.y * 7.0) * k;
        p.y += sin(p.z * 2.3 - pc.params.y * 5.3 + 1.3) * k;
    }
    vec4 world = pc.model * vec4(p, 1.0);
    vRel = world.xyz - u.camPos.xyz;
    vNormal = mat3(pc.model) * inNormal;
    vUv = inUv;
    vColor = inColor.rgb;
    vMaterial = int(inColor.a * 255.0 + 0.5);
    gl_Position = u.viewProj * vec4(vRel, 1.0);
}
