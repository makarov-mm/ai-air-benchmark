// Distant trees as camera-facing pictures captured from the matching direction.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree_common.glsl"
layout(constant_id = 0) const uint DEPTH_ONLY = 0u;
layout(push_constant, scalar) uniform Push { FrameData frame; Trees trees; float near; uint cascade; } pc;
layout(location = 0) out vec3 outRelative;
layout(location = 1) out vec2 outUv;
layout(location = 2) flat out vec2 outFrame;
layout(location = 3) flat out uint outKind;
layout(location = 4) flat out float outRotation;

void main() {
    TreeInstance tree = pc.trees.v[gl_InstanceIndex];
    FrameData f = pc.frame;
    vec3 center = tree.position - f.camera + vec3(0.0, tree.height * 0.5, 0.0);
    float distance_ = length(center);
    vec3 toward = DEPTH_ONLY != 0u ? f.sunDirection : -center / max(distance_, 0.01);
    vec3 right = normalize(cross(vec3(0.0, 1.0, 0.0), toward) + vec3(1e-5, 0.0, 0.0)), up = cross(toward, right);
    const vec2 CORNERS[6] = vec2[](vec2(-1, -1), vec2(1, -1), vec2(1, 1), vec2(-1, -1), vec2(1, 1), vec2(-1, 1));
    vec2 c = CORNERS[gl_VertexIndex % 6];
    outRelative = center + (right * c.x + up * c.y) * IMPOSTOR_HALF * tree.height;
    outUv = vec2(c.x, -c.y) * 0.5 + 0.5;
    vec3 local = rotateY(toward, -tree.rotation);
    float view = atan(local.x, local.z) / (2.0 * PI) * float(IMPOSTOR_VIEWS);
    float elevation = asin(clamp(local.y, -1.0, 1.0));
    float tilt = elevation < 0.32 ? 0.0 : (elevation < 0.88 ? 1.0 : 2.0);
    outFrame = vec2(mod(floor(view + 0.5), float(IMPOSTOR_VIEWS)), tilt);
    outKind = tree.kind;
    outRotation = tree.rotation;
    gl_Position = (DEPTH_ONLY != 0u ? f.shadowMatrix[pc.cascade] : f.viewProjection) * vec4(outRelative, 1.0);
    // The detailed mesh takes over close to the camera.
    if (distance_ < pc.near * (0.85 + 0.30 * float((tree.kind >> 8) & 255u) / 255.0)) gl_Position = vec4(0.0);
}
