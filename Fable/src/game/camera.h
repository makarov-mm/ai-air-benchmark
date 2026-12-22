// BREAKWATER - game cameras: chase view, cowling view and the rear view. The same code is used in normal play,
// in replays and in the benchmark.
#pragma once

#include "render/renderer.h"
#include "sim/sim.h"

namespace bw {

enum class CameraMode : uint8_t { Chase, Cowling };

class GameCamera {
public:
    // Snaps the camera to its resting pose behind the aircraft (mission start and restart).
    void reset(const Sim& sim);
    // Advances the camera. 'alpha' interpolates the aircraft between its previous and current physics state.
    void update(const Sim& sim, float alpha, float frameDt, float aspect, bool rearView);
    void toggleMode() { mode = mode == CameraMode::Chase ? CameraMode::Cowling : CameraMode::Chase; m_cut = true; }
    void setMode(CameraMode m) { if (m != mode) { mode = m; m_cut = true; } }
    void addShake(float impulse) { m_shake = minf(m_shake + impulse, 1.0f); }
    // True once after a change of view (history buffers of the renderer should be dropped).
    bool consumeCut() { bool c = m_cut; m_cut = false; return c; }
    bool forwardView() const { return !m_rear; }

    CameraMode mode = CameraMode::Chase;
    CameraView view;

private:
    Quat m_rot;            // smoothed reference orientation of the chase camera
    Vec3 m_lag, m_lagVel;  // small positional lag from acceleration
    Vec3 m_prevVel;
    float m_shake = 0.0f;
    float m_time = 0.0f;
    float m_groundPush = 0.0f, m_groundPushVel = 0.0f;
    float m_fov = 50.0f * kDegToRad;
    bool m_valid = false;
    bool m_cut = true;
    bool m_rear = false;
};

} // namespace bw
