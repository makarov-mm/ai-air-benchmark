// Flight director that turns a desired direction of flight into control deflections.
// It uses the ordinary surfaces and obeys the same aerodynamic limits as every aircraft.
#pragma once

#include "sim/flight.h"

namespace bw {

struct SteeringGoal {
    Vec3d direction{0, 0, -1};   ///< Desired flight path direction in world space.
    double maxLoad{4.0};         ///< Load factor limit for the turn.
    double speed{90.0};          ///< Desired airspeed in m/s.
    double gain{1.6};            ///< Turn rate per radian of direction error.
    bool pointNose{};            ///< Track with the nose instead of the velocity vector.
    double fixedThrottle{-1.0};  ///< Used instead of the speed controller when not negative.
};

/// Lift vector that satisfies a steering goal at the current speed.
struct SteeringSolution {
    double bankError{};          ///< Roll needed to align the lift vector, positive to the right.
    double load{1.0};            ///< Load factor demanded once aligned.
    Vec3d path;                  ///< Unit flight path direction.
    Vec3d up;                    ///< Aircraft up axis perpendicular to the path.
    double supportUp{};          ///< Vertical share of the load that only carries weight.
};
SteeringSolution SolveSteering(const AircraftSpec& spec, const FlightState& state, const SteeringGoal& goal);

class Autopilot {
public:
    void Reset() { *this = Autopilot{}; }
    FlightControls Steer(const AircraftSpec& spec, const FlightState& state, const SteeringGoal& goal, double dt = kTick);
    /// Elevator command that drives the aircraft to an angle of attack.
    double HoldAlpha(const FlightState& state, double alpha, double pitchRate, double dt = kTick);

private:
    double alphaIntegral_{};
    double throttle_{0.7};
};

}  // namespace bw
