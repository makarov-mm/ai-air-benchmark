#version 450
#extension GL_GOOGLE_include_directive : require
// BREAKWATER - camera facing particle sprites (smoke, fire, spray, dust, fragments).
#include "common.glsl"
layout(location = 0) in vec4 inPosSize; // camera relative center, half size
layout(location = 1) in vec4 inColor;
layout(location = 2) in vec4 inParams;  // rotation, atlas cell, heat, soft fade distance
layout(location = 0) out vec3 vRel;
layout(location = 1) out vec2 vAtlasUv;
layout(location = 2) out vec4 vColor;
layout(location = 3) out vec3 vParams;  // heat, soft distance, cell
layout(location = 4) flat out vec3 vRight;
layout(location = 5) flat out vec3 vUp;
void main() {
    const vec2 corners[6] = vec2[6](vec2(-1.0, -1.0), vec2(1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, -1.0), vec2(1.0, 1.0), vec2(-1.0, 1.0));
    vec2 corner = corners[gl_VertexIndex];
    vec3 center = inPosSize.xyz;
    vec3 f = normalize(center);
    vec3 right = normalize(cross(f, vec3(0.0, 1.0, 0.0)) + vec3(1e-5, 0.0, 0.0));
    vec3 up = cross(right, f);
    float cs = cos(inParams.x), sn = sin(inParams.x);
    vec2 rc = vec2(corner.x * cs - corner.y * sn, corner.x * sn + corner.y * cs);
    vec3 r2 = right * cs + up * sn, u2 = up * cs - right * sn;
    vRel = center + (right * rc.x + up * rc.y) * inPosSize.w;
    float cell = inParams.y;
    vec2 cellOrigin = vec2(mod(cell, 4.0), floor(cell / 4.0));
    vAtlasUv = (cellOrigin + corner * vec2(0.5, -0.5) + 0.5) * 0.25;
    vColor = inColor;
    vParams = vec3(inParams.z, inParams.w, cell);
    vRight = r2;
    vUp = u2;
    gl_Position = u.viewProj * vec4(vRel, 1.0);
}
