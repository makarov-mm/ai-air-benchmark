#pragma once

#include <array>
#include <vector>
#include <cstdint>
#include "core/Math.h"
#include "core/World.h"

namespace bw {

enum class AircraftType : uint8_t {
    KestrelK1 = 0, // Player single-engine fighter
    ViperV3   = 1, // Enemy single-engine fighter
    MantaM2   = 2  // Enemy twin-engine strike aircraft
};

enum class FlapMode : uint8_t {
    Takeoff = 0,
    Up      = 1,
    Landing = 2
};

enum class HitComponent : uint8_t {
    None      = 0,
    Fuselage  = 1,
    LeftWing  = 2,
    RightWing = 3,
    Tail      = 4,
    Engine0   = 5,
    Engine1   = 6
};

struct ComponentCollisionBox {
    HitComponent component = HitComponent::None;
    Vec3 localCenter{};
    Vec3 localHalfExtents{};
};

struct DamageDecal {
    HitComponent component = HitComponent::Fuselage;
    Vec3 localPos{};
    Vec3 localNormal{0.0f, 1.0f, 0.0f};
    float radius = 0.12f;
    float scorch = 0.5f;
};

struct FlightControls {
    float throttle = 0.0f;    // [0, 1] retained setting
    float pitchInput = 0.0f;  // [-1 nose down, +1 pull nose up]
    float rollInput = 0.0f;   // [-1 roll left, +1 roll right]
    float yawInput = 0.0f;    // [-1 yaw left, +1 yaw right]
    bool brakes = false;
    bool fireGuns = false;
    bool fireRocketPulse = false; // Single-tick pulse on R press
};

struct AircraftTuning {
    const char* name = "Kestrel K-1";
    float massKg = 3400.0f;
    Vec3 inertiaDiag{9800.0f, 15200.0f, 7600.0f}; // Pitch (X), Yaw (Y), Roll (Z)
    float lengthM = 9.2f;
    float wingspanM = 11.4f;
    float wingAreaM2 = 22.0f;
    float aspectRatio = 5.91f;
    float oswaldEfficiency = 0.80f;

    int numEngines = 1;
    float maxPowerKwPerEngine = 1250.0f;
    float idleRpm = 720.0f;
    float maxRpm = 2700.0f;
    float propEfficiencyPeak = 0.845f;
    float maxStaticThrustPerEngineN = 10800.0f;

    // Aerodynamics
    float clZeroAoA = 0.16f;
    float clSlopePerRad = 5.25f;
    float clMaxClean = 1.525f;      // Calibrated for ~145 km/h clean 1g stall
    float flapClTakeoff = 0.35f;
    float flapClLanding = 0.70f;    // Calibrated for ~120 km/h landing stall
    float stallAngleRad = 0.268f;   // ~15.35 deg

    float cd0Clean = 0.0222f;       // Calibrated for ~540 km/h clean level top speed
    float cdGear = 0.017f;
    float cdFlapTakeoff = 0.016f;
    float cdFlapLanding = 0.048f;

    // Control effectiveness
    float aileronAuthority = 1.0f;  // Calibrated for ~110 deg/s roll at 350 km/h
    float elevatorAuthority = 1.0f;
    float rudderAuthority = 1.0f;
    float levelTrimPitchMoment = 0.0f;

    // Structural integrity points (from Section 9)
    float maxFuselageHp = 100.0f;
    float maxWingHp = 55.0f;
    float maxTailHp = 45.0f;
    float maxEngineHp = 50.0f;

    // Gear geometry in body frame (+X right, +Y up, -Z nose)
    Vec3 wheelAttachLocal[3] = {
        {-1.62f, -1.48f, -0.58f}, // Left main
        { 1.62f, -1.48f, -0.58f}, // Right main
        { 0.00f, -0.76f,  4.45f}  // Tailwheel
    };
    float wheelRadius[3] = {0.34f, 0.34f, 0.16f};
    float maxSuspensionTravel[3] = {0.26f, 0.26f, 0.15f};
    float suspensionStiffness[3] = {155000.0f, 155000.0f, 68000.0f};
    float suspensionDamping[3] = {19500.0f, 19500.0f, 8800.0f};
};

struct WheelState {
    bool onGround = false;
    bool onRunway = false;
    float compression = 0.0f;      // Meters [0, maxTravel]
    float rotationAngleRad = 0.0f;
    float touchdownSinkRate = 0.0f;
    bool justTouchedDown = false;
};

struct EngineState {
    float integrity = 50.0f;
    float maxIntegrity = 50.0f;
    float rpm = 720.0f;
    float propAngleRad = 0.0f;
    float currentPowerKw = 0.0f;
    float currentThrustN = 0.0f;
    float surgePhase = 0.0f;
    bool failed = false;

    float IntegrityFraction() const {
        return maxIntegrity > 0.0f ? Saturate(integrity / maxIntegrity) : 0.0f;
    }
};

struct AircraftState {
    int id = 0;
    AircraftType type = AircraftType::KestrelK1;
    bool isPlayer = false;
    bool active = true;

