// BREAKWATER - the complete gameplay simulation: aircraft, weapons, damage, debris, effects,
// enemy AI and the Harbor Patrol mission. The game and the headless tests run exactly this code.
// One call to Sim::step() advances the world by one fixed physics tick (1/120 s).
#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/noise.h"
#include "sim/flight.h"

namespace bw {

// ---- Player input for one physics tick --------------------------------------------------------
enum InputBit : uint32_t {
    InThrottleUp = 1u << 0,
    InThrottleDown = 1u << 1,
    InPitchDown = 1u << 2,   // Up arrow: nose down
    InPitchUp = 1u << 3,     // Down arrow: pull up
    InRollLeft = 1u << 4,
    InRollRight = 1u << 5,
    InYawLeft = 1u << 6,
    InYawRight = 1u << 7,
    InBrake = 1u << 8,
    InFire = 1u << 9,
    // Edge-triggered bits: set only on the tick the key went down.
    InGear = 1u << 10,
    InFlaps = 1u << 11,
    InRocket = 1u << 12,
    InNextTarget = 1u << 13,
    InStart = 1u << 14,      // Enter: begin from READY or retry from the results screen
    InRestart = 1u << 15,    // Restart Mission from the pause menu
};
constexpr uint32_t kHeldInputMask = 0x3FFu;
struct PlayerInput {
    uint32_t bits = 0;
};

// ---- Projectiles ---------------------------------------------------------------------------------
struct Bullet {
    Vec3 pos, prevPos, vel;
    float age = 0.0f;
    uint8_t owner = 0;
    bool tracer = false;
    bool active = false;
};

struct Rocket {
    Vec3 pos, prevPos, vel, dir;
    float age = 0.0f;
    uint8_t owner = 0;
    bool active = false;
    uint32_t seed = 0;
};

// ---- Damage marks anchored on an airframe ---------------------------------------------------------
enum class DecalKind : uint8_t { BulletHole, Scorch, Chip };
struct HitDecal {
    Vec3 localPos, localNormal;
    float size = 0.1f;
    float seed = 0.0f;
    DecalKind kind = DecalKind::BulletHole;
    uint8_t component = 0;
};
constexpr int kMaxDecalsPerAircraft = 48;

// ---- Debris ---------------------------------------------------------------------------------------
enum class DebrisKind : uint8_t { Fuselage, WingL, WingR, Tail, Engine0, Engine1, Propeller, Panel, Count };
struct Debris {
    bool active = false;
    DebrisKind kind = DebrisKind::Panel;
    AircraftType type = AircraftType::Kestrel;
    int sourceAircraft = -1;        // aircraft slot whose mesh sections and decals this piece shows
    uint32_t detachedMask = 0;      // components that were already missing from the source at breakup
    Vec3 pos, prevPos, vel;
    Quat rot, prevRot;
    Vec3 omega;                     // body frame
    Vec3 centerOffset;              // offset of the piece's center from the source aircraft origin (body frame)
    float mass = 100.0f;
    float dragArea = 1.0f;
    float flutter = 0.0f;           // 0 = dense block, 1 = large flat panel
    float radius = 1.0f;
    float age = 0.0f;
    float smoke = 0.0f;             // smoke emission strength
    float fire = 0.0f;
    bool resting = false;           // lying on the ground
    bool sinking = false;           // in the water
    float restTime = 0.0f;
    float emitAcc = 0.0f;
    uint32_t seed = 0;
    std::array<HitDecal, 16> decals{};
    int decalCount = 0;
};
constexpr int kMaxDebris = 64;

// ---- Particles (visual effects, simulated at the physics rate) -----------------------------------
enum class ParticleType : uint8_t {
    SmokeLight, SmokeDark, SmokeWhite, Fire, Flash, Spark, Spray, Foam, Dust, Shard, Casing, TireSmoke, Fireball, Count
};
struct Particle {
    Vec3 pos, vel;
    float age = 0.0f, life = 1.0f;
    float size0 = 1.0f, size1 = 1.0f;
    float rot = 0.0f, rotVel = 0.0f;
    float drag = 0.5f;       // 1/s velocity relaxation toward the wind
    float gravity = 0.0f;    // multiple of g (negative = buoyant)
    float alpha = 1.0f;
    float heat = 0.0f;       // emissive strength
    float r = 1.0f, g = 1.0f, b = 1.0f;
    ParticleType type = ParticleType::SmokeLight;
    uint8_t variant = 0;
    bool active = false;
};
constexpr int kMaxParticles = 12000;

struct WorldMark {
    Vec3 pos;
    float radius = 1.0f;
    float age = 0.0f;
    uint8_t kind = 0; // 0 = scorch on land, 1 = foam ring on water, 2 = ripple
    bool active = false;
};
constexpr int kMaxWorldMarks = 24;

struct LightFlash {
    Vec3 pos;
    Vec3 color;
    float radius = 40.0f;
    float age = 0.0f, life = 0.3f;
    bool active = false;
};
constexpr int kMaxLightFlashes = 8;

// Memory of the stick-and-rudder flight controller (shared by AI pilots and the test pilot).
struct FlightControlState {
    float loadIntegral = 0.0f;
    float yawIntegral = 0.0f;   // rudder trim found while tracking a point with the nose
    float prevPitchErr = 0.0f, prevYawErr = 0.0f;
    bool fineValid = false;
    // Gun tracking: the requested direction of the previous tick and its filtered angular rate.
    Vec3 prevDir, dirRate;
    bool dirValid = false;
};

// ---- Enemy AI --------------------------------------------------------------------------------------
enum class AiState : uint8_t { Inactive, Patrol, Approach, Attack, Break, Evade, Extend, Regroup, TerrainAvoid, Disabled, Count };
const char* aiStateName(AiState s);
enum class AiRole : uint8_t { Lead, Wingman, Escort, Strike };

struct AiPilot {
    AiState state = AiState::Inactive;
    AiState resumeState = AiState::Patrol; // state to return to after terrain avoidance
    AiRole role = AiRole::Lead;
    float stateTime = 0.0f;
    float decisionTimer = 0.0f;
    float perceptionTimer = 0.0f;
    // Perception of the target.
    bool seesTarget = false;
    float lastSeenTime = -100.0f;
    Vec3 lastKnownPos, lastKnownVel;
    float blindTime = 0.0f;
    // Maneuvering.
    Vec3 steerDir{0.0f, 0.0f, -1.0f};
    float speedTarget = 90.0f;
    float maxG = 4.5f;
    float breakSign = 1.0f;
    float climbBias = 0.0f;
    float holdTime = 0.0f;       // planned duration of the current timed state
    float firstPassDelay = 0.0f; // wingman: delay before the first attack
    int passes = 0;
    float jinkTimer = 0.0f;
    // Gunnery.
    float burstTime = 0.0f;
    float burstCooldown = 0.0f;
    float reaction = 0.0f;       // time the firing solution has been continuously valid
    int burstsThisRun = 0;       // bursts fired in the current attack run
    float inRangeTime = 0.0f;    // time spent inside gun range in the current attack run
    Vec3 aimBias;                // aiming bias of the current attack run (x sideways, y vertical)
    float aimPhase = 0.0f;
    // Strike aircraft route and orbit.
    int routeIndex = 0;
    float orbitAngle = 0.0f;
    float underFireTime = -100.0f;
    Vec3 threatDir;
    // Flight controller memory.
    FlightControlState control;
    Vec3 formationOffset;        // escort: offset from the strike aircraft in its heading frame
    Rng rng;
    // Diagnostics.
    float lastRange = 0.0f;
    float lastAimError = 0.0f; // radians between the nose and the pilot's aim point
};

// ---- Mission ---------------------------------------------------------------------------------------
enum class MissionPhase : uint8_t { Ready, Takeoff, ClearChannel, Intercept, ReturnToBase, Complete, Failed };
const char* missionPhaseName(MissionPhase p);
enum class FailReason : uint8_t { None, Destroyed, Crashed, Ditched, BoundaryTimeout, OutOfAmmunition };
enum class Prompt : uint8_t { None, IncreaseThrottle, PullUp, RetractGear, FlapsUp, GearBlocked, Count };

struct NavMarker {
    bool active = false;
    Vec3 pos;
    const char* label = "";
};

struct Mission {
    MissionPhase phase = MissionPhase::Ready;
    FailReason failReason = FailReason::None;
    float clock = 0.0f;            // elapsed mission time (starts with Enter)
    float phaseTime = 0.0f;
    float endClock = 0.0f;         // mission clock when the mission ended
    float aftermath = 0.0f;        // time since the mission ended
    int kills = 0;
    int score = 0;
    int bestScore = 0;
    bool newBest = false;
    bool wave1Spawned = false, wave2Spawned = false;
    bool airborne = false;         // the player has left the ground at least once
    float brakeReleaseTime = -1.0f;
    float firstEngagementTime = -1.0f;
    Prompt prompt = Prompt::None;
    float promptTime = 0.0f;
    bool gearPromptDone = false, flapPromptDone = false;
    char eventMessage[64] = {0};
    float eventMessageTime = 0.0f; // remaining display time
    float gearBlockedTime = 0.0f;
    NavMarker marker;
    // Patrol area.
    bool boundaryWarning = false;
    bool ceilingWarning = false;
    bool outside = false;
    float boundaryCountdown = 20.0f;
    // Landing.
    bool attemptActive = false;    // a landing attempt (first touchdown seen) is in progress
    Vec3 touchPos;
    float touchSink = 0.0f;
    bool touchOnRunway = false;
    bool touchCentered = false;
    int bounces = 0;
    float slowTimer = 0.0f;
    bool landed = false;
    bool precision = false;
    int landingScore = 0;
    float airTimeSinceTouch = 0.0f;
    // Ammunition failure tracking.
    float dryTimer = 0.0f;
    // Targeting and contact knowledge of the player.
    int selectedTarget = -1;
    std::array<bool, 5> contactVisible{};
    std::array<float, 5> contactLastSeen{};
    std::array<Vec3, 5> contactLastPos{};
    float contactTimer = 0.0f;
    // Statistics.
    int rocketsFired = 0, rocketHits = 0;
    float hitMarkerTime = -100.0f;  // mission clock of the last confirmed hit by the player
    float incomingTime = -100.0f;   // mission clock of the last hit taken by the player
    Vec3 incomingDir;               // world direction the last incoming fire came from
};

// Events the presentation layer reacts to (camera shake, HUD). Cleared at the start of every tick.
struct SimFeedback {
    float shake = 0.0f;          // impulse added to the camera shake this tick
    bool playerFired = false;
    bool playerHit = false;      // the player was hit this tick
    bool explosionNear = false;
    bool restarted = false;
};

constexpr int kMaxAircraft = 5; // slot 0 is the player, slots 1..4 are the four hostile aircraft
constexpr int kMaxBullets = 1536;
constexpr int kMaxRockets = 12;

class Sim {
public:
    void init(const World* world);
    // Resets everything to the initial mission state (identical world and AI seed on every restart).
    void resetMission();
    void step(const PlayerInput& input);

