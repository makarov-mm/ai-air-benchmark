#pragma once

#include <vector>
#include <array>
#include <cstdint>
#include "core/Math.h"
#include "core/Random.h"
#include "core/World.h"
#include "core/FlightModel.h"

namespace bw {

enum class ProjectileKind : uint8_t {
    Bullet = 0,
    Rocket = 1
};

struct Projectile {
    bool active = false;
    ProjectileKind kind = ProjectileKind::Bullet;
    int ownerAircraftId = -1;
    bool ownerIsPlayer = false;
    bool isTracer = false;

    Vec3 position{};
    Vec3 prevPosition{};
    Vec3 velocity{};
    Vec3 launchAircraftInitialVel{};
    Vec3 railDirWorld{0.0f, 0.0f, -1.0f};
    float ageSec = 0.0f;
    float maxLifetimeSec = 4.0f;
    float smokeEmitAccum = 0.0f;
};

enum class DebrisKind : uint8_t {
    DetachedLeftWing = 0,
    DetachedRightWing,
    DetachedTail,
    CowlingPanel,
    PropellerBlade,
    EngineBlock,
    MetalShard
};

struct DebrisPiece {
    bool active = false;
    DebrisKind kind = DebrisKind::MetalShard;
    AircraftType sourceAircraft = AircraftType::ViperV3;
    Vec3 position{};
    Vec3 prevPosition{};
    Quat orientation = Quat::Identity();
    Quat prevOrientation = Quat::Identity();
    Vec3 velocity{};
    Vec3 angularVelocity{};
    Vec3 scale{1.0f, 1.0f, 1.0f};
    float ageSec = 0.0f;
    float maxLifetimeSec = 18.0f;
    bool inWater = false;
    bool settledOnGround = false;
    float smokeEmitAccum = 0.0f;
    std::vector<DamageDecal> transferredDecals;
};

enum class ParticleKind : uint8_t {
    SmokeGray = 0,
    SmokeDark,
    FireFlash,
    Spark,
    RocketSmoke,
    WaterSpray,
    WaterFoamRing,
    DustPlume,
    BrassCasing,
    GroundScorch
};

struct Particle {
    bool active = false;
    ParticleKind kind = ParticleKind::SmokeGray;
    Vec3 position{};
    Vec3 prevPosition{};
    Vec3 velocity{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
    float sizeStart = 0.5f;
    float sizeEnd = 2.0f;
    float rotationRad = 0.0f;
    float angularVel = 0.0f;
    float ageSec = 0.0f;
    float lifetimeSec = 2.0f;
};

struct DynamicFlashLight {
    bool active = false;
    Vec3 position{};
    Vec3 color{1.0f, 0.72f, 0.32f};
    float intensity = 0.0f;
    float radius = 25.0f;
    float ageSec = 0.0f;
    float lifetimeSec = 0.35f;
};

struct CombatTelemetry {
    int playerRoundsFired = 0;
    int playerRoundsHitEnemy = 0;
    int playerRocketsFired = 0;
    int playerRocketsHitEnemy = 0;
    float playerDamageTaken = 0.0f;

    float hitConfirmTimerSec = 0.0f;
    float incomingFireIndicatorSec = 0.0f;
    Vec3 lastIncomingFireOriginWorld{};
    float cameraShakeImpulse = 0.0f;
};

class CombatSystem {
public:
    static constexpr size_t kMaxProjectiles = 1024;
    static constexpr size_t kMaxDebris = 192;
    static constexpr size_t kMaxParticles = 3072;
    static constexpr size_t kMaxFlashLights = 16;

    static constexpr float kGunConvergenceDistM = 300.0f;
    static constexpr float kGunMuzzleSpeedMps = 820.0f;
    static constexpr float kGunRoundsPerSecPerGun = 12.0f;
    static constexpr float kGunDamage = 8.0f;

    static constexpr float kRocketMinIntervalSec = 0.35f;
    static constexpr float kRocketBurnTimeSec = 1.2f;
    static constexpr float kRocketTargetDeltaSpeedMps = 420.0f;
    static constexpr float kRocketMaxLifetimeSec = 8.0f;
    static constexpr float kRocketDirectDamage = 110.0f;
    static constexpr float kRocketBlastCenterDamage = 45.0f;
    static constexpr float kRocketBlastRadiusM = 14.0f;

    CombatSystem();
    void Reset();

    void Step(
        std::vector<AircraftState>& aircraft,
        const World& world,
        float dt);

    // Trigger weapon firing (called automatically inside Step from ac.controls, or directly in tests)
    void FireGunsBurstTick(AircraftState& shooter, float dt);
    bool TryFireSingleRocket(AircraftState& shooter);

    // Spawn staged explosion, breakup debris, or surface impact effects
    void TriggerCatastrophicBreakup(AircraftState& victim, const World& world, const Vec3& impulseDir);
    void SpawnMajorExplosion(const Vec3& worldPos, const Vec3& baseVel, float scale = 1.0f);
    void SpawnWaterImpactEffects(const Vec3& worldPos, float energyScale = 1.0f);
    void SpawnLandImpactEffects(const Vec3& worldPos, const Vec3& normal, float energyScale = 1.0f);

    // Advisory gun lead calculation (300m convergence, projectile travel time, relative velocity & gravity)
    static Vec3 ComputeGunConvergenceWorldPoint(const AircraftState& shooter);
    static bool ComputeAdvisoryLeadWorldPoint(
        const AircraftState& shooter,
        const AircraftState& target,
        Vec3& outLeadWorldPos);

    const std::vector<Projectile>& GetProjectiles() const { return m_projectiles; }
    const std::vector<DebrisPiece>& GetDebris() const { return m_debris; }
    const std::vector<Particle>& GetParticles() const { return m_particles; }
    const std::array<DynamicFlashLight, kMaxFlashLights>& GetFlashLights() const { return m_flashLights; }
    const CombatTelemetry& GetTelemetry() const { return m_telemetry; }
    CombatTelemetry& MutableTelemetry() { return m_telemetry; }

    int CountLiveProjectiles() const;
    int CountActiveDebris() const;
    int CountActiveParticles() const;

private:
    Projectile& AllocateProjectile();
    DebrisPiece& AllocateDebris(const Vec3& refPos);
    Particle& AllocateParticle(ParticleKind kind);
    void AddFlashLight(const Vec3& pos, const Vec3& color, float intensity, float radius, float lifetime);

    void ApplyComponentDamage(
        AircraftState& victim,
        HitComponent comp,
        float damage,
        const Vec3& localHitPos,
        const Vec3& localHitNormal,
        bool isRocket,
        const World& world);

    void DetachComponentDebris(
        AircraftState& victim,
        HitComponent comp,
        DebrisKind debrisKind,
        const Vec3& localAttachOffset);

    Rng m_rng;
    std::vector<Projectile> m_projectiles;
    std::vector<DebrisPiece> m_debris;
    std::vector<Particle> m_particles;
    std::array<DynamicFlashLight, kMaxFlashLights> m_flashLights{};
    size_t m_nextProjectileSlot = 0;
    size_t m_nextParticleSlot = 0;
    CombatTelemetry m_telemetry{};
};

} // namespace bw
