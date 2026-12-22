#pragma once

#include "Math.h"
#include "World.h"
#include "Aircraft.h"
#include <vector>
#include <array>
#include <cstdint>

namespace bw {

constexpr float kGunConvergenceDist  = 300.0f;
constexpr float kGunMuzzleSpeed      = 820.0f;
constexpr float kGunDamage           = 8.0f;
constexpr float kRocketAccelDuration = 1.2f;
constexpr float kRocketTargetDeltaV  = 420.0f;
constexpr float kRocketMaxLifetime   = 8.0f;
constexpr float kRocketMinInterval   = 0.35f;
constexpr float kRocketOwnerExclude  = 0.16f;
constexpr float kRocketDirectDamage  = 110.0f;
constexpr float kRocketBlastDamage   = 45.0f;
constexpr float kRocketBlastRadius   = 14.0f;

constexpr size_t kMaxBullets        = 512;
constexpr size_t kMaxRockets        = 32;
constexpr size_t kMaxDebris         = 160;
constexpr size_t kMaxParticles      = 2400;
constexpr size_t kMaxFlashLights    = 12;
constexpr size_t kMaxGroundScorches = 32;
constexpr size_t kMaxWaterRipples   = 32;

struct BulletProjectile {
    bool active = false;
    int ownerId = -1;
    bool ownerIsPlayer = false;
    bool isTracer = false;
    Vec3 pos{0.0f};
    Vec3 prevPos{0.0f};
    Vec3 vel{0.0f};
    float age = 0.0f;
    float maxAge = 3.2f;
};

struct RocketProjectile {
    bool active = false;
    int ownerId = -1;
    bool ownerIsPlayer = false;
    Vec3 pos{0.0f};
    Vec3 prevPos{0.0f};
    Vec3 vel{0.0f};
    Vec3 railDir{0.0f, 0.0f, -1.0f};
    float age = 0.0f;
    float smokeAccum = 0.0f;
};

enum class DebrisShape : uint8_t {
    LeftWingOuter = 0,
    RightWingOuter,
    TailSection,
    EngineBlock,
    CowlingPanel,
    PropPart,
    MetalShard,
    SpentCasing
};

struct DebrisPiece {
    bool active = false;
    AircraftType sourceType = AircraftType::Viper;
    DebrisShape shape = DebrisShape::MetalShard;
    Vec3 pos{0.0f};
    Vec3 prevPos{0.0f};
    Quat rot = Quat::Identity();
    Quat prevRot = Quat::Identity();
    Vec3 vel{0.0f};
    Vec3 omega{0.0f};
    Vec3 scale{1.0f};
    float dragCoeff = 0.4f;
    float flutterStrength = 0.0f; // Higher for flat wings/panels, 0 for heavy engine blocks
    float age = 0.0f;
    float maxAge = 24.0f;
    bool onFire = false;
    bool smoking = false;
    bool hitSurface = false;
    bool sinking = false;
    float smokeAccum = 0.0f;
    std::vector<SurfaceDecal> decals;
};

enum class ParticleKind : uint8_t {
    SmokeDark = 0,
    SmokeLight,
    SmokeEngine,
    RocketTrail,
    FlameCore,
    FlameOrange,
    Spark,
    WaterSpray,
    WaterFoam,
    LandDust,
    TireSmoke,
    MuzzleFlash
};

struct Particle {
    bool active = false;
    ParticleKind kind = ParticleKind::SmokeDark;
    Vec3 pos{0.0f};
    Vec3 vel{0.0f};
    Vec4 colorStart{1.0f, 1.0f, 1.0f, 1.0f};
    Vec4 colorEnd{0.2f, 0.2f, 0.2f, 0.0f};
    float sizeStart = 1.0f;
    float sizeEnd = 6.0f;
    float age = 0.0f;
    float maxAge = 2.0f;
    float drag = 0.8f;
    float gravityScale = 0.0f;
    float windInfluence = 1.0f;
    float rotation = 0.0f;
    float rotSpeed = 0.0f;
    float emissive = 0.0f;
    int priority = 1; // Higher priority (explosions/near camera) protected from early overwrite
};

struct ExplosionFlash {
    bool active = false;
    Vec3 pos{0.0f};
    Vec3 color{1.0f, 0.65f, 0.25f};
    float intensity = 0.0f;
    float radius = 45.0f;
    float age = 0.0f;
    float maxAge = 0.35f;
};

struct GroundScorch {
    bool active = false;
    Vec3 pos{0.0f};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    float radius = 6.0f;
    float smokeTimer = 0.0f;
    float smokeAccum = 0.0f;
};

struct WaterRipple {
    bool active = false;
    Vec3 pos{0.0f};
    float age = 0.0f;
    float maxAge = 7.0f;
    float startRadius = 2.5f;
    float endRadius = 42.0f;
};

struct CombatStats {
    uint32_t playerGunShotsFired = 0;
    uint32_t playerGunHits = 0;
    uint32_t playerRocketsFired = 0;
    uint32_t playerRocketHits = 0;
    float    playerHitMarkerTimer = 0.0f;
    bool     playerHitMarkerKill = false;
    float    incomingFireTimer = 0.0f;
    Vec3     incomingFireDirWorld{0.0f, 0.0f, -1.0f};
    float    cameraTraumaImpulse = 0.0f;
};

struct HitCallbackInfo {
    int victimId = -1;
    int attackerId = -1;
    bool attackerIsPlayer = false;
    bool wasRocket = false;
    DamageComponent component = DamageComponent::Fuselage;
    float damage = 0.0f;
    bool causedKill = false;
    Vec3 worldPos{0.0f};
};

class CombatSystem {
public:
    CombatSystem();
    void Reset(uint64_t seed = kDefaultSeed);

