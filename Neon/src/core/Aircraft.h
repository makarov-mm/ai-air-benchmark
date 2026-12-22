#pragma once

#include "Math.h"
#include "World.h"
#include <array>
#include <vector>
#include <cstdint>

namespace bw {

enum class AircraftType : uint8_t {
    Kestrel = 0, // Player single-engine fighter (9.2 m long, 11.4 m span)
    Viper   = 1, // Enemy single-engine fighter (8.8 m long, 10.6 m span)
    Manta   = 2  // Enemy twin-engine strike aircraft (13.8 m long, 18.6 m span)
};

enum class FlapSetting : uint8_t {
    Up      = 0,
    Takeoff = 1,
    Landing = 2
};

enum class DamageComponent : uint8_t {
    Fuselage = 0,
    LeftWing,
    RightWing,
    Tail,
    Engine0, // Nose engine (Kestrel/Viper) or Left engine (Manta)
    Engine1, // Right engine (Manta only)
    Count
};

enum class PartMeshId : uint8_t {
    Fuselage = 0,
    CanopyGlass,
    CanopyFrame,
    LeftWingInner,
    LeftWingOuter,
    LeftWingStub,    // Revealed when LeftWingOuter detaches
    RightWingInner,
    RightWingOuter,
    RightWingStub,   // Revealed when RightWingOuter detaches
    TailSection,
    LeftAileron,
    RightAileron,
    LeftFlap,
    RightFlap,
    Elevator,
    Rudder,
    LeftGearDoor,
    RightGearDoor,
    LeftGearStrut,
    RightGearStrut,
    LeftWheel,
    RightWheel,
    TailGearStrut,
    TailWheel,
    Spinner0,
    PropBlades0,
    PropDisk0,
    Spinner1,
    PropBlades1,
    PropDisk1,
    RocketRailPod,
    RocketMissile,
    Count
};

// Local collision box mapped to a specific aircraft component
struct ComponentCollider {
    DamageComponent component = DamageComponent::Fuselage;
    LocalOBB obb{};
    bool requiresOuterWing = false; // Disabled once that wing detaches
    bool requiresTail = false;      // Disabled once tail detaches
};

// Persistent local-space bullet hole / scorch mark on an aircraft surface
struct SurfaceDecal {
    Vec3 localPos{0.0f};
    Vec3 localNormal{0.0f, 1.0f, 0.0f};
    float radius = 0.22f;
    float scorch = 0.0f; // 0 = bullet hole/chipped paint, 1 = rocket/fire scorch
    DamageComponent attachedTo = DamageComponent::Fuselage;
};

struct FlightControls {
    float throttle     = 0.0f;  // [0, 1]
    float pitchInput   = 0.0f;  // [-1, +1] (+1 = pull nose up, -1 = push nose down)
    float rollInput    = 0.0f;  // [-1, +1] (+1 = roll right, -1 = roll left)
    float yawInput     = 0.0f;  // [-1, +1] (+1 = yaw right, -1 = yaw left)
    bool  wheelBrakes  = false;
    bool  parkingBrake = false;
    bool  gearDownCmd  = true;
    FlapSetting flapCmd = FlapSetting::Takeoff;
    bool  fireGuns     = false;
    bool  fireRocket   = false; // Edge-triggered per press
};

struct AircraftSpec {
    AircraftType type = AircraftType::Kestrel;
    const char* name = "Kestrel K-1";

    float length = 9.2f;
    float wingspan = 11.4f;
    float wingArea = 22.0f;
    float meanChord = 1.93f;
    float aspectRatio = 5.91f;

    float mass = 3400.0f;
    Vec3  inertia{12500.0f, 19000.0f, 9200.0f}; // Principal moments Ixx(pitch), Iyy(yaw), Izz(roll)

    int   engineCount = 1;
    float maxPowerPerEngine = 1250000.0f; // Watts
    float maxStaticThrustPerEngine = 10800.0f; // Newtons
    float maxRpm = 2700.0f;
    float idleRpm = 680.0f;
    Vec3  enginePos[2] = {{0.0f, 0.0f, -3.7f}, {0.0f, 0.0f, -3.7f}};

    // Aerodynamic parameters (shared physical equations across all 3 aircraft)
    float cl0 = 0.14f;
    float clAlpha = 5.35f;         // per rad
    float clMaxClean = 1.52f;
    float stallAlphaDeg = 16.0f;
    float dClFlapTakeoff = 0.36f;
    float dClFlapLanding = 0.72f;
    float cd0 = 0.0212f;
    float cdFlapTakeoff = 0.018f;
    float cdFlapLanding = 0.058f;
    float cdGear = 0.028f;
    float oswaldE = 0.82f;

    // Control surface authority
    float aileronClGain = 0.335f;  // Differential lift coeff per wing at full aileron
    float elevatorTorque = 2.05f;  // Pitching effectiveness factor
    float rudderTorque = 1.35f;    // Yawing effectiveness factor
    float propTorqueFactor = 0.08f;