    // 6-DOF kinematics
    Vec3 position{};
    Vec3 prevPosition{};
    Quat orientation = Quat::Identity();
    Quat prevOrientation = Quat::Identity();
    Vec3 velocity{};               // World m/s
    Vec3 angularVelocityBody{};    // Body rad/s (+X pitch up, +Y yaw left, -Z roll right)
    Vec3 lastLinearAccelWorld{};

    // Flight controls & smoothed control surface deflections [-1, 1]
    FlightControls controls{};
    float aileronDeflection = 0.0f;   // +1 right roll (left down, right up)
    float elevatorDeflection = 0.0f;  // +1 nose up (trailing edge up)
    float rudderDeflection = 0.0f;    // +1 yaw right (trailing edge right)
    float pitchTrim = 0.02f;

    // Configuration
    bool gearTargetDown = true;
    float gearExtension = 1.0f;       // 1.0 = fully down, 0.0 = fully retracted (3.0 s travel)
    FlapMode flapTarget = FlapMode::Takeoff;
    float flapExtension = 0.38f;      // 0.0 = UP, 0.38 = TAKEOFF, 1.0 = LANDING

    // Engines & wheels
    std::array<EngineState, 2> engines{};
    std::array<WheelState, 3> wheels{};
    bool weightOnWheels = false;
    bool mainWheelsOnGround = false;
    bool mainWheelsOnRunway = false;
    bool bouncedAfterTouchdown = false;
    bool recordedFirstRunwayTouchdown = false;
    float firstTouchdownCenterlineOffsetM = 999.0f;
    float firstTouchdownSinkRateMps = 999.0f;

    // Weapons
    int gunAmmoRemaining = 1600;      // Total rounds across all guns
    int gunRoundCounter = 0;          // For 1-in-5 tracer & alternating barrels
    float gunCooldownSec = 0.0f;
    uint8_t rocketRailMask = 0xFFu;   // Bitmask of 8 rails (bits 0..7 present)
    int rocketsRemaining = 8;
    int nextRocketSequenceIdx = 0;    // Alternating outer-to-inner
    float rocketCooldownSec = 0.0f;

    // Structural integrity & damage
    float fuselageIntegrity = 100.0f;
    float leftWingIntegrity = 55.0f;
    float rightWingIntegrity = 55.0f;
    float tailIntegrity = 45.0f;

    bool leftWingDetached = false;
    bool rightWingDetached = false;
    bool tailDetached = false;
    bool catastrophicallyDestroyed = false;
    bool crashedOnSurface = false;
    bool countedAsDestroyed = false;  // Ensures exactly one kill credit / score
    float impactCooldownSec = 0.0f;   // Prevents repeated impact damage from single contact

    // Telemetry (SI internally)
    float trueAirspeedMps = 0.0f;
    float indicatedAirspeedMps = 0.0f;
    float groundSpeedMps = 0.0f;
    float altitudeM = 0.0f;
    float heightAboveGroundM = 0.0f;
    float verticalSpeedMps = 0.0f;
    float alphaRad = 0.0f;            // Angle of attack
    float betaRad = 0.0f;             // Sideslip
    float loadFactorG = 1.0f;
    float dynamicPressurePa = 0.0f;
    float stallAmount = 0.0f;         // [0, 1] buffet / stall severity
    float buffetPhase = 0.0f;

    // Persistent local bullet-hole & scorch decals
    static constexpr size_t kMaxDecals = 48;
    std::vector<DamageDecal> decals;

    // Interpolated pose for rendering
    Vec3 InterpolatedPosition(float alpha) const { return Lerp(prevPosition, position, alpha); }
    Quat InterpolatedOrientation(float alpha) const { return Quat::Slerp(prevOrientation, orientation, alpha); }
};

const AircraftTuning& GetAircraftTuning(AircraftType type);
float ComputeAirDensity(float altitudeM);

void InitializeAircraft(
    AircraftState& ac,
    int id,
    AircraftType type,
    bool isPlayer,
    const Vec3& worldPos,
    float headingDeg,
    float initialSpeedMps,
    bool onGroundStart);

// Advance one fixed physics tick (dt = 1/120 s).
// Populates outGroundImpactSpeed > 0 if a hard surface/scenery collision occurred this step.
struct StepEvents {
    bool hardCrash = false;
    bool bellySlide = false;
    bool waterImpact = false;
    bool tireTouchdownSmoke = false;
    Vec3 impactPoint{};
    Vec3 impactNormal{0.0f, 1.0f, 0.0f};
    float impactSpeedMps = 0.0f;
};

void StepAircraftPhysics(
    AircraftState& ac,
    const World& world,
    float dt,
    StepEvents* outEvents = nullptr);

// Build active local component collision boxes (omits detached wing/tail so no invisible collision remains!)
int GetAircraftCollisionBoxes(
    const AircraftState& ac,
    std::array<ComponentCollisionBox, 7>& outBoxes);

float GetAircraftBroadphaseRadius(AircraftType type);

// Gun muzzle & rocket rail local coordinates
int GetGunMuzzleLocalPositions(AircraftType type, std::array<Vec3, 4>& outLocalMuzzles);
Vec3 GetRocketRailLocalPosition(int railIndex); // 0..7 under Kestrel wings
int GetRocketLaunchOrderRailIndex(int sequenceIdx); // Alternating outer-to-inner

} // namespace bw
