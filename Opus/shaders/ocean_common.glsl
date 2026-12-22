// Constants and buffers of the spectral ocean simulation.
#ifndef OCEAN_COMMON_GLSL
#define OCEAN_COMMON_GLSL

const int OCEAN_SIZE = 256;
const int OCEAN_CASCADES = 3;
const int OCEAN_FIELDS = 4;
const float OCEAN_LENGTH[3] = float[](421.0, 67.0, 11.3);
const float OCEAN_CUT[4] = float[](0.0, 0.47, 2.78, 1000.0);     // Wave number bands without overlap
const float OCEAN_CHOP = 1.05;

layout(buffer_reference, scalar) buffer Spectrum { vec4 items[]; };
layout(buffer_reference, scalar) buffer Fields { vec2 items[]; };

vec2 waveVector(ivec2 id, int cascade) {
    ivec2 n = ivec2(id.x < OCEAN_SIZE / 2 ? id.x : id.x - OCEAN_SIZE, id.y < OCEAN_SIZE / 2 ? id.y : id.y - OCEAN_SIZE);
    return vec2(n) * (2.0 * PI / OCEAN_LENGTH[cascade]);
}
vec2 complexMul(vec2 a, vec2 b) { return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }

#endif
