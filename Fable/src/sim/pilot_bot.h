// BREAKWATER - automated test pilot. It observes the simulation and produces ordinary key inputs
// (the same PlayerInput bits a keyboard produces) through the normal input path. It is used only by
// the automated tests and by the explicit --test-pilot verification switch, never in normal play.
#pragma once

#include "sim/sim.h"

namespace bw {

enum class BotStage : uint8_t { Start, TakeoffRoll, Rotate, ClimbOut, Combat, ToInitialPoint, Final, Flare, Rollout, Done };
const char* botStageName(BotStage s);

struct PilotBot {
    BotStage stage = BotStage::Start;
    float stageTime = 0.0f;
    FlightControlState control;
    float rocketTimer = 0.0f;
    float tabTimer = 0.0f;
    int startDelayTicks = 60;
    bool gearRequested = false;
    bool flapsRequested = false;
    bool landingConfigDone = false;
    float patternSide = 0.0f;       // +1 east, -1 west: side of the extended centerline used for the base turn
    bool useRockets = true;
    bool fightEnabled = true;
    float maxLateralError = 0.0f;   // largest distance from the runway centerline during the takeoff roll
    float liftoffNorth = 0.0f;      // north coordinate where the main wheels left the ground
    float liftoffTime = -1.0f;
    float rotationIas = 0.0f;

    void reset() { *this = PilotBot{}; }
    // Produces the key state for the next physics tick.
    PlayerInput update(const Sim& sim);
};

} // namespace bw