    const World& world() const { return *m_world; }
    Aircraft& player() { return aircraft[0]; }
    const Aircraft& player() const { return aircraft[0]; }
    bool missionOver() const { return mission.phase == MissionPhase::Complete || mission.phase == MissionPhase::Failed; }
    float cloudTime() const { return simTime; }

    // ---- State (public: the renderer, HUD and tests read it directly) ----
    std::array<Aircraft, kMaxAircraft> aircraft;
    std::array<AiPilot, kMaxAircraft> pilots;
    std::array<std::array<HitDecal, kMaxDecalsPerAircraft>, kMaxAircraft> decals;
    std::array<int, kMaxAircraft> decalCount{};
    std::vector<Bullet> bullets;
    std::array<Rocket, kMaxRockets> rockets;
    std::array<Debris, kMaxDebris> debris;
    std::vector<Particle> particles;
    std::array<WorldMark, kMaxWorldMarks> marks;
    std::array<LightFlash, kMaxLightFlashes> lights;
    Mission mission;
    SimFeedback feedback;
    uint64_t tick = 0;          // physics ticks since the last reset
    float simTime = 0.0f;       // seconds since the last reset (drives wind, clouds and effects)
    float throttleLever = 0.0f; // the player's throttle lever (retained when keys are released)
    int liveBullets = 0, liveParticles = 0, liveDebris = 0;
    uint32_t restartCount = 0;
    bool testNoEnemyFire = false; // test hook: enemies never open fire
    bool testNoAimError = false;  // test hook: enemy pilots aim without their deliberate error
    bool testInvulnerable = false; // test hook: the player takes no damage
    std::string bestScorePath;     // when set, a new best score is written to this file

