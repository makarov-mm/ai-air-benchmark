#pragma once

#include "core/GameSim.h"

namespace bw {

// Standardized 60-second graphics benchmark and --captures scene driver (Section 13).
// Strictly isolated from normal interactive gameplay and automated physics/AI tests.
class BenchmarkDirector {
public:
    static constexpr float kWarmupDurationSec = 3.2f;
    static constexpr float kMeasuredDurationSec = 60.0f;

    BenchmarkDirector();
    void Initialize(GameSim& sim);

    // Advance benchmark scene to exact measured time tSec in [-kWarmupDurationSec, 60.0f].
    void UpdateToTime(GameSim& sim, float measuredTimeSec, float dt, float viewportAspect);

private:
    float m_lastTimeSec = -kWarmupDurationSec;
    bool m_spawnedVipers = false;
    bool m_spawnedManta = false;
    bool m_firedRocket1 = false;
    bool m_firedRocket2 = false;
    bool m_triggeredBreakup = false;
    bool m_triggeredWaterSplash = false;
    float m_gunAccumSec = 0.0f;
    Vec3 m_wreckFallPos{};
    Vec3 m_wreckFallVel{};
};

} // namespace bw
