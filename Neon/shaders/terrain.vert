#version 450
#include "common.glsl"

layout(location = 0) in vec3 inPos;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec4 inTangent;
layout(location = 3) in vec2 inUV;
layout(location = 4) in vec4 inColor;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outNormal;
layout(location = 2) out vec2 outUV;
layout(location = 3) out vec4 outBiome;

void main() {
    outWorldPos = inPos;
    outNormal = normalize(inNormal);
    outUV = inUV;
    outBiome = inColor; // r=road, g=airfieldGrass, b=wetCoast, a=normHeight
    gl_Position = g.viewProj * vec4(inPos, 1.0);
}