    // ---- Helpers shared with the AI and the HUD ----
    bool computeLead(const Aircraft& shooter, const Aircraft& target, Vec3& leadPoint, float& timeOfFlight) const;
    Vec3 convergencePoint(const Aircraft& a) const;
    bool enemyAlive(int slot) const; // an enemy that still counts as a live target
    bool enemyCanFly(int slot) const;
    int livingEnemies() const;
    void setEventMessage(const char* text, float seconds = 4.0f);
    // Applies damage to one component. Returns true when the component failed.
    bool applyDamage(int target, Component comp, float amount, Vec3 worldPos, Vec3 worldDir, int attacker, bool explosive);
    void spawnEnemy(int slot, AircraftType type, AiRole role, Vec3 pos, float heading, float speed);
    // Effects (public so that the benchmark director can stage events with the normal effect code).
    void fxExplosion(Vec3 pos, Vec3 vel, float scale, bool overWater);
    void fxSplash(Vec3 pos, float scale);
    void fxImpactSparks(Vec3 pos, Vec3 dir, Vec3 baseVel);
    void fxDustPuff(Vec3 pos, float scale);
    void fxGroundImpact(Vec3 pos, float scale);
    void breakUp(int slot, Vec3 impulseDir);
    void detachComponent(int slot, Component comp);
    void markDestroyed(int slot, int attacker);
    void fireGuns(Aircraft& a);
    bool fireRocket(Aircraft& a);
    Particle* allocParticle(Vec3 pos);
    Debris* allocDebris();

