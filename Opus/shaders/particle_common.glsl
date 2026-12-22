#ifndef PARTICLE_COMMON_GLSL
#define PARTICLE_COMMON_GLSL

struct Particle {
    vec3 position; float size;
    vec3 color; float alpha;
    vec3 stretch; float rotation;
    float heat, seed, softness;
    uint kind;
};
layout(buffer_reference, scalar, buffer_reference_align = 16) readonly buffer Particles { Particle v[]; };

const uint KIND_SMOKE = 0u, KIND_FLAME = 1u, KIND_STREAK = 2u, KIND_SPRAY = 3u, KIND_DUST = 4u, KIND_FLASH = 5u, KIND_VAPOR = 6u;

#endif