    // Fire guns & rockets for an aircraft during a fixed physics tick
    void ProcessAircraftWeapons(Aircraft& ac, float dt);

    // Advance all projectiles, perform swept hits, update debris, particles, flashes, decals & smoke
    void Step(float dt, float simTimeSec, const World& world, std::vector<Aircraft>& aircraft,
              const Vec3& cameraPos, std::vector<HitCallbackInfo>& outHits);

    // Apply damage directly to an aircraft component (used by hits, blasts, crashes & benchmark staging)
    bool ApplyComponentDamage(Aircraft& victim, DamageComponent comp, float damage,
                              const Vec3& hitWorldPos, const Vec3& hitWorldNormal,
                              bool isBlastOrFire, int attackerId, bool attackerIsPlayer,
                              bool wasRocket, std::vector<HitCallbackInfo>& outHits);

    // Trigger explicit staged breakup / crash effects
    void TriggerCatastrophicBreakup(Aircraft& ac, const Vec3& impulseDir);
    void TriggerSurfaceImpact(Aircraft& ac, const Vec3& pos, const Vec3& normal, bool water, float energy);
    void SpawnMajorExplosion(const Vec3& pos, float scale = 1.0f, bool overWater = false);
    void SpawnWaterSplash(const Vec3& pos, float scale = 1.0f);
    void SpawnLandImpactEffects(const Vec3& pos, const Vec3& normal, float scale = 1.0f);
    void SpawnTireSmoke(const Vec3& pos, float intensity);

    // Query active in-flight player ordnance (used to let fired shots resolve before out-of-ammo failure)
    bool HasActivePlayerOrdnance() const noexcept;

    const std::vector<BulletProjectile>& Bullets() const noexcept { return m_bullets; }
    const std::vector<RocketProjectile>& Rockets() const noexcept { return m_rockets; }
    const std::vector<DebrisPiece>& Debris() const noexcept { return m_debris; }
    const std::vector<Particle>& Particles() const noexcept { return m_particles; }
    const std::vector<ExplosionFlash>& FlashLights() const noexcept { return m_flashes; }
    const std::vector<GroundScorch>& GroundScorches() const noexcept { return m_scorches; }
    const std::vector<WaterRipple>& WaterRipples() const noexcept { return m_ripples; }
    CombatStats& Stats() noexcept { return m_stats; }
    const CombatStats& Stats() const noexcept { return m_stats; }

    uint32_t ActiveBulletCount() const noexcept;
    uint32_t ActiveRocketCount() const noexcept;
    uint32_t ActiveDebrisCount() const noexcept;
    uint32_t ActiveParticleCount() const noexcept;

private:
    Particle& AllocParticle(int priority, const Vec3& pos, const Vec3& camPos);
    DebrisPiece& AllocDebris();
    void SpawnDetachedPart(Aircraft& ac, DebrisShape shape, const Vec3& localOrigin,
                           const Vec3& extraVel, float drag, float flutter,
                           bool smoking, bool onFire, DamageComponent decalSource);
    void DetonateRocket(const RocketProjectile& r, const Vec3& hitPos, const Vec3& hitNormal,
                        bool hitWater, int directVictimId, DamageComponent directComp,
                        const World& world, std::vector<Aircraft>& aircraft,
                        std::vector<HitCallbackInfo>& outHits);
    void EmitAircraftDamageSmoke(Aircraft& ac, float dt, const Vec3& camPos);

    Rng64 m_rng;
    std::vector<BulletProjectile> m_bullets;
    std::vector<RocketProjectile> m_rockets;
    std::vector<DebrisPiece> m_debris;
    std::vector<Particle> m_particles;
    std::vector<ExplosionFlash> m_flashes;
    std::vector<GroundScorch> m_scorches;
    std::vector<WaterRipple> m_ripples;
    size_t m_bulletCursor = 0;
    size_t m_debrisCursor = 0;
    size_t m_particleCursor = 0;
    size_t m_flashCursor = 0;
    size_t m_scorchCursor = 0;
    size_t m_rippleCursor = 0;
    CombatStats m_stats{};
    std::array<float, 16> m_engineSmokeAccum{};
};

} // namespace bw
