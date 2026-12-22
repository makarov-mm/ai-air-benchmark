// BREAKWATER - director of the standardized 60-second graphics benchmark and of its capture variant.
// Only this code uses predefined aircraft trajectories and staged combat events; it is never active in the
// playable mission. The staged scene runs through the normal projectile, damage, debris and effect code.
#pragma once

#include <vector>

#include "game/camera.h"
#include "sim/sim.h"

namespace bw {

constexpr float kBenchmarkSeconds = 60.0f;

class BenchDirector {
public:
    void init(Sim* sim);
    // Advances the staged scene by whole physics ticks until it reaches 'time' (seconds since the start).
    void advanceTo(float time);
    float time() const { return m_time; }
    CameraMode cameraMode() const { return (m_time >= 30.0f && m_time < 38.0f) ? CameraMode::Cowling : CameraMode::Chase; }
    const char* segmentName() const;

private:
    struct Key { float t; Vec3 p; };
    struct Path {
        std::vector<Key> keys;
        Vec3 at(float t) const;
    };
    void tick();
    void fly(int slot, Vec3 pos, Vec3 posAhead, Vec3 posBehind, float sample, bool first);
    Vec3 playerPos(float t) const;
    Vec3 leadPos(float t) const;
    Vec3 wingPos(float t) const;
    Vec3 mantaPos(float t) const;

    Sim* m_sim = nullptr;
    float m_time = 0.0f;
    uint64_t m_ticks = 0;
    Path m_player, m_lead, m_wing;
    float m_groundY = 20.0f;
    bool m_started[5] = {false, false, false, false, false};
    float m_bank[5] = {0, 0, 0, 0, 0};
    int m_stage = 0;
    int m_impacts = 0;
    bool m_rocketA = false, m_rocketB = false, m_mantaHit = false, m_wingOff = false, m_broken = false;
};

} // namespace bw
