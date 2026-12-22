// Instances and wind motion of trees.
#ifndef TREE_COMMON_GLSL
#define TREE_COMMON_GLSL
#include "scenery_common.glsl"

struct TreeInstance { vec3 position; float height; float rotation; uint kind; };     // kind: species (8 bits), tint (8 bits)
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer Trees { TreeInstance v[]; };

const float IMPOSTOR_HALF = 0.60;       // Half size of the captured square relative to the tree height
const int IMPOSTOR_VIEWS = 8, IMPOSTOR_TILTS = 3;
const float IMPOSTOR_ELEVATION[3] = float[](0.07, 0.56, 1.18);

vec3 rotateY(vec3 p, float a) {
    float c = cos(a), s = sin(a);
    return vec3(c * p.x + s * p.z, p.y, -s * p.x + c * p.z);
}
vec3 treeTint(uint kind) {
    float t = float((kind >> 8) & 255u) / 255.0;
    // A few trees show the first yellow leaves of late summer.
    vec3 tint = mix(vec3(0.82, 0.92, 0.80), vec3(1.18, 1.10, 0.86), t);
    if ((kind & 255u) == 0u && t > 0.93) tint = vec3(1.75, 1.30, 0.55);
    return tint;
}
vec3 treeSway(vec3 offset, float weight, vec3 root, float time) {
    float phase = dot(root.xz, vec2(0.05, 0.07));
    offset.z += (0.030 + 0.022 * sin(time * 1.1 + phase)) * weight * weight;
    offset.x += 0.016 * sin(time * 0.8 + phase * 1.7) * weight * weight;
    return offset;
}

#endif
