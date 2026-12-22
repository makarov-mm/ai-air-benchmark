// BREAKWATER - fixed time step scheduler. The game loop and the automated tests both use this code to
// turn elapsed frame time into whole 1/120 s physics ticks.
#pragma once

#include <cstdint>

#include "sim/flight.h"

namespace bw {

struct FixedStepper {
    // A rendered frame never runs more than this many physics ticks; the rest of a long frame is dropped.
    static constexpr int kMaxTicksPerFrame = 10;

    double accumulator = 0.0;   // simulated time that has not been consumed by a physics tick yet
    uint64_t droppedTicks = 0;  // ticks discarded after long frames (reported in the diagnostics)
    float alpha = 1.0f;         // blend factor between the previous and the current physics state

    // Adds the duration of one rendered frame and returns the number of physics ticks to run now.
    int advance(double frameSeconds) {
        const double dt = static_cast<double>(kPhysicsDt);
        accumulator += frameSeconds;
        int ticks = static_cast<int>(accumulator / dt);
        if (ticks > kMaxTicksPerFrame) {
            droppedTicks += static_cast<uint64_t>(ticks - kMaxTicksPerFrame);
            accumulator -= static_cast<double>(ticks - kMaxTicksPerFrame) * dt;
            ticks = kMaxTicksPerFrame;
        }
        accumulator -= static_cast<double>(ticks) * dt;
        alpha = clampf(static_cast<float>(accumulator / dt), 0.0f, 1.0f);
        return ticks;
    }

    void reset() {
        accumulator = 0.0;
        alpha = 1.0f;
    }
};

} // namespace bw