    // Landing gear geometry in aircraft local space
    Vec3  leftMainWheelPos  {-1.95f, -1.78f, -1.05f};
    Vec3  rightMainWheelPos { 1.95f, -1.78f, -1.05f};
    Vec3  tailWheelPos      { 0.0f,  -0.78f,  4.15f};
    float mainStrutTravel   = 0.34f;
    float tailStrutTravel   = 0.18f;
    float wheelRadius       = 0.35f;
    float groundSitPitchDeg = 10.8f; // Taildragger resting deck angle

    // Component max integrity points (Section 9)
    float maxIntegrity[static_cast<int>(DamageComponent::Count)] = {100, 55, 55, 45, 50, 0};

    // Weapons
    int   gunCount = 4;
    int   ammoPerGun = 400;
    float gunRatePerSec = 12.0f;
    Vec3  gunMuzzlePos[4] = {
        {-2.35f, -0.22f, -1.45f},
        {-2.85f, -0.19f, -1.40f},
        { 2.35f, -0.22f, -1.45f},
        { 2.85f, -0.19f, -1.40f}
    };
    int   rocketCount = 8;
    Vec3  rocketRailPos[8] = {
        {-4.25f, -0.32f, -0.65f}, // Outer Left (fired 1st)
        { 4.25f, -0.32f, -0.65f}, // Outer Right (fired 2nd)
        {-3.75f, -0.35f, -0.68f}, // L1
        { 3.75f, -0.35f, -0.68f}, // R1
        {-3.25f, -0.38f, -0.70f}, // L2
        { 3.25f, -0.38f, -0.70f}, // R2
        {-2.10f, -0.42f, -0.72f}, // Inner Left
        { 2.10f, -0.42f, -0.72f}  // Inner Right
    };

    float boundingRadius = 6.2f;
    std::vector<ComponentCollider> colliders;
};

const AircraftSpec& GetAircraftSpec(AircraftType type);

struct FlightStepEvents {
    bool hardTouchdown = false;
    Vec3 touchdownPos{0.0f};
    float touchdownSinkRate = 0.0f;
    bool crashed = false;
    bool hitWater = false;
    bool hitScenery = false;
    Vec3 crashPos{0.0f};
    Vec3 crashNormal{0.0f, 1.0f, 0.0f};
    float crashEnergy = 0.0f;
};

struct Aircraft {
    int id = 0;
    AircraftType type = AircraftType::Kestrel;
    bool isPlayer = false;
    bool active = false;
    bool alive = true;           // False when destroyed / broken up / crashed
    bool destroyedCounted = false; // Ensures enemy destroyed counts exactly once
    bool brokeUp = false;        // True once catastrophic breakup spawned debris

    // Rigid-body state (current & previous tick for render interpolation)
    Vec3 pos{0.0f};
    Vec3 prevPos{0.0f};
    Quat rot = Quat::Identity();
    Quat prevRot = Quat::Identity();
    Vec3 vel{0.0f};              // World linear velocity (m/s)
    Vec3 omegaBody{0.0f};        // Body-local angular velocity (rad/s: x=pitchUp, y=yawLeft, z=rollLeft)

    // Controls & smoothed deflections
    FlightControls controls{};
    float aileronDefl  = 0.0f;   // [-1, +1] (+1 = right roll: L aileron down, R aileron up)
    float elevatorDefl = 0.0f;   // [-1, +1] (+1 = nose up: trailing edge up)
    float rudderDefl   = 0.0f;   // [-1, +1] (+1 = yaw right: trailing edge right)
    float flapDeploy   = 0.45f;  // [0, 1] (0=UP, 0.45=TAKEOFF, 1.0=LANDING)
    float gearDeploy   = 1.0f;   // [0, 1] (0=retracted, 1=fully down)
    float wheelSpinRad = 0.0f;
    float mainCompL    = 0.0f;   // Suspension compression [0, 1]
    float mainCompR    = 0.0f;
    float tailComp     = 0.0f;

    // Engines (up to 2)
    float engineThrottleEff[2] = {0.0f, 0.0f};
    float engineRpm[2]         = {680.0f, 680.0f};
    float propAngleRad[2]      = {0.0f, 0.0f};
    float enginePowerWatts[2]  = {0.0f, 0.0f};

    // Telemetry computed each physics step
    float trueAirspeed    = 0.0f; // m/s
    float indicatedAirspeed = 0.0f; // m/s
    float groundSpeed     = 0.0f; // m/s
    float verticalSpeed   = 0.0f; // m/s
    float aoaRad          = 0.0f; // Angle of attack (rad)
    float sideslipRad     = 0.0f; // Sideslip angle (rad)
    float loadFactorG     = 1.0f; // Normal load factor (g)
    float altitudeASL     = 0.0f;
    float heightAGL       = 0.0f;
    bool  stalling        = false;
    float stallBuffet     = 0.0f; // [0, 1]
    bool  leftWheelOnGround  = false;
    bool  rightWheelOnGround = false;
    bool  tailWheelOnGround  = false;
    bool  onRunway        = false;
    bool  hasTakenOff     = false;
    float airborneTime    = 0.0f;
    float groundRollTime  = 0.0f;

