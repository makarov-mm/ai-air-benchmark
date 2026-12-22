// Static description of the three aircraft: mass, aerodynamics, engines, landing gear and hit volumes.
// All flight tuning parameters live in aircraft_spec.cpp.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/math.h"

namespace bw {

enum class AircraftType : uint8_t { Kestrel, Viper, Manta };
inline constexpr int kAircraftTypeCount = 3;

/// Components with their own structural integrity.
enum class Part : uint8_t { Fuselage, WingLeft, WingRight, Tail, EngineLeft, EngineRight, Count };
inline constexpr int kPartCount = static_cast<int>(Part::Count);
constexpr size_t Index(Part p) { return static_cast<size_t>(p); }
std::string_view PartName(Part part);

/// Moving surfaces that have separate collision volumes.
enum class Surface : uint8_t { None, AileronLeft, AileronRight, FlapLeft, FlapRight, Elevator, Rudder };

/// Convex oriented box in body space used for projectile, blast and collision tests.
struct HitVolume {
    Part part{};
    Surface surface{};
    Vec3d center;
    Vec3d half;
    Quatd orientation;
};

/// One lifting panel with its own angle of attack, stall and damage state.
struct LiftPanel {
    enum class Kind : uint8_t { WingInner, WingOuter, Horizontal, Vertical };
    Kind kind{};
    Part part{};
    Vec3d position;       ///< Center of pressure in body space.
    Vec3d spanAxis;       ///< Unit vector along the span. The normal is spanAxis x forward.
    double area{};
    double incidence{};   ///< Built-in angle relative to the body axis.
};

struct AirfoilCurve {
    double slope{};           ///< Lift curve slope per radian for the finite wing.
    double zeroLift{};        ///< Lift coefficient at zero angle of attack.
    double stallAngle{};      ///< Angle where half of the flow has separated.
    double stallWidth{};      ///< Width of the smooth transition around the stall.
    double induced{};         ///< Induced drag factor k in k * CL^2.
};

struct WheelSpec {
    Vec3d axle;               ///< Wheel center with the strut fully extended.
    double radius{};
    double travel{};
    double stiffness{}, damping{};
    double lateralGrip{};     ///< Friction coefficient across the tire.
    bool braked{}, steered{};
};

struct ContactPoint {
    Vec3d position;
    Part part{};
};

struct AircraftSpec {
    AircraftType type{};
    std::string_view name, displayName;
    double length{}, span{};
    double mass{};
    Vec3d inertia;                    ///< Principal moments about x (pitch), y (yaw), z (roll).
    double wingArea{}, meanChord{};

    // Aerodynamics
    AirfoilCurve wing, horizontal, vertical;
    std::vector<LiftPanel> panels;
    double parasiteDrag{};            ///< Zero-lift drag coefficient on the wing area.
    double gearDrag{}, takeoffFlapDrag{}, landingFlapDrag{};
    double takeoffFlapLift{}, landingFlapLift{};   ///< Lift coefficient added to the flapped inner panels.
    double flapStallShift{};          ///< Extra lift retained near the stall with full flaps.
    double fuselageSideForce{}, fuselageYaw{};
    double downwash{};
    double aileronPower{}, elevatorPower{}, rudderPower{};   ///< Effective incidence change at full deflection.
    double rollLimitSpeed{}, pitchLimitSpeed{};    ///< Above these speeds stick forces limit the deflection.
    double torqueFactor{};
    double pitchDamping{4.0}, yawDamping{0.05};      ///< Extra damping of the fuselage and the propeller disk.

    // Propulsion
    int engines{1};
    std::array<Vec3d, 2> propeller{}; ///< Hub position.
    double maxPower{};                ///< Per engine, watts.
    double propEfficiency{}, propReferenceSpeed{};
    double propDiameter{};
    double maxRpm{}, idleRpm{};

    // Ground handling
    std::array<WheelSpec, 3> wheels{};   ///< Left main, right main, tailwheel.
    double gearTime{3.0}, flapTime{2.4};

    // Damage model
    std::array<double, kPartCount> integrity{};
    std::vector<HitVolume> volumes;
    std::vector<ContactPoint> contacts;
    double boundingRadius{};

    // Weapons
    std::vector<Vec3d> guns;          ///< Muzzle positions.
    int roundsPerGun{};
    double convergence{300.0};
    std::vector<Vec3d> rocketRails;   ///< Launch order: outer rails first, alternating wings.

    double cameraHeight{};            ///< Eye height of the cowling view above the fuselage axis.
};

const AircraftSpec& SpecOf(AircraftType type);

}  // namespace bw
