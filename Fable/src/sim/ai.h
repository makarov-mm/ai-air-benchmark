// BREAKWATER - enemy pilots and the shared stick-and-rudder flight controller.
// AI aircraft fly through exactly the same control inputs and flight model as the player.
#pragma once

#include "sim/sim.h"

namespace bw {

struct SteerRequest {
    Vec3 dir{0.0f, 0.0f, -1.0f}; // desired flight direction (world, need not be normalized)
    float speed = 90.0f;         // desired indicated airspeed, m/s
    float maxG = 4.0f;           // load factor limit for the maneuver
    float maxBank = kPi;         // bank limit in radians (pi = unrestricted)
    bool aimNose = false;        // steer the nose (gun line) instead of the velocity vector
    bool trackRate = false;      // with aimNose: also follow the angular rate of the aim point (lead pursuit of a turning target)
    float throttleBias = 0.65f;
    // Bank-limited navigation only: gain from heading error to turn rate (1/s) and the lead, in seconds, with
    // which the present turn rate is counted against the heading error (damps large corrections at low speed).
    float headingGain = 1.5f;
    float turnLead = 0.0f;
};

// Computes continuous control demands that turn the aircraft toward the requested direction.
// 'state' is controller memory owned by the caller.
ControlInput flyToward(const Aircraft& a, const SteerRequest& req, FlightControlState& state, float dt);

// Collision check against another aircraft: returns true and a steering direction that opens the
// miss distance when the predicted closest approach within the next two seconds is too small.
bool collisionAvoidance(const Aircraft& self, const Aircraft& other, Vec3& avoidDir);

void aiInit(AiPilot& p, AiRole role, uint32_t seed);
void aiUpdate(Sim& sim, int slot, float dt);
void aiSetState(AiPilot& p, AiState s);

// Route of the strike aircraft (world space) and its offshore orbit.
Vec3 strikeRouteDirection();
Vec3 strikeOrbitCenter();
constexpr float kStrikeOrbitRadius = 950.0f;
constexpr float kStrikeOrbitAltitude = 850.0f;

} // namespace bw