    // Landing tracking (for precision landing score & mission completion)
    bool  firstTouchdownRecorded = false;
    bool  firstTouchdownOnRunway = false;
    float firstTouchdownCenterErr = 999.0f;
    float firstTouchdownSinkRate = 999.0f;
    bool  bouncedAfterTouchdown  = false;
    float stoppedOnRunwayTimer   = 0.0f;

    // Component integrity & structural state
    float integrity[static_cast<int>(DamageComponent::Count)] = {100, 55, 55, 45, 50, 0};
    bool  leftWingDetached  = false;
    bool  rightWingDetached = false;
    bool  tailDetached      = false;
    float totalDamageTaken  = 0.0f;
    float recentHitFlash    = 0.0f;
    float underFireTimer    = 0.0f; // Set when projectiles pass nearby or hit

    // Weapon state
    int   gunAmmo[4]        = {400, 400, 400, 400};
    float gunCooldown[4]    = {0.0f, 0.0f, 0.0f, 0.0f};
    uint32_t shotsFiredCounter = 0;
    bool  rocketLoaded[8]   = {true, true, true, true, true, true, true, true};
    int   rocketsRemaining  = 8;
    float rocketCooldown    = 0.0f;
    float muzzleFlashTimer[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    // Persistent local damage decals (capped pool)
    std::vector<SurfaceDecal> decals;

    // Helpers
    const AircraftSpec& Spec() const noexcept { return GetAircraftSpec(type); }
    int TotalGunAmmo() const noexcept { return gunAmmo[0] + gunAmmo[1] + gunAmmo[2] + gunAmmo[3]; }
    bool WeightOnWheels() const noexcept { return leftWheelOnGround || rightWheelOnGround || tailWheelOnGround; }
    bool MainWheelsOnGround() const noexcept { return leftWheelOnGround || rightWheelOnGround; }
    float IntegrityFrac(DamageComponent c) const noexcept {
        float m = Spec().maxIntegrity[static_cast<int>(c)];
        return (m > 0.0f) ? Saturate(integrity[static_cast<int>(c)] / m) : 0.0f;
    }
    bool IsEngineAlive(int idx) const noexcept {
        if (idx < 0 || idx >= Spec().engineCount) return false;
        DamageComponent c = (idx == 0) ? DamageComponent::Engine0 : DamageComponent::Engine1;
        return integrity[static_cast<int>(c)] > 0.0f;
    }
    bool HasStructuralFailure() const noexcept {
        return !alive || leftWingDetached || rightWingDetached || tailDetached ||
               integrity[static_cast<int>(DamageComponent::Fuselage)] <= 0.0f;
    }
    bool CanFly() const noexcept {
        if (!alive || brokeUp || leftWingDetached || rightWingDetached || tailDetached) return false;
        if (integrity[static_cast<int>(DamageComponent::Fuselage)] <= 0.0f) return false;
        // Dead engine alone can still glide; if it's an enemy AI with all engines dead and very low speed/alt it may crash eventually,
        // so "capable of flight" means structurally intact and alive!
        return true;
    }

    // Initialize parked on runway or airborne in steady trimmed flight
    void InitOnRunway(int id_, AircraftType type_, const Vec3& runwayPos, float headingDeg, bool isPlayer_);
    void InitAirborne(int id_, AircraftType type_, const Vec3& worldPos, float headingDeg, float speedMps, bool isPlayer_);

    // Step rigid-body 6-DOF aerodynamics, engines, gear, and ground/world collision
    void StepPhysics(float dt, const World& world, float simTimeSec, FlightStepEvents& outEvents, bool assistKeyboard = false);

    // Interpolated render pose for smooth rendering between 120 Hz physics ticks
    Vec3 RenderPos(float alpha) const noexcept { return Lerp(prevPos, pos, alpha); }
    Quat RenderRot(float alpha) const noexcept { return Slerp(prevRot, rot, alpha); }

    // World point from aircraft local point
    Vec3 LocalToWorld(const Vec3& localPt) const noexcept { return pos + rot.Rotate(localPt); }
    Vec3 WorldToLocal(const Vec3& worldPt) const noexcept { return rot.InvRotate(worldPt - pos); }
    Vec3 VelocityAtLocalPoint(const Vec3& localPt) const noexcept {
        return vel + rot.Rotate(Cross(omegaBody, localPt));
    }

    // Add persistent surface decal
    void AddDecal(const Vec3& localPos, const Vec3& localNormal, float radius, float scorch, DamageComponent comp);
};

} // namespace bw
