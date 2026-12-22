// Scripted keyboard pilot for automated tests. It only presses the keys available to a player and
// relies on the ordinary control system, flight model and weapons.
#pragma once

#include "sim/autopilot.h"
#include "sim/simulation.h"

namespace bw {

struct TestPilotOptions {
    double startDelay{0.5};        ///< Seconds before Enter is pressed
    bool fight{true};              ///< Engage enemies after takeoff
    bool returnHome{true};         ///< Land after the area is clear
    double fireRange{430.0};
    double aimTolerance{0.011};    ///< Radians
    double maxLoad{5.4};
    uint32_t seed{1};
    double wobble{0.0};            ///< Additional aim wander in radians, imitates a less skilled player
};

class TestPilot {
public:
    explicit TestPilot(const TestPilotOptions& options = {});
    PilotKeys Update(const Simulation& simulation);
    const char* StageName() const { return stage_; }

private:
    void HoldThrottle(const Simulation& simulation, PilotKeys& keys, double wanted) const;
    void SteerWithKeys(const Simulation& simulation, PilotKeys& keys, const SteeringGoal& goal);
    void Press(PilotKeys& keys, Key key, double minimumGap);
    void Depart(const Simulation& simulation, PilotKeys& keys);
    void Engage(const Simulation& simulation, PilotKeys& keys);
    void Land(const Simulation& simulation, PilotKeys& keys);
    bool AvoidGround(const Simulation& simulation, SteeringGoal& goal);

    TestPilotOptions options_;
    Random random_;
    const char* stage_{"READY"};
    double time_{};
    double lastPress_{-10.0};
    double lastRocket_{-10.0};
    int leg_{};
    int pitchKey_{}, rollKey_{}, yawKey_{};
    int pitchTicks_{}, rollTicks_{}, yawTicks_{};
    double pitchBalance_{}, rollBalance_{}, yawBalance_{};
    Vec2d wander_, wanderTarget_;
    Vec3d lastLead_, leadRate_;           ///< Motion of the aim point, a player anticipates it
    double lastAim_{-10.0};
    double extendUntil_{};
    double breakUntil_{}, restUntil_{};   ///< Defensive turn against an opponent behind
    double turnSide_{1.0};
    bool escaping_{};
    bool flaring_{};
    double flareSink_{};           ///< Wanted sink rate during the flare
};

/// Runs a complete mission with the scripted pilot and stores the pressed keys.
struct MissionRun {
    bool complete{};
    FailureReason failure{};
    double duration{};
    double firstContact{-1.0};     ///< Seconds after brake release when either side first fired
    double brakeRelease{};
    double interceptTime{};        ///< Mission clock when the second phase of the fight began
    double clearTime{};            ///< Mission clock when the last opponent was destroyed
    int score{};
    uint32_t ticks{};
    uint64_t digest{};
};
MissionRun FlyMission(Simulation& simulation, TestPilot& pilot, InputRecording* recording, double limitSeconds, bool verbose = false);

}  // namespace bw
