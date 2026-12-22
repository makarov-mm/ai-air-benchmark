// Procedural noise used by the texture generators and by animated materials.
#ifndef NOISE_GLSL
#define NOISE_GLSL

vec2 gradient2(uvec2 cell, uint seed) {
    float a = unit(hash(uvec3(cell, seed))) * 2.0 * PI;
    return vec2(cos(a), sin(a));
}

/// Cell index inside the repeating grid. The offset keeps the operands of the remainder positive.
uvec2 wrapCell(ivec2 cell, uvec2 period) { return uvec2(cell + ivec2(period) * 1024) % period; }
uvec3 wrapCell(ivec3 cell, uint period) { return uvec3(cell + int(period) * 1024) % period; }

/// Gradient noise that repeats after `period` cells along each axis. Range about [-1, 1].
float tiledNoise(vec2 p, uvec2 period, uint seed) {
    ivec2 i = ivec2(floor(p));
    vec2 f = p - vec2(i);
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    uvec2 a = wrapCell(i, period);
    uvec2 b = (a + 1u) % period;
    float n00 = dot(gradient2(a, seed), f);
    float n10 = dot(gradient2(uvec2(b.x, a.y), seed), f - vec2(1, 0));
    float n01 = dot(gradient2(uvec2(a.x, b.y), seed), f - vec2(0, 1));
    float n11 = dot(gradient2(b, seed), f - vec2(1, 1));
    return mix(mix(n00, n10, u.x), mix(n01, n11, u.x), u.y) * 1.414;
}

float tiledNoise(vec2 p, uint period, uint seed) { return tiledNoise(p, uvec2(period), seed); }

float tiledFbm(vec2 p, uvec2 period, int octaves, uint seed) {
    float sum = 0.0, amplitude = 0.5;
    for (int i = 0; i < octaves; ++i) {
        sum += tiledNoise(p, period, seed + uint(i) * 17u) * amplitude;
        p *= 2.0;
        period *= 2u;
        amplitude *= 0.5;
    }
    return sum;
}

float tiledFbm(vec2 p, uint period, int octaves, uint seed) { return tiledFbm(p, uvec2(period), octaves, seed); }

/// Distance to the nearest and second nearest feature point on a repeating grid, plus the cell hash.
vec3 tiledCells(vec2 p, uvec2 period, uint seed) {
    ivec2 i = ivec2(floor(p));
    vec2 f = p - vec2(i);
    float first = 8.0, second = 8.0, id = 0.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            ivec2 c = i + ivec2(x, y);
            uint h = hash(uvec3(wrapCell(c, period), seed));
            vec2 q = vec2(x, y) + vec2(unit(h), unit(hash(h))) - f;
            float d = dot(q, q);
            if (d < first) {
                second = first;
                first = d;
                id = unit(hash(h + 7u));
            } else if (d < second) {
                second = d;
            }
        }
    }
    return vec3(sqrt(first), sqrt(second), id);
}
vec3 tiledCells(vec2 p, uint period, uint seed) { return tiledCells(p, uvec2(period), seed); }

vec3 gradient3(uvec3 cell, uint seed) {
    uint h = hash(uvec2(hash(cell), seed));
    float z = unit(h) * 2.0 - 1.0, a = unit(hash(h)) * 2.0 * PI;
    float r = sqrt(max(1.0 - z * z, 0.0));
    return vec3(r * cos(a), r * sin(a), z);
}

float tiledNoise3(vec3 p, uint period, uint seed) {
    ivec3 i = ivec3(floor(p));
    vec3 f = p - vec3(i);
    vec3 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    uvec3 a = wrapCell(i, period);
    uvec3 b = (a + 1u) % period;
    float sum = 0.0;
    for (int c = 0; c < 8; ++c) {
        bvec3 o = bvec3((c & 1) != 0, (c & 2) != 0, (c & 4) != 0);
        vec3 w = mix(1.0 - u, u, o);
        sum += w.x * w.y * w.z * dot(gradient3(mix(a, b, o), seed), f - vec3(o));
    }
    return sum * 1.5;
}

float tiledCells3(vec3 p, uint period, uint seed) {
    ivec3 i = ivec3(floor(p));
    vec3 f = p - vec3(i);
    float best = 8.0;
    for (int z = -1; z <= 1; ++z) {
        for (int y = -1; y <= 1; ++y) {
            for (int x = -1; x <= 1; ++x) {
                ivec3 c = i + ivec3(x, y, z);
                uint h = hash(uvec2(hash(wrapCell(c, period)), seed));
                vec3 q = vec3(x, y, z) + vec3(unit(h), unit(hash(h)), unit(hash(h + 1u))) - f;
                best = min(best, dot(q, q));
            }
        }
    }
    return sqrt(best);
}

/// Cheap value noise without tiling for animated effects.
float valueNoise(vec2 p) {
    vec2 i = floor(p), f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    uvec2 c = uvec2(ivec2(i));
    return mix(mix(unit(hash(c)), unit(hash(c + uvec2(1, 0))), u.x), mix(unit(hash(c + uvec2(0, 1))), unit(hash(c + uvec2(1, 1))), u.x), u.y);
}

#endif
