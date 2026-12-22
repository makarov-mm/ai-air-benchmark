// Six degree of freedom flight and ground model shared by the player, the AI and the tests.
#pragma once

#include <array>
#include <cstdint>

#include "core/math.h"
#include "sim/aircraft_spec.h"

namespace bw {

class Terrain;

inline constexpr int kTicksPerSecond = 120;
inline constexpr double kTick = 1.0 / kTicksPerSecond;

/// Flap positions in the order of the F key cycle.
enum class FlapSetting : uint8_t { Takeoff, Up, Landing };
constexpr FlapSetting NextFlapSetting(FlapSetting s) { return static_cast<FlapSetting>((static_cast<int>(s) + 1) % 3); }
constexpr double FlapTravel(FlapSetting s) { return s == FlapSetting::Up ? 0.0 : (s == FlapSetting::Takeoff ? 0.36 : 1.0); }

/// Continuous commands for one physics tick.
struct FlightControls {
    double pitch{};      ///< -1 nose down, +1 nose up
    double roll{};       ///< -1 left, +1 right
    double yaw{};        ///< -1 left, +1 right
    double throttle{};   ///< 0 idle, 1 full power
    bool brakes{};
    bool gearDown{true};
    FlapSetting flaps{FlapSetting::Takeoff};
};

struct EngineState {
    double rpm{};          ///< Revolutions per minute
    double power{};        ///< Shaft power in watts
    double thrust{};       ///< Newtons, negative while windmilling
    double propAngle{};    ///< Radians, wrapped
    double health{1.0};    ///< Remaining integrity fraction
};

struct WheelState {
    double compression{};  ///< Strut travel in meters
    double load{};         ///< Normal force in newtons
    double spin{};         ///< Wheel rotation angle in radians
    double spinRate{};     ///< Radians per second
    double slip{};         ///< Sliding speed of the contact patch in m/s
    Vec2d bristle;         ///< Elastic tire deflection: longitudinal, lateral
    bool contact{};
};

/// Structural state that changes how the airframe flies.
struct AirframeHealth {
    std::array<double, kPartCount> integrity{1, 1, 1, 1, 1, 1};   ///< Fractions of the original value
    std::array<bool, kPartCount> detached{};
    double Of(Part p) const { return integrity[Index(p)]; }
    bool Lost(Part p) const { return detached[Index(p)]; }
};

/// Contact of the airframe (not the wheels) with ground, water or scenery during one tick.
struct BodyContact {
    bool active{};
    bool water{};
    Part part{};
    double normalSpeed{};   ///< Closing speed along the surface normal
    double slideSpeed{};
    Vec3d position;
    Vec3d normal{0, 1, 0};
};

struct FlightState {
    Pose pose;
    Vec3d velocity;        ///< World space, m/s
    Vec3d omega;           ///< Body rates, rad/s

    // Actuator positions follow the commands with limited speed
    double aileron{}, elevator{}, rudder{};   ///< -1..1
    double flap{FlapTravel(FlapSetting::Takeoff)};
    double gear{1.0};                         ///< 0 retracted, 1 locked down
    double throttle{};
    std::array<EngineState, 2> engine{};
    std::array<WheelState, 3> wheel{};
    AirframeHealth health;

    // Derived every tick for instruments, AI, cameras and tests
    double alpha{}, beta{};
    double airspeed{}, indicatedAirspeed{}, groundSpeed{};
    double loadFactor{1.0};
    double separation{};       ///< 0 attached flow, 1 fully stalled
    double heightAboveGround{};
    double dynamicPressure{};
    bool onGround{};           ///< Any wheel or body contact
    bool mainWheelsOnGround{};
    BodyContact contact;
    Vec3d acceleration;        ///< Proper acceleration in world space without gravity

    double Heading() const { return HeadingOf(pose.orientation.Forward()); }
    double Pitch() const { return PitchOf(pose.orientation); }
    double Bank() const { return BankOf(pose.orientation); }
    double VerticalSpeed() const { return velocity.y; }
    bool IsFinite() const { return bw::IsFinite(pose.position) && bw::IsFinite(velocity) && bw::IsFinite(omega) && pose.orientation.IsFinite(); }
    /// Kinetic plus potential energy per kilogram.
    double SpecificEnergy() const { return 0.5 * LengthSq(velocity) + kGravity * pose.position.y; }
};

/// Air density in the standard atmosphere.
double AirDensity(double altitude);

/// Lift and drag coefficient of one panel including the post-stall range.
struct PanelCoefficients { double lift{}, drag{}, separation{}; };
PanelCoefficients EvaluateCurve(const AirfoilCurve& curve, double alpha, double extraLift, double stallShift);

/// Fraction of full power available for an engine integrity fraction. `time` drives the irregular running below 25%.
double EnginePowerFactor(double integrity, double time);

/// Advances one aircraft by one fixed tick.
void StepFlight(const AircraftSpec& spec, FlightState& state, const FlightControls& controls, const Terrain& terrain,
                double time, double dt = kTick);

/// Places an aircraft in steady flight.
FlightState MakeAirborne(const AircraftSpec& spec, const Vec3d& position, double heading, double speed);
/// Places an aircraft on its wheels in static equilibrium.
FlightState MakeParked(const AircraftSpec& spec, const Vec3d& groundPoint, double heading);

/// Angle of attack that produces the given lift force in the current configuration. Clamped below the stall.
double AngleForLift(const AircraftSpec& spec, const FlightState& state, double liftForce);
/// Largest load factor the wing can deliver right now.
double AvailableLoadFactor(const AircraftSpec& spec, const FlightState& state);

}  // namespace bw
