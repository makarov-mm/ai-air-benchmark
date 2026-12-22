// BREAKWATER - static aircraft definitions: mass properties, aerodynamic surfaces, gear, engines,
// weapons hard points and collision volumes for the three aircraft designs.
#pragma once

#include <array>

#include "core/math.h"

namespace bw {

enum class AircraftType : uint8_t { Kestrel = 0, Viper = 1, Manta = 2, Count = 3 };

// Damageable components.
enum Component : uint8_t {
    CompFuselage = 0,
    CompWingL = 1,
    CompWingR = 2,
    CompTail = 3,
    CompEngine0 = 4,
    CompEngine1 = 5,
    CompCount = 6
};
const char* componentName(Component c);

enum class ControlKind : uint8_t { None, AileronL, AileronR, Elevator, Rudder };

struct AeroSurfaceSpec {
    Vec3 pos;                 // aerodynamic center in the body frame
    Vec3 normal{0, 1, 0};     // direction of positive lift
    float area = 1.0f;
    float aspect = 6.0f;      // aspect ratio used for induced drag
    float clAlpha = 4.5f;     // lift slope per radian
    float alpha0 = 0.0f;      // incidence minus zero-lift angle (radians)
    float alphaStall = 0.30f; // effective angle of attack at the lift peak
    float cd0 = 0.008f;
    ControlKind control = ControlKind::None;
    float controlAlpha = 0.0f;   // effective alpha shift at full control deflection
    float flapCl = 0.0f;         // lift coefficient added at full flap
    float flapStallShift = 0.0f; // change of the stall angle at full flap (negative)
    float flapCd = 0.0f;         // extra drag coefficient at full flap
    Component component = CompFuselage;
    float slipstream = 0.0f;     // share of the propeller wash seen by the surface
    float downwash = 0.0f;       // share of the wing downwash seen by the surface
    bool isWing = false;
};

struct WheelSpec {
    Vec3 pos;                // tire bottom at full extension, body frame
    float radius = 0.35f;
    float travel = 0.28f;    // suspension travel
    float springK = 120000.0f;
    float damper = 14000.0f;
    bool steerable = false;
    bool braked = false;
};

struct EngineSpec {
    Vec3 pos;                 // propeller hub
    float maxPower = 1.0e6f;  // W at sea level
    float staticThrust = 10000.0f; // thrust limit at zero airspeed
    float thrustLapse = 0.0023f;   // fractional loss of the thrust limit per m/s of airspeed
    float propEfficiency = 0.8f;
    float propDiameter = 3.2f;
    float idleRpm = 750.0f, maxRpm = 2700.0f;
    float rotationSign = 1.0f; // +1: reaction torque rolls the aircraft left
    Component component = CompEngine0;
};

struct HitVolume {
    Vec3 center, half;
    Component component = CompFuselage;
    ControlKind control = ControlKind::None; // set for control surface volumes
};

struct ContactPoint {
    Vec3 pos;
    Component component = CompFuselage;
};

struct AircraftSpec {
    AircraftType type = AircraftType::Kestrel;
    const char* name = "";
    float mass = 3400.0f;
    Vec3 inertia{9500.0f, 13800.0f, 5200.0f}; // about body X (pitch), Y (yaw), Z (roll)
    float wingArea = 22.0f, wingSpan = 11.4f, length = 9.2f;
    float boundingRadius = 7.0f;

    std::array<AeroSurfaceSpec, 12> surfaces{};
    int surfaceCount = 0;
    float bodyDragArea = 0.20f;    // CdA of fuselage and miscellaneous items (m^2)
    float gearDragArea = 0.42f;    // extra CdA with the gear fully extended
    float downwashFactor = 0.33f;
    float elevatorQRef = 6000.0f;  // dynamic pressure above which elevator authority is reduced
    float aileronQRef = 7000.0f;
    float rudderQRef = 5000.0f;
    float torqueFactor = 0.25f;    // share of the propeller reaction torque applied to the airframe
    float gearTravelTime = 3.0f;
    float flapTravelTime = 3.5f;
    float flapTrimComp = 0.45f;   // nose-down elevator with the landing flaps fully down (keyboard assistance)

    std::array<WheelSpec, 3> wheels{};
    std::array<EngineSpec, 2> engines{};
    int engineCount = 1;

    std::array<Vec3, 4> guns{};
    int gunCount = 0;
    int ammoPerGun = 0;
    std::array<Vec3, 8> rocketRails{};
    int rocketCount = 0;

    std::array<HitVolume, 16> hitVolumes{};
    int hitVolumeCount = 0;
    std::array<ContactPoint, 8> contactPoints{};
    int contactPointCount = 0;
    std::array<float, CompCount> integrity{};

    // Cosmetic anchor points shared with the renderer.
    std::array<Vec3, 2> exhaust{};
    Vec3 pilotEye{0.0f, 0.75f, 0.2f};
    Vec3 cowlCamera{0.0f, 0.62f, -1.35f};
};

const AircraftSpec& aircraftSpec(AircraftType type);

// Shared fictional weapon parameters.
constexpr float kGunRoundsPerSecond = 12.0f;
constexpr float kGunMuzzleSpeed = 820.0f;
constexpr float kGunConvergence = 300.0f;
constexpr float kGunDamage = 8.0f;
constexpr int kTracerInterval = 5;
constexpr float kRocketInterval = 0.35f;
constexpr float kRocketBurnTime = 1.2f;
constexpr float kRocketDeltaV = 420.0f;
constexpr float kRocketLife = 8.0f;
constexpr float kRocketDirectDamage = 110.0f;
constexpr float kRocketBlastDamage = 45.0f;
constexpr float kRocketBlastRadius = 14.0f;

} // namespace bw
