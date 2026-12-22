#version 450
#include "common.glsl"

layout(location = 0) in vec3 inRayDir;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 col = EvalProceduralSky(normalize(inRayDir), true);
    outColor = vec4(col, 1.0);
}
