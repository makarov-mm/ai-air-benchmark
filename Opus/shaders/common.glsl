// Declarations shared by every shader. The layout of FrameData mirrors src/render/frame_data.h.
#ifndef COMMON_GLSL
#define COMMON_GLSL

#extension GL_EXT_buffer_reference : require
#extension GL_EXT_scalar_block_layout : require
#extension GL_EXT_nonuniform_qualifier : require
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_EXT_shader_image_load_formatted : require

const float PI = 3.14159265359;

// Bindless resources, see Gpu::CreateDescriptors
layout(set = 0, binding = 0) uniform texture2D gTextures[];
layout(set = 0, binding = 1) uniform texture3D gVolumes[];
layout(set = 0, binding = 2) uniform textureCube gCubes[];
layout(set = 0, binding = 3) uniform texture2DArray gArrays[];
layout(set = 0, binding = 4) uniform texture2DMS gMultisampled[];
layout(set = 0, binding = 5) uniform sampler gSamplers[];
layout(set = 0, binding = 5) uniform samplerShadow gShadowSamplers[];

/// Sample of an image that is multisampled only when more than one sample is in use.
vec4 fetchSample(uint image, ivec2 p, int index, int samples) {
    return samples > 1 ? texelFetch(gMultisampled[image], p, index) : texelFetch(gTextures[image], p, 0);
}

const uint LINEAR_REPEAT = 0, LINEAR_CLAMP = 1, NEAREST_CLAMP = 2, ANISO_REPEAT = 3, SHADOW_COMPARE = 4, ANISO_CLAMP = 5, REPEAT_CLAMP_V = 6;

struct PointLight {
    vec3 position;      // Relative to the camera
    float radius;
    vec3 color;
    float unused;
};

struct SurfaceMark {
    vec2 center;        // World x, z
    float radius;
    float strength;
};

// Indices of globally visible textures
struct TextureTable {
    uint heightFine, heightCoarse, normalFine, normalCoarse;
    uint surfaceFine, surfaceCoarse, terrainShadow, shoreDistance;
    uint groundAlbedo, groundNormal, skyView, transmittance;
    uint cloudField, cloudSkip, cloudLight, cloudNoise;
    uint cloudDetail, environment, shadowMap, oceanDisplacement;
    uint oceanSlope, sceneryAlbedo, sceneryNormal, foliage;
    uint smoke, blueNoise, multiScatter, roadMap;
    uint cloudShadow;
};

layout(buffer_reference, scalar, buffer_reference_align = 16) readonly buffer FrameData {
    mat4 viewProjection;            // Camera-relative world space to clip space
    mat4 inverseViewProjection;
    mat4 previousViewProjection;    // Expects positions relative to the previous camera
    mat4 shadowMatrix[4];           // Camera-relative world space to shadow clip space
    vec4 cascadeRange;              // World size of each cascade, meters
    vec4 cascadeTexel;              // World size of one shadow texel
    vec3 camera;                    // World position
    float time;
    vec3 previousCamera;
    float deltaTime;
    vec3 cameraRight;
    float tanHalfWidth;
    vec3 cameraUp;
    float tanHalfHeight;
    vec3 cameraForward;
    float nearPlane;
    vec3 sunDirection;
    float sunAngularRadius;
    vec3 sunColor;                  // Direct irradiance at sea level
    float sunIntensity;             // Irradiance above the atmosphere
    vec3 wind;                      // Meters per second
    float cloudTime;                // Seconds used for cloud advection
    vec2 viewport;
    vec2 inverseViewport;
    uint frameIndex;
    uint lightCount;
    uint foamCount;
    uint scorchCount;
    uint cloudQuality;
    uint shadowQuality;
    uint historyValid;
    uint simple;                    // Reduced shading for the environment cube
    vec3 propWash;                  // World position of the player for grass and dust response
    float propWashStrength;
    vec4 wheels[3];                 // Wheel contact points relative to the camera, w = radius
    TextureTable textures;
    PointLight lights[8];
    SurfaceMark foam[16];
    SurfaceMark scorch[24];
};

#define TEX(index, slot, uv) texture(sampler2D(gTextures[index], gSamplers[slot]), uv)
#define TEX_LOD(index, slot, uv, lod) textureLod(sampler2D(gTextures[index], gSamplers[slot]), uv, lod)
#define VOL_LOD(index, slot, uvw, lod) textureLod(sampler3D(gVolumes[index], gSamplers[slot]), uvw, lod)
#define ARR(index, slot, uvw) texture(sampler2DArray(gArrays[index], gSamplers[slot]), uvw)
#define ARR_GRAD(index, slot, uvw, dx, dy) textureGrad(sampler2DArray(gArrays[index], gSamplers[slot]), uvw, dx, dy)
#define ARR_LOD(index, slot, uvw, lod) textureLod(sampler2DArray(gArrays[index], gSamplers[slot]), uvw, lod)
#define CUBE_LOD(index, dir, lod) textureLod(samplerCube(gCubes[index], gSamplers[LINEAR_CLAMP]), dir, lod)

float saturate(float v) { return clamp(v, 0.0, 1.0); }
vec2 saturate(vec2 v) { return clamp(v, vec2(0.0), vec2(1.0)); }
vec3 saturate(vec3 v) { return clamp(v, vec3(0.0), vec3(1.0)); }
float square(float v) { return v * v; }
float luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }
float remap(float v, float a, float b, float c, float d) { return c + (d - c) * saturate((v - a) / (b - a)); }

uint hash(uint v) {
    v ^= v >> 16;
    v *= 0x7feb352du;
    v ^= v >> 15;
    v *= 0x846ca68bu;
    v ^= v >> 16;
    return v;
}
uint hash(uvec2 v) { return hash(v.x ^ (hash(v.y) + 0x9e3779b9u + (v.x << 6) + (v.x >> 2))); }
uint hash(uvec3 v) { return hash(uvec2(hash(v.xy), v.z)); }
float unit(uint h) { return float(h >> 8) * (1.0 / 16777216.0); }

/// Interleaved gradient pattern that decorrelates neighboring pixels.
float ditherPattern(vec2 pixel, uint frame) {
    pixel += float(frame % 64u) * 5.588238;
    return fract(52.9829189 * fract(dot(pixel, vec2(0.06711056, 0.00583715))));
}

/// Direction of a pixel in world space. The input is in [0, 1] with y pointing down.
vec3 viewRay(FrameData f, vec2 uv) {
    vec2 ndc = uv * 2.0 - 1.0;
    return normalize(f.cameraForward + f.cameraRight * (ndc.x * f.tanHalfWidth) - f.cameraUp * (ndc.y * f.tanHalfHeight));
}

/// Distance along the view axis from a reversed infinite depth value.
float linearDepth(FrameData f, float depth) { return f.nearPlane / max(depth, 1e-7); }

vec3 decodeNormal(vec2 xy) { return vec3(xy, sqrt(max(1.0 - dot(xy, xy), 0.0))); }

vec3 srgbToLinear(vec3 c) { return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045))); }
vec3 linearToSrgb(vec3 c) { return mix(c * 12.92, 1.055 * pow(max(c, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055, greaterThan(c, vec3(0.0031308))); }

#endif
