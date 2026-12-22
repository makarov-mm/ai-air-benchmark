#pragma once

#include "core/Math.h"
#include "core/World.h"
#include "core/FlightModel.h"

namespace bw {

enum class CameraMode : uint8_t {
    Chase = 0,
    Cowling = 1
};

class CameraSystem {
public:
    CameraSystem();

    void Reset(const AircraftState& player, const World& world);
    void TogglePrimaryMode();
    void SetPrimaryMode(CameraMode mode) { m_primaryMode = mode; m_cutHistoryThisFrame = true; }
    CameraMode GetPrimaryMode() const { return m_primaryMode; }
    void SetLookBackward(bool lookBack) {
        if (m_lookBackward != lookBack) {
            m_lookBackward = lookBack;
            m_cutHistoryThisFrame = true;
        }
    }
    bool IsLookingBackward() const { return m_lookBackward; }
    bool ConsumeCameraCutFlag() {
        bool c = m_cutHistoryThisFrame;
        m_cutHistoryThisFrame = false;
        return c;
    }

    void Update(
        const AircraftState& player,
        const World& world,
        float aspect,
        float shakeImpulse,
        float interpAlpha,
        float dt);

    const Vec3& GetPosition() const { return m_position; }
    const Vec3& GetForward() const { return m_forward; }
    const Vec3& GetUp() const { return m_up; }
    const Vec3& GetRight() const { return m_right; }
    float GetFovYRad() const { return m_fovYRad; }
    const Mat4& GetViewMatrix() const { return m_viewMatrix; }
    Mat4 GetProjMatrix(float aspect, float zNear = 0.25f, float zFar = 65000.0f) const;

private:
    CameraMode m_primaryMode = CameraMode::Chase;
    bool m_lookBackward = false;
    bool m_initialized = false;
    bool m_cutHistoryThisFrame = true;

    Vec3 m_position{};
    Vec3 m_posVelocity{};
    Quat m_smoothedOrientation = Quat::Identity();
    float m_currentChaseDist = 15.0f;
    float m_fovYRad = 49.0f * kDegToRad;
    float m_shakePhase = 0.0f;

    Vec3 m_forward{0.0f, 0.0f, -1.0f};
    Vec3 m_up{0.0f, 1.0f, 0.0f};
    Vec3 m_right{1.0f, 0.0f, 0.0f};
    Mat4 m_viewMatrix = Mat4::Identity();
};

} // namespace bw
