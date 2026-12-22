// CPU mirror of the structures in shaders/common.glsl (scalar layout, no implicit padding).
#pragma once

#include <cstdint>

#include "core/math.h"

namespace bw {

struct PointLight {
    Vec3 position;
    float radius{};
    Vec3 color;
    float unused{};
};

struct SurfaceMark {
    Vec2 center;
    float radius{};
    float strength{};
};

struct TextureTable {
    uint32_t heightFine{}, heightCoarse{}, normalFine{}, normalCoarse{};
    uint32_t surfaceFine{}, surfaceCoarse{}, terrainShadow{}, shoreDistance{};
    uint32_t groundAlbedo{}, groundNormal{}, skyView{}, transmittance{};
    uint32_t cloudField{}, cloudSkip{}, cloudLight{}, cloudNoise{};
    uint32_t cloudDetail{}, environment{}, shadowMap{}, oceanDisplacement{};
    uint32_t oceanSlope{}, sceneryAlbedo{}, sceneryNormal{}, foliage{};
    uint32_t smoke{}, blueNoise{}, multiScatter{}, roadMap{};
    uint32_t cloudShadow{};
};

inline constexpr int kCascades = 4;
inline constexpr int kMaxLights = 8;
inline constexpr int kMaxFoam = 16;
inline constexpr int kMaxScorch = 24;

struct FrameData {
    Mat4 viewProjection;
    Mat4 inverseViewProjection;
    Mat4 previousViewProjection;
    Mat4 shadowMatrix[kCascades];
    Vec4 cascadeRange;
    Vec4 cascadeTexel;
    Vec3 camera;
    float time{};
    Vec3 previousCamera;
    float deltaTime{};
    Vec3 cameraRight;
    float tanHalfWidth{};
    Vec3 cameraUp;
    float tanHalfHeight{};
    Vec3 cameraForward;
    float nearPlane{};
    Vec3 sunDirection;
    float sunAngularRadius{};
    Vec3 sunColor;
    float sunIntensity{};
    Vec3 wind;
    float cloudTime{};
    Vec2 viewport;
    Vec2 inverseViewport;
    uint32_t frameIndex{};
    uint32_t lightCount{};
    uint32_t foamCount{};
    uint32_t scorchCount{};
    uint32_t cloudQuality{};
    uint32_t shadowQuality{};
    uint32_t historyValid{};
    uint32_t simple{};
    Vec3 propWash;
    float propWashStrength{};
    Vec4 wheels[3];
    TextureTable textures;
    PointLight lights[kMaxLights];
    SurfaceMark foam[kMaxFoam];
    SurfaceMark scorch[kMaxScorch];
};
static_assert(sizeof(FrameData) % 4 == 0);

}  // namespace bw
