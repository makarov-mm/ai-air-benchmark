// Third-person chase view, cowling view and rear view with quaternion based smoothing.
#pragma once

#include "render/scene.h"

namespace bw {

struct World;

struct CameraInput {
    AircraftView aircraft;
    Vec3d velocity;
    Vec3 angularVelocity;           ///< Body rates of the aircraft in rad/s
    double indicatedAirspeed{};
    double separation{};            ///< Share of the wing with separated flow, shakes the view in a stall
    bool onGround{};
    double groundSpeed{};
    bool cowling{};
    bool rear{};
    float aspect{16.0f / 9.0f};
    float shake{};                  ///< Impulse requested by effects during this frame
};

class FlightCamera {
public:
    static constexpr float kDistance = 15.0f, kHeight = 4.0f, kLookAhead = 12.0f;
    static constexpr float kRollShare = 0.45f;

    /// Discards all history. The next update starts at rest behind the aircraft.
    void Reset() { valid_ = false; }
    void Update(const CameraInput& input, const World& world, double dt);
    const CameraState& State() const { return state_; }
    bool Rear() const { return rear_; }
    bool Cowling() const { return cowling_; }

private:
    Quat TargetFrame(const CameraInput& input) const;
    Vec3d ResolveObstacles(const World& world, const Vec3d& target, const Vec3d& wanted, float dt);

    CameraState state_;
    Quat frame_;
    Vec3 angular_;                  ///< Angular velocity of the smoothed frame
    float ground_{};                ///< 1 while rolling with a level camera
    float obstruction_{1.0f};       ///< Usable fraction of the normal distance
    float fov_{};
    float aspect_{};
    float shake_{};
    float shakeTime_{};
    bool valid_{};
    bool cowling_{}, rear_{};
};

}  // namespace bw
