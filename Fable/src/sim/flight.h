// BREAKWATER - aircraft state and the six-degree-of-freedom flight and ground model.
// The same code flies the player's aircraft and every AI aircraft.
#pragma once

#include "sim/aircraft_spec.h"
#include "sim/world.h"

namespace bw {

constexpr int kPhysicsHz = 120;
constexpr float kPhysicsDt = 1.0f / 120.0f;

enum class FlapSetting : uint8_t { Takeoff = 0, Up = 1, Landing = 2 };
inline float flapTarget(FlapSetting f) {
    return f == FlapSetting::Up ? 0.0f : (f == FlapSetting::Takeoff ? 0.45f : 1.0f);
}
inline const char* flapName(FlapSetting f) {
    return f == FlapSetting::Up ? "UP" : (f == FlapSetting::Takeoff ? "TAKEOFF" : "LANDING");
}

// Flying:  controllable aircraft (possibly damaged).
// Falling: destroyed in the air (structural failure); still simulated as a rigid body until it hits something.
// Wreck:   on the ground or ditched; slides to a stop and then stays where it is.
// Gone:    removed from the simulation (broke up or impacted).
enum class AircraftState : uint8_t { Inactive, Flying, Falling, Wreck, Gone };

// Continuous control demands. Pitch > 0 pulls the nose up, roll > 0 rolls right, yaw > 0 swings the nose right.
struct ControlInput {
    float pitch = 0.0f, roll = 0.0f, yaw = 0.0f;
    float throttle = 0.0f;
    bool brake = false;
    bool fire = false;
};

enum AircraftEvent : uint32_t {
    EvTouchdown = 1u << 0,     // a main wheel touched the ground after being airborne
    EvHardLanding = 1u << 1,
    EvGearCollapse = 1u << 2,
    EvCrashGround = 1u << 3,   // high-energy impact with terrain
    EvCrashWater = 1u << 4,    // high-energy impact with the sea
    EvCrashBuilding = 1u << 5,
    EvDitch = 1u << 6,         // low-energy water landing
    EvBellyContact = 1u << 7,  // airframe touched the ground at low energy (start of a slide)
    EvWreckStopped = 1u << 8,
    EvScrape = 1u << 9,        // airframe is scraping along the ground this tick
    EvTireSmoke = 1u << 10,
};

struct Aircraft {
    const AircraftSpec* spec = nullptr;
    int id = -1;
    int team = 0; // 0 = player, 1 = hostile
    AircraftState state = AircraftState::Inactive;

    // Rigid body state.
    Vec3 pos, vel;
    Quat rot;
    Vec3 omega; // body frame angular velocity (x pitch up, y yaw left, z roll left)
    Vec3 prevPos;
    Quat prevRot;

    // Controls.
    ControlInput input;
    float stickPitch = 0.0f, stickRoll = 0.0f, stickYaw = 0.0f;
    float elevator = 0.0f, aileron = 0.0f, rudder = 0.0f;
    float pitchTrim = 0.0f;
    float rollTrim = 0.0f;   // automatic aileron trim against the pull of a damaged wing (player only)
    float rollIdleTime = 0.0f; // time since the roll keys were last used
    float throttle = 0.0f;
    FlapSetting flapSetting = FlapSetting::Up;
    float flapPos = 0.0f;
    bool gearDown = false;
    float gearPos = 0.0f;
    bool gearBroken = false;
    bool assists = true;   // coordination, torque trim and ground steering assistance
    bool autoTrim = true;  // automatic pitch trim and damage roll trim (player only; AI pilots trim themselves)
    float groundHeadingRef = 0.0f;   // heading held by the ground steering assistance
    bool groundHeadingValid = false;

    // Engines.
    float enginePower[2] = {0.0f, 0.0f};
    float engineRpm[2] = {0.0f, 0.0f};
    float propAngle[2] = {0.0f, 0.0f};
    float engineThrust[2] = {0.0f, 0.0f};
    float propWash = 0.0f;
    float propTorque = 0.0f; // reaction torque about the roll axis (N m)

