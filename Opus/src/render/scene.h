// Everything the renderer needs to know about one frame. Filled by the game from interpolated simulation state.
#pragma once

#include <array>
#include <vector>

#include "render/frame_data.h"
#include "sim/entities.h"

namespace bw {

struct CameraState {
    Vec3d position;
    Quat orientation;
    float verticalFov{Radians(50.0f)};
    float nearPlane{0.35f};
    bool cut{true};                 ///< Set on the first frame after a jump, clears every temporal history
};

/// Interpolated pose and moving parts of one aircraft.
struct AircraftView {
    const AircraftSpec* spec{};
    int id{};
    Vec3d position;
    Quat orientation;
    float aileron{}, elevator{}, rudder{}, flap{}, gear{};
    std::array<float, 2> propAngle{}, propRpm{};
    std::array<float, 3> compression{}, wheelSpin{};
    float tailwheelSteer{};
    std::array<bool, 8> rockets{};
    std::array<bool, kPartCount> lost{};
    std::array<float, kPartCount> integrity{};
    const DamageMark* marks{};
    int markCount{};
};

/// A detached section or fragment.
struct DebrisView {
    const AircraftSpec* spec{};
    Section section{};
    int source{-1};
    Vec3d position;
    Quat orientation;
    Vec3 pivot;
    Vec3 half;
    float fade{1.0f};
    uint32_t seed{};
    const DamageMark* marks{};
    int markCount{};
    std::array<bool, kPartCount> lost{};
};

struct RocketView {
    Vec3d position;
    Quat orientation;
};

enum class ParticleKind : uint32_t { Smoke, Flame, Streak, Spray, Dust, Flash, Vapor };

/// Camera-facing puff or glowing streak. Matches shaders/particle_common.glsl.
struct ParticleView {
    Vec3 position;                  ///< Relative to the camera
    float size{};
    Vec3 color;                     ///< Albedo for smoke, radiance for light sources
    float alpha{};
    Vec3 stretch;                   ///< Half axis of stretched sprites
    float rotation{};
    float heat{};                   ///< Emission from hot gas, 0 for plain smoke
    float seed{};
    float softness{1.0f};           ///< Depth range over which the puff fades into solid surfaces
    ParticleKind kind{};
};
static_assert(sizeof(ParticleView) == 64);

/// Small solid fragment. Matches shaders/chunk.vert.
struct ChunkView {
    Vec3 position;                  ///< Relative to the camera
    float seed{};
    Vec3 half;
    uint32_t color{};               ///< Square root encoded color, alpha selects metal, glowing or dull material
    Quat orientation;
};
static_assert(sizeof(ChunkView) == 48);

struct SceneView {
    CameraState camera;
    double time{};
    double deltaTime{};
    Vec3d focus;                    ///< Player aircraft, center of reflections and the finest shadow cascade
    bool rebuildEnvironment{};      ///< Redraw all six faces before this frame is shown
    std::vector<AircraftView> aircraft;
    std::vector<DebrisView> debris;
    std::vector<RocketView> rockets;
    std::vector<ChunkView> chunks;
    std::vector<ParticleView> particles;
    std::vector<PointLight> lights; ///< Positions relative to the camera
    std::vector<SurfaceMark> foam, scorch;
    std::array<Vec4, 3> wheels{};   ///< Contact points relative to the camera, w = radius of the contact shadow
    float propWash{};
    bool cowlingView{};
};

}  // namespace bw
