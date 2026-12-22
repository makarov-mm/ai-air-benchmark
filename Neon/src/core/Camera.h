#pragma once

#include "Math.h"
#include "World.h"
#include "Aircraft.h"
#include <cstdint>

namespace bw {

enum class CameraMode : uint8_t {
    Chase = 0,
    Cowling = 1
};

class CameraController {
public:
    CameraController();

    void Reset(const Aircraft& player, float aspect);
    void TogglePrimaryMode();
    void SetMode(CameraMode mode);
    void SetRearViewHeld(bool held) noexcept { m_rearHeld = held; }
    bool IsRearViewHeld() const noexcept { return m_rearHeld; }
    CameraMode PrimaryMode() const noexcept { return m_primaryMode; }

    void AddTrauma(float amount) noexcept { m_trauma = Clamp(m_trauma + amount, 0.0f, 1.0f); }

    void Update(float dt, float simTimeSec, const World& world, const Aircraft& player,
                float renderAlpha, float aspect, bool aftermathMode, const Vec3& aftermathFocus);

    const Vec3& Position() const noexcept { return m_pos; }
    const Vec3& LookTarget() const noexcept { return m_target; }
    const Vec3& Up() const noexcept { return m_up; }
    const Quat& Orientation() const noexcept { return m_rot; }
    float FovYRad() const noexcept { return m_fovYRad; }
    float NearPlane() const noexcept { return 0.22f; }
    float FarPlane() const noexcept { return 65000.0f; }

    Mat4 ViewMatrix() const noexcept { return Mat4::LookAt(m_pos, m_target, m_up); }
    Mat4 ProjMatrix(float aspect) const noexcept {
        return Mat4::PerspectiveReversedZ(m_fovYRad, std::max(0.2f, aspect), NearPlane(), FarPlane());
    }
    Mat4 ViewProjMatrix(float aspect) const noexcept { return ProjMatrix(aspect) * ViewMatrix(); }

    // True on frame immediately after camera cut / mode switch / restart (triggers temporal history reset)
    bool ConsumeHistoryCutFlag() noexcept {
        bool v = m_historyCut;
        m_historyCut = false;
        return v;
    }

private:
    CameraMode m_primaryMode = CameraMode::Chase;
    bool m_rearHeld = false;
    bool m_prevRearHeld = false;
    bool m_initialized = false;
    bool m_historyCut = true;

    Vec3 m_pos{0.0f};
    Vec3 m_posVel{0.0f};
    Vec3 m_target{0.0f};
    Vec3 m_up{0.0f, 1.0f, 0.0f};
    Quat m_rot = Quat::Identity();
    float m_fovYRad = 50.0f * kDegToRad;
    float m_distScale = 1.0f; // Smooth obstacle distance recovery
    float m_trauma = 0.0f;
    float m_aftermathAngle = 0.0f;
};

} // namespace bw
