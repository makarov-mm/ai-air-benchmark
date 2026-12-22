// Converts elapsed real time into fixed physics ticks. Shared by the game and the replay tests.
#pragma once

#include <cstdint>

#include "sim/flight.h"

namespace bw {

class FrameClock {
public:
    static constexpr int kMaxSteps = 30;    ///< Ticks per frame before time is dropped, one quarter of a second

    struct Slice {
        int steps{};        ///< Ticks to simulate in this frame
        double alpha{1.0};  ///< Position of the displayed moment between the previous and the newest tick
        double dt{};        ///< Change of the displayed moment in seconds
    };

    void Reset() {
        accumulator_ = 0.0;
        alpha_ = 1.0;
    }

    Slice Advance(double seconds) {
        accumulator_ += seconds;
        int steps = static_cast<int>(accumulator_ / kTick + 1e-7);
        if (steps > kMaxSteps) {
            dropped_ += static_cast<uint64_t>(steps - kMaxSteps);
            accumulator_ -= (steps - kMaxSteps) * kTick;
            steps = kMaxSteps;
        }
        accumulator_ = std::max(accumulator_ - steps * kTick, 0.0);
        const double alpha = Clamp(accumulator_ / kTick, 0.0, 1.0);
        const Slice slice{steps, alpha, std::max((steps + alpha - alpha_) * kTick, 0.0)};
        alpha_ = alpha;
        return slice;
    }

    double Alpha() const { return alpha_; }
    uint64_t DroppedSteps() const { return dropped_; }

private:
    double accumulator_{};
    double alpha_{1.0};
    uint64_t dropped_{};
};

}  // namespace bw