    // ---- Internal steps (public so that the headless tests can exercise them in isolation) ----
    void applyPlayerInput(const PlayerInput& input);
    void updateAi(float dt);
    void stepWeapons(float dt);
    void stepBullets(float dt);
    void stepRockets(float dt);
    void explodeRocket(Rocket& r, Vec3 pos, int directTarget, Component directComp, bool hitWater);
    void stepCollisions();
    void handleAircraftEvents(int slot);
    void stepDebris(float dt);
    void stepParticles(float dt);
    void emitAircraftEffects(int slot, float dt);
    void updateMission(float dt);
    void updateContacts(float dt);
    void addDecal(int slot, Component comp, Vec3 localPos, Vec3 localNormal, DecalKind kind, float size);
    bool segmentHitsAircraft(const Aircraft& a, Vec3 w0, Vec3 w1, float& t, int& volumeIndex, Vec3& localPoint, Vec3& localNormal) const;
    void addMark(Vec3 pos, float radius, uint8_t kind);
    void addLight(Vec3 pos, Vec3 color, float radius, float life);
    void selectNearestTarget();
    void spawnWave1();
    void spawnWave2();
    void failMission(FailReason reason);
    void completeMission();

    const World* m_world = nullptr;
    Rng m_rngGameplay, m_rngFx;
    int m_particleCursor = 0;
    int m_bulletCursor = 0;
    float m_fxAccumulator[kMaxAircraft][4] = {};
    bool m_prevFire[kMaxAircraft] = {};
};

const char* missionObjective(const Mission& m);
const char* failReasonText(FailReason r);
const char* promptText(Prompt p);

// Best-score persistence (a small text file next to the executable). Implemented in mission.cpp.
int loadBestScore(const std::string& path);
bool saveBestScore(const std::string& path, int score);

} // namespace bw
