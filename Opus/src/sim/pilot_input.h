// Keyboard state per physics tick and the control system that turns it into smooth surface commands.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "sim/flight.h"

namespace bw {

enum class Key : uint16_t {
    // Held keys
    ThrottleUp = 1 << 0,
    ThrottleDown = 1 << 1,
    PitchDown = 1 << 2,
    PitchUp = 1 << 3,
    RollLeft = 1 << 4,
    RollRight = 1 << 5,
    YawLeft = 1 << 6,
    YawRight = 1 << 7,
    Brakes = 1 << 8,
    Fire = 1 << 9,
    // One-shot commands, set for exactly one tick per key press
    ToggleGear = 1 << 10,
    CycleFlaps = 1 << 11,
    FireRocket = 1 << 12,
    NextTarget = 1 << 13,
    Start = 1 << 14,
};

/// Snapshot of the flight keys for one physics tick.
struct PilotKeys {
    uint16_t bits{};
    bool Has(Key key) const { return (bits & static_cast<uint16_t>(key)) != 0; }
    void Set(Key key, bool on = true) {
        if (on) bits = static_cast<uint16_t>(bits | static_cast<uint16_t>(key));
        else bits = static_cast<uint16_t>(bits & ~static_cast<uint16_t>(key));
    }
    bool operator==(const PilotKeys&) const = default;
};

/// Converts digital keys into continuous controls with mild trim and turn coordination.
class PlayerControls {
public:
    void Reset();
    FlightControls Update(const PilotKeys& keys, const AircraftSpec& spec, const FlightState& state, double dt = kTick);

    double Throttle() const { return throttle_; }
    double StickPitch() const { return pitch_; }
    double StickRoll() const { return roll_; }
    double Rudder() const { return yaw_; }
    double PitchTrim() const { return trim_; }
    bool GearDown() const { return gearDown_; }
    FlapSetting Flaps() const { return flaps_; }

private:
    double throttle_{}, pitch_{}, roll_{}, yaw_{};
    double trim_{}, rollTrim_{};
    double heldBank_{};
    bool bankHeld_{};
    double heldHeading_{};
    bool headingHeld_{};
    bool gearDown_{true};
    FlapSetting flaps_{FlapSetting::Takeoff};
};

/// Control changes stored by physics tick. Contains inputs only, never poses or results.
class InputRecording {
public:
    struct Change {
        uint32_t tick{};
        uint16_t bits{};
    };
    void Clear() { changes_.clear(); }
    /// Appends the keys of a tick when they differ from the previous state.
    void Record(uint32_t tick, const PilotKeys& keys);
    /// Keys active at a tick. Ticks must be queried in increasing order.
    PilotKeys At(uint32_t tick);
    void Rewind() { cursor_ = 0; current_ = {}; }
    uint32_t LastTick() const { return changes_.empty() ? 0u : changes_.back().tick; }
    bool Empty() const { return changes_.empty(); }

    bool Save(const std::string& path) const;
    bool Load(const std::string& path);

private:
    std::vector<Change> changes_;
    size_t cursor_{};
    PilotKeys current_{};
};

}  // namespace bw
