#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "tree_common.glsl"
layout(push_constant, scalar) uniform Push { SceneryVertices vertices; vec3 right; vec3 up; vec3 toward; uint foliage; } pc;
layout(location = 0) in vec3 inNormal;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec3 inTint;
layout(location = 3) flat in uint inLayer;
layout(location = 0) out vec4 outAlbedo;
layout(location = 1) out vec4 outNormal;

void main() {
    vec4 color = ARR(pc.foliage, ANISO_REPEAT, vec3(inUv, inLayer));
    if (inLayer != 3u && color.a < 0.4) discard;
    outAlbedo = vec4(color.rgb * inTint, 1.0);
    outNormal = vec4(normalize(inNormal) * 0.5 + 0.5, inLayer == 3u ? 0.0 : 1.0);
}