    // Landing gear.
    float wheelComp[3] = {0.0f, 0.0f, 0.0f};
    float wheelSpin[3] = {0.0f, 0.0f, 0.0f};  // rad/s
    float wheelAngle[3] = {0.0f, 0.0f, 0.0f};
    float wheelLoad[3] = {0.0f, 0.0f, 0.0f};
    float brakeSlip[3] = {0.0f, 0.0f, 0.0f};
    bool wheelContact[3] = {false, false, false};
    bool weightOnWheels = false;
    float airborneTime = 0.0f;

    // Damage.
    float integrity[CompCount] = {0, 0, 0, 0, 0, 0};
    bool detached[CompCount] = {false, false, false, false, false, false};
    float controlHealth[5] = {1, 1, 1, 1, 1}; // indexed by ControlKind
    float fire = 0.0f;
    bool wrecked = false;         // on the ground and no longer controllable
    bool destroyedCounted = false;
    float damageTaken = 0.0f;

    // Derived flight data (refreshed every physics step).
    float aoa = 0.0f, beta = 0.0f, ias = 0.0f, tas = 0.0f, loadFactor = 1.0f, verticalSpeed = 0.0f;
    float stall = 0.0f, agl = 0.0f, dynamicPressure = 0.0f;

    // Events raised during the last step.
    uint32_t events = 0;
    float eventSinkRate = 0.0f;
    Vec3 eventPos;
    int eventWheel = -1;

    // Weapons.
    int ammo[4] = {0, 0, 0, 0};
    int gunTimer[4] = {0, 0, 0, 0};
    int tracerCount[4] = {0, 0, 0, 0};
    int rocketsLeft = 0;
    bool rocketOnRail[8] = {false, false, false, false, false, false, false, false};
    int rocketCooldownTicks = 0;
    int roundsFired = 0;
    int roundsHit = 0;
    int rocketsFired = 0;
    int rocketsHit = 0;
    float gunFlash = 0.0f;
    float lastHitTime = -100.0f;
    float lastDamagedTime = -100.0f;
    Vec3 lastDamageDir;

    uint32_t rngState = 1;

    bool active() const { return state != AircraftState::Inactive && state != AircraftState::Gone; }
    bool flyable() const { return state == AircraftState::Flying && !wrecked; }
};

void aircraftReset(Aircraft& a, const AircraftSpec& spec, int id, int team);
// Places the aircraft in flight with the given velocity along its nose.
void aircraftPlaceAirborne(Aircraft& a, Vec3 pos, float headingRad, float speed, float throttle);
// Places the aircraft on its landing gear in a three-point attitude (not yet settled).
void aircraftPlaceOnGround(Aircraft& a, const World& world, float east, float north, float headingRad);
// Advances one physics step.
void aircraftStep(Aircraft& a, const World& world, float dt, float simTime);

inline Vec3 aircraftForward(const Aircraft& a) { return rotate(a.rot, Vec3{0.0f, 0.0f, -1.0f}); }
inline Vec3 aircraftUp(const Aircraft& a) { return rotate(a.rot, Vec3{0.0f, 1.0f, 0.0f}); }
inline Vec3 aircraftRight(const Aircraft& a) { return rotate(a.rot, Vec3{1.0f, 0.0f, 0.0f}); }
inline Vec3 bodyToWorld(const Aircraft& a, Vec3 local) { return a.pos + rotate(a.rot, local); }
inline Vec3 pointVelocity(const Aircraft& a, Vec3 local) { return a.vel + rotate(a.rot, cross(a.omega, local)); }
float aircraftHeading(const Aircraft& a);  // compass heading, radians
float aircraftPitch(const Aircraft& a);    // nose above the horizon, radians
float aircraftBank(const Aircraft& a);     // right wing down positive, radians
float componentHealth(const Aircraft& a, Component c); // 0..1
// Total specific energy (J/kg) used by the energy sanity tests.
float aircraftSpecificEnergy(const Aircraft& a);

} // namespace bw
