#include "core/Combat.h"

namespace bw {

CombatSystem::CombatSystem()
    : m_rng(kFixedWorldSeed, 202u) {
    m_projectiles.resize(kMaxProjectiles);
    m_debris.resize(kMaxDebris);
    m_particles.resize(kMaxParticles);
    Reset();
}

void CombatSystem::Reset() {
    m_rng.Seed(kFixedWorldSeed, 202u);
    for (auto& p : m_projectiles) p.active = false;
    for (auto& d : m_debris) {
        d.active = false;
        d.transferredDecals.clear();
    }
    for (auto& pt : m_particles) pt.active = false;
    for (auto& fl : m_flashLights) fl.active = false;
    m_nextProjectileSlot = 0;
    m_nextParticleSlot = 0;
    m_telemetry = CombatTelemetry{};
}

Projectile& CombatSystem::AllocateProjectile() {
    for (size_t i = 0; i < kMaxProjectiles; ++i) {
        size_t idx = (m_nextProjectileSlot + i) % kMaxProjectiles;
        if (!m_projectiles[idx].active) {
            m_nextProjectileSlot = (idx + 1) % kMaxProjectiles;
            m_projectiles[idx] = Projectile{};
            m_projectiles[idx].active = true;
            return m_projectiles[idx];
        }
    }
    Projectile& p = m_projectiles[m_nextProjectileSlot];
    m_nextProjectileSlot = (m_nextProjectileSlot + 1) % kMaxProjectiles;
    p = Projectile{};
    p.active = true;
    return p;
}

DebrisPiece& CombatSystem::AllocateDebris(const Vec3& refPos) {
    for (auto& d : m_debris) {
        if (!d.active) {
            d = DebrisPiece{};
            d.active = true;
            return d;
        }
    }
    // Reuse oldest/most distant piece without erasing fresh debris near refPos
    size_t bestIdx = 0;
    float bestScore = -1.0f;
    for (size_t i = 0; i < m_debris.size(); ++i) {
        float dist = (m_debris[i].position - refPos).Length();
        float score = m_debris[i].ageSec * 25.0f + dist * 0.1f;
        if (score > bestScore) {
            bestScore = score;
            bestIdx = i;
        }
    }
    m_debris[bestIdx] = DebrisPiece{};
    m_debris[bestIdx].active = true;
    return m_debris[bestIdx];
}

Particle& CombatSystem::AllocateParticle(ParticleKind kind) {
    for (size_t i = 0; i < 32; ++i) {
        size_t idx = (m_nextParticleSlot + i) % kMaxParticles;
        if (!m_particles[idx].active) {
            m_nextParticleSlot = (idx + 1) % kMaxParticles;
            m_particles[idx] = Particle{};
            m_particles[idx].active = true;
            m_particles[idx].kind = kind;
            return m_particles[idx];
        }
    }
    // Prefer replacing an aged particle (> 0.6s old) so fresh explosion cores are never erased
    for (size_t i = 0; i < 64; ++i) {
        size_t idx = (m_nextParticleSlot + i) % kMaxParticles;
        if (m_particles[idx].ageSec > 0.6f) {
            m_nextParticleSlot = (idx + 1) % kMaxParticles;
            m_particles[idx] = Particle{};
            m_particles[idx].active = true;
            m_particles[idx].kind = kind;
            return m_particles[idx];
        }
    }
    Particle& pt = m_particles[m_nextParticleSlot];
    m_nextParticleSlot = (m_nextParticleSlot + 1) % kMaxParticles;
    pt = Particle{};
    pt.active = true;
    pt.kind = kind;
    return pt;
}

void CombatSystem::AddFlashLight(const Vec3& pos, const Vec3& color, float intensity, float radius, float lifetime) {
    for (auto& fl : m_flashLights) {
        if (!fl.active) {
            fl.active = true;
            fl.position = pos;
            fl.color = color;
            fl.intensity = intensity;
            fl.radius = radius;
            fl.ageSec = 0.0f;
            fl.lifetimeSec = lifetime;
            return;
        }
    }
    // Replace dimmest flash light
    size_t best = 0;
    float lowest = 1e30f;
    for (size_t i = 0; i < kMaxFlashLights; ++i) {
        float rem = m_flashLights[i].intensity * (1.0f - m_flashLights[i].ageSec / std::max(0.01f, m_flashLights[i].lifetimeSec));
        if (rem < lowest) {
            lowest = rem;
            best = i;
        }
    }
    m_flashLights[best] = {true, pos, color, intensity, radius, 0.0f, lifetime};
}

Vec3 CombatSystem::ComputeGunConvergenceWorldPoint(const AircraftState& shooter) {
    // 300 m ahead along aircraft boresight
    return shooter.position + shooter.orientation.Rotate({0.0f, 0.0f, -kGunConvergenceDistM});
}

bool CombatSystem::ComputeAdvisoryLeadWorldPoint(
    const AircraftState& shooter,
    const AircraftState& target,
    Vec3& outLeadWorldPos) {
    Vec3 relPos = target.position - shooter.position;
    float dist = relPos.Length();
    if (dist < 15.0f || dist > 1000.0f) return false;

    // Iterative time-of-flight solve accounting for shooter velocity, target velocity, and gravity drop
    Vec3 relVel = target.velocity - shooter.velocity;
    float tFlight = dist / kGunMuzzleSpeedMps;
    for (int iter = 0; iter < 3; ++iter) {
        Vec3 predOffset = relPos + relVel * tFlight;
        tFlight = predOffset.Length() / kGunMuzzleSpeedMps;
    }

    // Gun boresight already compensates for gravity drop at 300m (~0.65m), so add residual gravity drop beyond boresight compensation
    float tConv = kGunConvergenceDistM / kGunMuzzleSpeedMps;
    float boreGravityComp = 0.5f * kGravity * tConv * tConv * (tFlight / std::max(tConv, 1e-4f));
    float actualGravityDrop = 0.5f * kGravity * tFlight * tFlight;
    float extraDrop = std::max(0.0f, actualGravityDrop - boreGravityComp);

    outLeadWorldPos = target.position + relVel * tFlight + Vec3{0.0f, extraDrop, 0.0f};
    return true;
}

void CombatSystem::FireGunsBurstTick(AircraftState& shooter, float dt) {
    (void)dt;
    if (!shooter.active || shooter.catastrophicallyDestroyed || shooter.crashedOnSurface) return;
    if (shooter.gunAmmoRemaining <= 0 || shooter.gunCooldownSec > 0.0f) return;

    std::array<Vec3, 4> muzzlesLocal{};
    int numGuns = GetGunMuzzleLocalPositions(shooter.type, muzzlesLocal);
    if (numGuns <= 0) return;

    // 12 rounds per second per gun => interval 1 / 12 = 0.083333 s per salvo across active wing guns!
    shooter.gunCooldownSec = 1.0f / kGunRoundsPerSecPerGun;

    // Convergence target 300 m ahead in local frame, elevated slightly to compensate gravity drop at 300 m
    float tConv = kGunConvergenceDistM / kGunMuzzleSpeedMps;
    float gravCompLocalY = 0.5f * kGravity * tConv * tConv;
    Vec3 convPointLocal{0.0f, gravCompLocalY, -kGunConvergenceDistM};
    Vec3 omegaWorld = shooter.orientation.Rotate(shooter.angularVelocityBody);

    bool anyFired = false;
    for (int g = 0; g < numGuns; ++g) {
        if (shooter.gunAmmoRemaining <= 0) break;
        // Do not fire guns located on a detached wing!
        if (muzzlesLocal[g].x < -0.5f && shooter.leftWingDetached) continue;
        if (muzzlesLocal[g].x >  0.5f && shooter.rightWingDetached) continue;

        shooter.gunAmmoRemaining--;
        shooter.gunRoundCounter++;
        anyFired = true;

        if (shooter.isPlayer) {
            m_telemetry.playerRoundsFired++;
        }

        Vec3 muzzleWorld = shooter.position + shooter.orientation.Rotate(muzzlesLocal[g]);
        Vec3 attachVelWorld = shooter.velocity + omegaWorld.Cross(muzzleWorld - shooter.position);

        // Converge toward 300 m boresight point + modest dispersion (~1.6 mrad)
        Vec3 aimDirLocal = (convPointLocal - muzzlesLocal[g]).Normalized({0.0f, 0.0f, -1.0f});
        aimDirLocal.x += m_rng.Signed() * 0.0017f;
        aimDirLocal.y += m_rng.Signed() * 0.0017f;
        aimDirLocal = aimDirLocal.Normalized();

        Vec3 aimDirWorld = shooter.orientation.Rotate(aimDirLocal);

        Projectile& proj = AllocateProjectile();
        proj.kind = ProjectileKind::Bullet;
        proj.ownerAircraftId = shooter.id;
        proj.ownerIsPlayer = shooter.isPlayer;
        // One visible tracer every fifth round!
        proj.isTracer = (shooter.gunRoundCounter % 5) == 0;
        proj.position = muzzleWorld;
        proj.prevPosition = muzzleWorld;
        proj.velocity = attachVelWorld + aimDirWorld * kGunMuzzleSpeedMps;
        proj.maxLifetimeSec = 3.2f;

        // Brief varied muzzle flash
        Particle& flash = AllocateParticle(ParticleKind::FireFlash);
        flash.position = muzzleWorld + aimDirWorld * 0.35f;
        flash.prevPosition = flash.position;
        flash.velocity = attachVelWorld;
        flash.color = {1.0f, 0.82f, 0.42f, 0.95f};
        flash.sizeStart = m_rng.Range(0.24f, 0.38f);
        flash.sizeEnd = 0.08f;
        flash.rotationRad = m_rng.Range(0.0f, kTwoPi);
        flash.lifetimeSec = 0.035f;

        // Emit spent brass casing from underside ejection port on some rounds
        if ((shooter.gunRoundCounter & 1) == 0) {
            Vec3 portWorld = muzzleWorld + shooter.orientation.Rotate({0.0f, -0.14f, 0.65f});
            Particle& casing = AllocateParticle(ParticleKind::BrassCasing);
            casing.position = portWorld;
            casing.prevPosition = portWorld;
            casing.velocity = attachVelWorld + shooter.orientation.Rotate({
                muzzlesLocal[g].x < 0.0f ? -1.4f : 1.4f,
                -3.2f + m_rng.Signed() * 0.5f,
                1.8f
            });
            casing.color = {0.92f, 0.74f, 0.28f, 1.0f};
            casing.sizeStart = 0.055f;
            casing.sizeEnd = 0.055f;
            casing.angularVel = m_rng.Signed() * 24.0f;
            casing.lifetimeSec = 1.1f;
        }
    }

    if (anyFired && shooter.isPlayer) {
        m_telemetry.cameraShakeImpulse = std::max(m_telemetry.cameraShakeImpulse, 0.065f);
        AddFlashLight(shooter.position + shooter.orientation.Forward() * 2.5f, {1.0f, 0.75f, 0.35f}, 1.4f, 10.0f, 0.04f);
    }
}

bool CombatSystem::TryFireSingleRocket(AircraftState& shooter) {
    if (!shooter.active || shooter.catastrophicallyDestroyed || shooter.crashedOnSurface) return false;
    if (shooter.type != AircraftType::KestrelK1) return false;
    if (shooter.rocketsRemaining <= 0 || shooter.rocketCooldownSec > 0.0f) return false;

    // Find next available rail in alternating outer-to-inner order (skipping rails on a detached wing)
    int chosenRail = -1;
    while (shooter.nextRocketSequenceIdx < 8) {
        int rail = GetRocketLaunchOrderRailIndex(shooter.nextRocketSequenceIdx++);
        if ((shooter.rocketRailMask & (1u << rail)) == 0u) continue;
        if (rail < 4 && shooter.leftWingDetached) {
            shooter.rocketRailMask &= static_cast<uint8_t>(~(1u << rail));
            shooter.rocketsRemaining = std::max(0, shooter.rocketsRemaining - 1);
            continue;
        }
        if (rail >= 4 && shooter.rightWingDetached) {
            shooter.rocketRailMask &= static_cast<uint8_t>(~(1u << rail));
            shooter.rocketsRemaining = std::max(0, shooter.rocketsRemaining - 1);
            continue;
        }
        chosenRail = rail;
        break;
    }

    if (chosenRail < 0) return false;

    shooter.rocketRailMask &= static_cast<uint8_t>(~(1u << chosenRail));
    shooter.rocketsRemaining = std::max(0, shooter.rocketsRemaining - 1);
    shooter.rocketCooldownSec = kRocketMinIntervalSec;

    if (shooter.isPlayer) {
        m_telemetry.playerRocketsFired++;
        m_telemetry.cameraShakeImpulse = std::max(m_telemetry.cameraShakeImpulse, 0.16f);
    }

    Vec3 railLocal = GetRocketRailLocalPosition(chosenRail);
    Vec3 railWorld = shooter.position + shooter.orientation.Rotate(railLocal);
    Vec3 omegaWorld = shooter.orientation.Rotate(shooter.angularVelocityBody);
    Vec3 attachVel = shooter.velocity + omegaWorld.Cross(railWorld - shooter.position);
    Vec3 railDirWorld = shooter.orientation.Rotate({0.0f, 0.008f, -1.0f}).Normalized();

    Projectile& rkt = AllocateProjectile();
    rkt.kind = ProjectileKind::Rocket;
    rkt.ownerAircraftId = shooter.id;
    rkt.ownerIsPlayer = shooter.isPlayer;
    rkt.isTracer = true;
    rkt.position = railWorld + railDirWorld * 0.6f;
    rkt.prevPosition = railWorld;
    rkt.velocity = attachVel + railDirWorld * 14.0f; // Initial rail launch kick
    rkt.launchAircraftInitialVel = attachVel;
    rkt.railDirWorld = railDirWorld;
    rkt.maxLifetimeSec = kRocketMaxLifetimeSec;

    // Launch puff under wing
    for (int i = 0; i < 4; ++i) {
        Particle& puff = AllocateParticle(ParticleKind::RocketSmoke);
        puff.position = railWorld - railDirWorld * (0.4f * static_cast<float>(i));
        puff.prevPosition = puff.position;
        puff.velocity = attachVel - railDirWorld * (18.0f + 4.0f * static_cast<float>(i)) + m_rng.UnitVector() * 1.5f;
        puff.color = {0.86f, 0.85f, 0.82f, 0.65f};
        puff.sizeStart = 0.35f;
        puff.sizeEnd = 1.85f;
        puff.lifetimeSec = 1.6f;
    }
    AddFlashLight(railWorld, {1.0f, 0.68f, 0.25f}, 3.0f, 16.0f, 0.12f);
    return true;
}

void CombatSystem::DetachComponentDebris(
    AircraftState& victim,
    HitComponent comp,
    DebrisKind debrisKind,
    const Vec3& localAttachOffset) {
    Vec3 attachWorld = victim.position + victim.orientation.Rotate(localAttachOffset);
    Vec3 omegaWorld = victim.orientation.Rotate(victim.angularVelocityBody);
    Vec3 attachVel = victim.velocity + omegaWorld.Cross(attachWorld - victim.position);

    DebrisPiece& piece = AllocateDebris(attachWorld);
    piece.kind = debrisKind;
    piece.sourceAircraft = victim.type;
    piece.position = attachWorld;
    piece.prevPosition = attachWorld;
    piece.orientation = victim.orientation;
    piece.prevOrientation = victim.orientation;
    // Bounded separation impulse preserving momentum direction & speed
    Vec3 outward = victim.orientation.Rotate(localAttachOffset.Normalized({0.0f, 1.0f, 0.0f}));
    piece.velocity = attachVel + outward * m_rng.Range(3.5f, 8.5f) + Vec3{0.0f, m_rng.Range(1.0f, 4.0f), 0.0f};
    piece.angularVelocity = {m_rng.Signed() * 5.5f, m_rng.Signed() * 4.5f, m_rng.Signed() * 7.5f};
    piece.maxLifetimeSec = 22.0f;

    // Transfer persistent decals anchored on this component to the detached piece!
    auto it = victim.decals.begin();
    while (it != victim.decals.end()) {
        if (it->component == comp) {
            DamageDecal transferred = *it;
            transferred.localPos -= localAttachOffset;
            piece.transferredDecals.push_back(transferred);
            it = victim.decals.erase(it);
        } else {
            ++it;
        }
    }

    // Spawn small torn metal fragments & flash at separation joint
    for (int i = 0; i < 10; ++i) {
        DebrisPiece& shard = AllocateDebris(attachWorld);
        shard.kind = DebrisKind::MetalShard;
        shard.sourceAircraft = victim.type;
        shard.position = attachWorld + m_rng.UnitVector() * 0.4f;
        shard.prevPosition = shard.position;
        shard.orientation = victim.orientation;
        shard.prevOrientation = victim.orientation;
        shard.velocity = attachVel + m_rng.UnitVector() * m_rng.Range(5.0f, 16.0f);
        shard.angularVelocity = m_rng.UnitVector() * 14.0f;
        shard.scale = {m_rng.Range(0.25f, 0.55f), 0.08f, m_rng.Range(0.25f, 0.65f)};
        shard.maxLifetimeSec = 8.0f;
    }
}

void CombatSystem::TriggerCatastrophicBreakup(AircraftState& victim, const World& world, const Vec3& impulseDir) {
    if (victim.catastrophicallyDestroyed && victim.countedAsDestroyed) {
        // Already broke up; avoid duplicating parts!
        return;
    }
    victim.catastrophicallyDestroyed = true;
    victim.fuselageIntegrity = 0.0f;

    SpawnMajorExplosion(victim.position, victim.velocity * 0.55f, victim.type == AircraftType::MantaM2 ? 1.45f : 1.0f);

    // Spawn 3-8 major recognizable pieces ONLY for sections that have NOT already detached!
    if (!victim.leftWingDetached) {
        victim.leftWingDetached = true;
        victim.leftWingIntegrity = 0.0f;
        DetachComponentDebris(victim, HitComponent::LeftWing, DebrisKind::DetachedLeftWing, {-2.6f, 0.0f, 0.0f});
    }
    if (!victim.rightWingDetached) {
        victim.rightWingDetached = true;
        victim.rightWingIntegrity = 0.0f;
        DetachComponentDebris(victim, HitComponent::RightWing, DebrisKind::DetachedRightWing, {2.6f, 0.0f, 0.0f});
    }
    if (!victim.tailDetached) {
        victim.tailDetached = true;
        victim.tailIntegrity = 0.0f;
        DetachComponentDebris(victim, HitComponent::Tail, DebrisKind::DetachedTail, {0.0f, 0.35f, 4.2f});
    }

    // Engine block(s), cowling panels & propeller blades
    const AircraftTuning& t = GetAircraftTuning(victim.type);
    for (int e = 0; e < t.numEngines; ++e) {
        Vec3 engLocal = (t.numEngines == 2)
            ? Vec3{e == 0 ? -2.85f : 2.85f, -0.08f, -1.45f}
            : Vec3{0.0f, 0.0f, -2.65f};
        Vec3 engWorld = victim.position + victim.orientation.Rotate(engLocal);
        Vec3 omegaWorld = victim.orientation.Rotate(victim.angularVelocityBody);
        Vec3 engVel = victim.velocity + omegaWorld.Cross(engWorld - victim.position);

        DebrisPiece& block = AllocateDebris(engWorld);
        block.kind = DebrisKind::EngineBlock;
        block.sourceAircraft = victim.type;
        block.position = engWorld;
        block.prevPosition = engWorld;
        block.orientation = victim.orientation;
        block.prevOrientation = victim.orientation;
        block.velocity = engVel + impulseDir * 5.0f + m_rng.UnitVector() * 4.0f;
        block.angularVelocity = m_rng.UnitVector() * 3.2f; // Heavy block tumbles slower
        block.maxLifetimeSec = 22.0f;

        for (int c = 0; c < 2; ++c) {
            DebrisPiece& cowl = AllocateDebris(engWorld);
            cowl.kind = (c == 0) ? DebrisKind::CowlingPanel : DebrisKind::PropellerBlade;
            cowl.sourceAircraft = victim.type;
            cowl.position = engWorld + m_rng.UnitVector() * 0.6f;
            cowl.prevPosition = cowl.position;
            cowl.orientation = victim.orientation;
            cowl.prevOrientation = victim.orientation;
            cowl.velocity = engVel + m_rng.UnitVector() * m_rng.Range(8.0f, 20.0f);
            cowl.angularVelocity = m_rng.UnitVector() * 11.0f;
            cowl.maxLifetimeSec = 15.0f;
        }
    }

    // Two dozen lightweight fluttering shards
    for (int s = 0; s < 26; ++s) {
        DebrisPiece& shard = AllocateDebris(victim.position);
        shard.kind = DebrisKind::MetalShard;
        shard.sourceAircraft = victim.type;
        shard.position = victim.position + m_rng.UnitVector() * 1.4f;
        shard.prevPosition = shard.position;
        shard.orientation = victim.orientation;
        shard.prevOrientation = victim.orientation;
        shard.velocity = victim.velocity + m_rng.UnitVector() * m_rng.Range(8.0f, 28.0f);
        shard.angularVelocity = m_rng.UnitVector() * 16.0f;
        shard.scale = {m_rng.Range(0.25f, 0.75f), 0.08f, m_rng.Range(0.25f, 0.75f)};
        shard.maxLifetimeSec = 11.0f;
    }

    // Tumble remaining central fuselage hulk toward ground/water
    victim.angularVelocityBody += {m_rng.Signed() * 3.5f, m_rng.Signed() * 3.0f, m_rng.Signed() * 5.0f};
    (void)world;
}

void CombatSystem::ApplyComponentDamage(
    AircraftState& victim,
    HitComponent comp,
    float damage,
    const Vec3& localHitPos,
    const Vec3& localHitNormal,
    bool isRocket,
    const World& world) {
    if (damage <= 0.0f || victim.catastrophicallyDestroyed) return;

    if (victim.isPlayer) {
        m_telemetry.playerDamageTaken += damage;
        m_telemetry.cameraShakeImpulse = std::max(m_telemetry.cameraShakeImpulse, isRocket ? 0.55f : 0.16f);
    }

    // Anchor persistent bullet hole / scorch decal in local aircraft coordinates!
    if (victim.decals.size() >= AircraftState::kMaxDecals) {
        victim.decals.erase(victim.decals.begin());
    }
    DamageDecal decal{};
    decal.component = comp;
    decal.localPos = localHitPos;
    decal.localNormal = localHitNormal;
    decal.radius = isRocket ? 0.55f : 0.13f;
    decal.scorch = isRocket ? 0.95f : 0.55f;
    victim.decals.push_back(decal);

    // Apply damage strictly to the struck component (no duplicate full fuselage routing!)
    switch (comp) {
        case HitComponent::Fuselage:
            victim.fuselageIntegrity = std::max(0.0f, victim.fuselageIntegrity - damage);
            if (victim.fuselageIntegrity <= 0.0f) {
                TriggerCatastrophicBreakup(victim, world, {0.0f, 1.0f, 0.0f});
            }
            break;

        case HitComponent::LeftWing:
            if (!victim.leftWingDetached) {
                victim.leftWingIntegrity = std::max(0.0f, victim.leftWingIntegrity - damage);
                if (victim.leftWingIntegrity <= 0.0f) {
                    victim.leftWingDetached = true;
                    DetachComponentDebris(victim, HitComponent::LeftWing, DebrisKind::DetachedLeftWing, {-2.6f, 0.0f, 0.0f});
                }
            }
            break;

        case HitComponent::RightWing:
            if (!victim.rightWingDetached) {
                victim.rightWingIntegrity = std::max(0.0f, victim.rightWingIntegrity - damage);
                if (victim.rightWingIntegrity <= 0.0f) {
                    victim.rightWingDetached = true;
                    DetachComponentDebris(victim, HitComponent::RightWing, DebrisKind::DetachedRightWing, {2.6f, 0.0f, 0.0f});
                }
            }
            break;

        case HitComponent::Tail:
            if (!victim.tailDetached) {
                victim.tailIntegrity = std::max(0.0f, victim.tailIntegrity - damage);
                if (victim.tailIntegrity <= 0.0f) {
                    victim.tailDetached = true;
                    DetachComponentDebris(victim, HitComponent::Tail, DebrisKind::DetachedTail, {0.0f, 0.35f, 4.2f});
                }
            }
            break;

        case HitComponent::Engine0:
            victim.engines[0].integrity = std::max(0.0f, victim.engines[0].integrity - damage);
            if (victim.engines[0].integrity <= 0.0f) {
                victim.engines[0].failed = true;
            }
            break;

        case HitComponent::Engine1:
            victim.engines[1].integrity = std::max(0.0f, victim.engines[1].integrity - damage);
            if (victim.engines[1].integrity <= 0.0f) {
                victim.engines[1].failed = true;
            }
            break;

        case HitComponent::None:
            break;
    }
}

void CombatSystem::SpawnMajorExplosion(const Vec3& worldPos, const Vec3& baseVel, float scale) {
    // 1. Very brief bright hot core + dynamic world flash light
    AddFlashLight(worldPos, {1.0f, 0.78f, 0.36f}, 18.0f * scale, 95.0f * scale, 0.38f);
    {
        Particle& core = AllocateParticle(ParticleKind::FireFlash);
        core.position = worldPos;
        core.prevPosition = worldPos;
        core.velocity = baseVel * 0.25f;
        core.color = {3.5f, 2.8f, 1.6f, 1.0f}; // HDR bright core
        core.sizeStart = 2.2f * scale;
        core.sizeEnd = 7.5f * scale;
        core.lifetimeSec = 0.14f;
    }

    // 2. Expanding multi-lobe orange fireball
    for (int i = 0; i < 14; ++i) {
        Vec3 dir = m_rng.UnitVector();
        Particle& fire = AllocateParticle(ParticleKind::FireFlash);
        fire.position = worldPos + dir * (1.2f * scale);
        fire.prevPosition = fire.position;
        fire.velocity = baseVel * 0.35f + dir * m_rng.Range(6.0f, 18.0f) * scale + Vec3{0.0f, 4.0f, 0.0f};
        fire.color = {2.1f, m_rng.Range(0.75f, 1.25f), 0.22f, 0.95f};
        fire.sizeStart = m_rng.Range(1.6f, 2.8f) * scale;
        fire.sizeEnd = m_rng.Range(5.5f, 9.5f) * scale;
        fire.rotationRad = m_rng.Range(0.0f, kTwoPi);
        fire.angularVel = m_rng.Signed() * 2.2f;
        fire.lifetimeSec = m_rng.Range(0.45f, 0.85f);
    }

    // 3. Darker rolling smoke puffs & longer drifting smoke column
    for (int i = 0; i < 24; ++i) {
        Vec3 dir = m_rng.UnitVector();
        Particle& smk = AllocateParticle(ParticleKind::SmokeDark);
        smk.position = worldPos + dir * (1.8f * scale);
        smk.prevPosition = smk.position;
        smk.velocity = baseVel * 0.2f + dir * m_rng.Range(3.0f, 12.0f) * scale + Vec3{0.0f, m_rng.Range(2.0f, 8.0f), 0.0f};
        float shade = m_rng.Range(0.11f, 0.24f);
        smk.color = {shade, shade * 0.98f, shade * 0.96f, 0.88f};
        smk.sizeStart = m_rng.Range(2.2f, 4.0f) * scale;
        smk.sizeEnd = m_rng.Range(10.0f, 18.0f) * scale;
        smk.rotationRad = m_rng.Range(0.0f, kTwoPi);
        smk.angularVel = m_rng.Signed() * 0.8f;
        smk.lifetimeSec = m_rng.Range(5.5f, 11.0f);
    }

    // 4. Glowing spark/ember streaks
    for (int i = 0; i < 28; ++i) {
        Vec3 dir = m_rng.UnitVector();
        Particle& spk = AllocateParticle(ParticleKind::Spark);
        spk.position = worldPos;
        spk.prevPosition = worldPos;
        spk.velocity = baseVel * 0.5f + dir * m_rng.Range(16.0f, 44.0f) * scale;
        spk.color = {2.6f, 1.5f, 0.4f, 1.0f};
        spk.sizeStart = 0.22f * scale;
        spk.sizeEnd = 0.05f;
        spk.lifetimeSec = m_rng.Range(0.55f, 1.35f);
    }
}

void CombatSystem::SpawnWaterImpactEffects(const Vec3& worldPos, float energyScale) {
    Vec3 basePos{worldPos.x, 0.05f, worldPos.z};

    // Tall vertical water spray plume
    int count = std::clamp(static_cast<int>(18.0f * energyScale), 4, 34);
    for (int i = 0; i < count; ++i) {
        Particle& sp = AllocateParticle(ParticleKind::WaterSpray);
        sp.position = basePos + Vec3{m_rng.Signed() * 1.4f, 0.2f, m_rng.Signed() * 1.4f} * energyScale;
        sp.prevPosition = sp.position;
        sp.velocity = {
            m_rng.Signed() * 6.5f * energyScale,
            m_rng.Range(11.0f, 28.0f) * energyScale,
            m_rng.Signed() * 6.5f * energyScale
        };
        sp.color = {0.88f, 0.94f, 0.98f, 0.85f};
        sp.sizeStart = 0.85f * energyScale;
        sp.sizeEnd = 5.2f * energyScale;
        sp.lifetimeSec = m_rng.Range(1.4f, 2.8f);
    }

    // Expanding surface foam & ripple rings
    for (int r = 0; r < 2; ++r) {
        Particle& ring = AllocateParticle(ParticleKind::WaterFoamRing);
        ring.position = {worldPos.x, 0.08f, worldPos.z};
        ring.prevPosition = ring.position;
        ring.velocity = {0.0f, 0.0f, 0.0f};
        ring.color = {0.90f, 0.96f, 1.0f, 0.82f};
        ring.sizeStart = (1.5f + 1.5f * static_cast<float>(r)) * energyScale;
        ring.sizeEnd = (14.0f + 8.0f * static_cast<float>(r)) * energyScale;
        ring.lifetimeSec = 3.2f + 1.4f * static_cast<float>(r);
    }
}

void CombatSystem::SpawnLandImpactEffects(const Vec3& worldPos, const Vec3& normal, float energyScale) {
    // Persistent dark ground scorch mark
    {
        Particle& scorch = AllocateParticle(ParticleKind::GroundScorch);
        scorch.position = worldPos + normal * 0.08f;
        scorch.prevPosition = scorch.position;
        scorch.velocity = normal; // Store surface normal in velocity for oriented quad rendering!
        scorch.color = {0.07f, 0.065f, 0.06f, 0.88f};
        scorch.sizeStart = 4.8f * energyScale;
        scorch.sizeEnd = 5.2f * energyScale;
        scorch.lifetimeSec = 28.0f;
    }

    // Thrown dirt, dust & lingering dark smoke column
    int count = std::clamp(static_cast<int>(16.0f * energyScale), 4, 28);
    for (int i = 0; i < count; ++i) {
        Particle& dust = AllocateParticle(ParticleKind::DustPlume);
        dust.position = worldPos + normal * 0.4f;
        dust.prevPosition = dust.position;
        dust.velocity = normal * m_rng.Range(5.0f, 16.0f) * energyScale + m_rng.UnitVector() * (7.0f * energyScale);
        dust.color = {0.42f, 0.36f, 0.28f, 0.80f};
        dust.sizeStart = 1.2f * energyScale;
        dust.sizeEnd = 7.5f * energyScale;
        dust.lifetimeSec = m_rng.Range(2.2f, 4.8f);
    }
    for (int i = 0; i < 12; ++i) {
        Particle& smk = AllocateParticle(ParticleKind::SmokeDark);
        smk.position = worldPos + Vec3{m_rng.Signed(), 0.8f, m_rng.Signed()} * energyScale;
        smk.prevPosition = smk.position;
        smk.velocity = {m_rng.Signed() * 1.8f, m_rng.Range(3.0f, 6.5f), m_rng.Signed() * 1.8f};
        smk.color = {0.16f, 0.15f, 0.14f, 0.82f};
        smk.sizeStart = 1.8f * energyScale;
        smk.sizeEnd = 12.0f * energyScale;
        smk.lifetimeSec = m_rng.Range(6.0f, 13.0f);
    }
}

void CombatSystem::Step(
    std::vector<AircraftState>& aircraft,
    const World& world,
    float dt) {
    if (m_telemetry.hitConfirmTimerSec > 0.0f) {
        m_telemetry.hitConfirmTimerSec = std::max(0.0f, m_telemetry.hitConfirmTimerSec - dt);
    }
    if (m_telemetry.incomingFireIndicatorSec > 0.0f) {
        m_telemetry.incomingFireIndicatorSec = std::max(0.0f, m_telemetry.incomingFireIndicatorSec - dt);
    }
    m_telemetry.cameraShakeImpulse = std::max(0.0f, m_telemetry.cameraShakeImpulse - dt * 1.8f);

    Vec3 windWorld = World::GetWindVelocityWorld();
    Vec3 playerPos = aircraft.empty() ? Vec3{} : aircraft[0].position;

    // 1. Trigger active weapons & engine damage world-space smoke emission
    for (auto& ac : aircraft) {
        if (!ac.active) continue;
        if (ac.gunCooldownSec > 0.0f) ac.gunCooldownSec = std::max(0.0f, ac.gunCooldownSec - dt);
        if (ac.rocketCooldownSec > 0.0f) ac.rocketCooldownSec = std::max(0.0f, ac.rocketCooldownSec - dt);
        if (ac.controls.fireGuns) {
            FireGunsBurstTick(ac, dt);
        }
        if (ac.controls.fireRocketPulse) {
            TryFireSingleRocket(ac);
            ac.controls.fireRocketPulse = false;
        }

        // Engine damage smoke / occasional flame emitted at engine source, remaining in world space!
        const AircraftTuning& t = GetAircraftTuning(ac.type);
        for (int e = 0; e < t.numEngines; ++e) {
            float hpFrac = ac.engines[e].IntegrityFraction();
            if (hpFrac < 0.60f && !ac.crashedOnSurface) {
                Vec3 engLocal = (t.numEngines == 2)
                    ? Vec3{e == 0 ? -2.85f : 2.85f, -0.08f, -0.55f}
                    : Vec3{0.0f, -0.05f, -1.55f};
                Vec3 srcWorld = ac.position + ac.orientation.Rotate(engLocal);
                float emitProb = (hpFrac < 0.25f) ? (42.0f * dt) : (16.0f * dt);
                if (m_rng.NextFloat01() < emitProb) {
                    bool dense = hpFrac < 0.25f;
                    Particle& smk = AllocateParticle(dense ? ParticleKind::SmokeDark : ParticleKind::SmokeGray);
                    smk.position = srcWorld;
                    smk.prevPosition = srcWorld;
                    smk.velocity = ac.velocity * 0.14f + windWorld + m_rng.UnitVector() * 1.2f + Vec3{0.0f, 0.9f, 0.0f};
                    float c = dense ? m_rng.Range(0.14f, 0.24f) : m_rng.Range(0.52f, 0.68f);
                    smk.color = {c, c, c, dense ? 0.80f : 0.48f};
                    smk.sizeStart = dense ? 0.65f : 0.45f;
                    smk.sizeEnd = dense ? 6.2f : 3.8f;
                    smk.rotationRad = m_rng.Range(0.0f, kTwoPi);
                    smk.angularVel = m_rng.Signed() * 1.1f;
                    smk.lifetimeSec = dense ? 4.8f : 2.8f;

                    if (dense && m_rng.NextFloat01() < 0.26f) {
                        Particle& flm = AllocateParticle(ParticleKind::FireFlash);
                        flm.position = srcWorld;
                        flm.prevPosition = srcWorld;
                        flm.velocity = ac.velocity * 0.55f + m_rng.UnitVector() * 1.5f;
                        flm.color = {2.0f, 0.95f, 0.25f, 0.9f};
                        flm.sizeStart = 0.45f;
                        flm.sizeEnd = 1.15f;
                        flm.lifetimeSec = 0.16f;
                    }
                }
            }
        }

        // Falling broken wreck smoke trail
        if (ac.catastrophicallyDestroyed && !ac.crashedOnSurface && m_rng.NextFloat01() < 48.0f * dt) {
            Particle& smk = AllocateParticle(ParticleKind::SmokeDark);
            smk.position = ac.position + m_rng.UnitVector() * 0.7f;
            smk.prevPosition = smk.position;
            smk.velocity = ac.velocity * 0.12f + windWorld + Vec3{0.0f, 1.5f, 0.0f};
            smk.color = {0.15f, 0.15f, 0.15f, 0.85f};
            smk.sizeStart = 1.1f;
            smk.sizeEnd = 8.5f;
            smk.lifetimeSec = 6.5f;
        }
    }

    // 2. Step Projectiles & Swept Segment Hit Detection
    for (auto& p : m_projectiles) {
        if (!p.active) continue;
        p.prevPosition = p.position;
        p.ageSec += dt;
        if (p.ageSec >= p.maxLifetimeSec) {
            if (p.kind == ProjectileKind::Rocket) {
                SpawnMajorExplosion(p.position, p.velocity * 0.2f, 0.55f);
            }
            p.active = false;
            continue;
        }

        if (p.kind == ProjectileKind::Bullet) {
            // Aerodynamic drag + gravity
            Vec3 vRel = p.velocity - windWorld;
            float spd = vRel.Length();
            p.velocity += (Vec3{0.0f, -kGravity, 0.0f} - vRel * (0.00032f * spd)) * dt;
        } else {
            // Unguided rocket: accelerates for 1.2 s along rail direction to ~420 m/s delta, then coasts under gravity & drag
            if (p.ageSec <= kRocketBurnTimeSec) {
                float thrustAccel = (kRocketTargetDeltaSpeedMps / kRocketBurnTimeSec) + 18.0f; // Compensate burn drag so delta ~= 420 m/s
                p.velocity += (p.railDirWorld * thrustAccel + Vec3{0.0f, -kGravity * 0.45f, 0.0f}) * dt;
            } else {
                Vec3 vRel = p.velocity - windWorld;
                float spd = vRel.Length();
                p.velocity += (Vec3{0.0f, -kGravity, 0.0f} - vRel * (0.00075f * spd)) * dt;
            }

            // Continuous world-space rocket smoke trail & motor flame
            Vec3 stepDelta = p.velocity * dt;
            float stepDist = stepDelta.Length();
            p.smokeEmitAccum += std::max(dt * 140.0f, stepDist / 1.9f);
            int puffsThisStep = std::min(10, static_cast<int>(p.smokeEmitAccum));
            p.smokeEmitAccum -= static_cast<float>(puffsThisStep);
            bool burning = p.ageSec <= kRocketBurnTimeSec;
            for (int k = 0; k < puffsThisStep; ++k) {
                float uFrac = (static_cast<float>(k) + 0.5f) / static_cast<float>(puffsThisStep);
                Particle& tr = AllocateParticle(ParticleKind::RocketSmoke);
                tr.position = p.prevPosition + stepDelta * uFrac;
                tr.prevPosition = tr.position;
                tr.velocity = windWorld + m_rng.UnitVector() * (burning ? 1.1f : 0.5f);
                tr.color = burning ? Vec4{0.92f, 0.90f, 0.86f, 0.42f} : Vec4{0.78f, 0.78f, 0.78f, 0.22f};
                tr.sizeStart = burning ? 0.36f : 0.25f;
                tr.sizeEnd = burning ? 2.85f : 1.95f;
                tr.lifetimeSec = burning ? 3.2f : 1.5f;
            }
            if (burning) {
                Particle& flm = AllocateParticle(ParticleKind::FireFlash);
                flm.position = p.position + stepDelta - p.railDirWorld * 0.65f;
                flm.prevPosition = flm.position;
                flm.velocity = p.velocity * 0.85f;
                flm.color = {2.8f, 1.55f, 0.45f, 0.92f};
                flm.sizeStart = 0.28f;
                flm.sizeEnd = 0.10f;
                flm.lifetimeSec = 0.045f;
            }
        }

        p.position += p.velocity * dt;

        // Resolve earliest valid hit along swept segment [prevPosition, position]
        float bestT = 2.0f;
        int hitAircraftIdx = -1;
        HitComponent hitComp = HitComponent::None;
        SegmentHit bestCompHit{};

        Vec3 segMid = (p.prevPosition + p.position) * 0.5f;
        float segHalf = (p.position - p.prevPosition).Length() * 0.5f + 0.5f;
        float projRadius = (p.kind == ProjectileKind::Rocket) ? 0.16f : 0.05f;

        for (size_t ai = 0; ai < aircraft.size(); ++ai) {
            const AircraftState& ac = aircraft[ai];
            if (!ac.active) continue;
            // Owner-collision exclusion during separation
            if (ac.id == p.ownerAircraftId && p.ageSec < 0.22f) continue;

            // Incoming fire cue when hostile rounds pass near player
            if (!p.ownerIsPlayer && ac.isPlayer) {
                float dPlayer = (segMid - ac.position).Length();
                if (dPlayer < 26.0f) {
                    m_telemetry.incomingFireIndicatorSec = 0.75f;
                    m_telemetry.lastIncomingFireOriginWorld = p.prevPosition - p.velocity.Normalized() * 120.0f;
                }
            }

            // Broadphase sphere test against interpolated / swept aircraft position
            float broadR = GetAircraftBroadphaseRadius(ac.type) + segHalf + projRadius;
            if ((ac.position - segMid).LengthSq() > broadR * broadR) continue;

            // Swept relative motion: transform p.prevPosition relative to ac.prevPosition and p.position relative to ac.position!
            Vec3 relP0 = ac.orientation.Rotate(ac.prevOrientation.InverseRotate(p.prevPosition - ac.prevPosition)) + ac.position;
            Vec3 relP1 = p.position;

            std::array<ComponentCollisionBox, 7> boxes{};
            int boxCount = GetAircraftCollisionBoxes(ac, boxes);
            for (int b = 0; b < boxCount; ++b) {
                SegmentHit h = IntersectSegmentLocalBox(
                    relP0, relP1,
                    ac.position, ac.orientation,
                    boxes[b].localCenter, boxes[b].localHalfExtents,
                    projRadius);
                if (h.hit && h.t < bestT) {
                    bestT = h.t;
                    hitAircraftIdx = static_cast<int>(ai);
                    hitComp = boxes[b].component;
                    bestCompHit = h;
                }
            }
        }

        // Check solid scenery & terrain/water
        SegmentHit scenHit{};
        bool hitScenery = world.RaycastScenery(p.prevPosition, p.position, &scenHit, nullptr);
        float scenT = hitScenery ? scenHit.t : 2.0f;

        Vec3 surfHitPos{}, surfHitNormal{0.0f, 1.0f, 0.0f};
        bool hitWater = false;
        bool hitSurface = world.RaycastTerrainAndWater(p.prevPosition, p.position, &surfHitPos, &surfHitNormal, &hitWater);
        float surfT = 2.0f;
        if (hitSurface) {
            float segLen = (p.position - p.prevPosition).Length();
            surfT = segLen > 1e-5f ? Saturate((surfHitPos - p.prevPosition).Length() / segLen) : 0.0f;
        }

        float earliestEnvT = std::min(scenT, surfT);
        if (hitAircraftIdx >= 0 && bestT <= earliestEnvT) {
            // Direct aircraft component hit!
            AircraftState& victim = aircraft[static_cast<size_t>(hitAircraftIdx)];
            Vec3 impactWorld = bestCompHit.worldPoint;

            if (p.kind == ProjectileKind::Bullet) {
                if (p.ownerIsPlayer && !victim.isPlayer) {
                    m_telemetry.playerRoundsHitEnemy++;
                    m_telemetry.hitConfirmTimerSec = 0.22f;
                }
                ApplyComponentDamage(victim, hitComp, kGunDamage, bestCompHit.localPoint, bestCompHit.localNormal, false, world);

                // Brief flash & directional sparks/fragments
                Particle& fl = AllocateParticle(ParticleKind::FireFlash);
                fl.position = impactWorld;
                fl.prevPosition = impactWorld;
                fl.velocity = victim.velocity * 0.7f;
                fl.color = {2.2f, 1.6f, 0.6f, 1.0f};
                fl.sizeStart = 0.28f;
                fl.sizeEnd = 0.72f;
                fl.lifetimeSec = 0.07f;

                for (int s = 0; s < 6; ++s) {
                    Particle& sp = AllocateParticle(ParticleKind::Spark);
                    sp.position = impactWorld;
                    sp.prevPosition = impactWorld;
                    sp.velocity = victim.velocity * 0.6f + bestCompHit.worldNormal * m_rng.Range(6.0f, 16.0f) + m_rng.UnitVector() * 5.0f;
                    sp.color = {2.4f, 1.7f, 0.55f, 1.0f};
                    sp.sizeStart = 0.11f;
                    sp.sizeEnd = 0.03f;
                    sp.lifetimeSec = m_rng.Range(0.18f, 0.38f);
                }
            } else {
                // Direct rocket hit + blast radius damage once per affected component!
                if (p.ownerIsPlayer && !victim.isPlayer) {
                    m_telemetry.playerRocketsHitEnemy++;
                    m_telemetry.hitConfirmTimerSec = 0.38f;
                }
                ApplyComponentDamage(victim, hitComp, kRocketDirectDamage, bestCompHit.localPoint, bestCompHit.localNormal, true, world);
                SpawnMajorExplosion(impactWorld, victim.velocity * 0.35f, 0.85f);

                // Blast damage across all aircraft within 14 m (not occluded by terrain, once per component)
                for (auto& other : aircraft) {
                    if (!other.active) continue;
                    if ((other.position - impactWorld).Length() > kRocketBlastRadiusM + GetAircraftBroadphaseRadius(other.type)) continue;
                    if (!world.HasTerrainLineOfSight(impactWorld + bestCompHit.worldNormal * 0.5f, other.position)) continue;

                    std::array<ComponentCollisionBox, 7> boxes{};
                    int nBoxes = GetAircraftCollisionBoxes(other, boxes);
                    for (int b = 0; b < nBoxes; ++b) {
                        Vec3 compWorld = other.position + other.orientation.Rotate(boxes[b].localCenter);
                        float d = (compWorld - impactWorld).Length();
                        if (d < kRocketBlastRadiusM) {
                            float falloff = SmoothStep(kRocketBlastRadiusM, 0.0f, d);
                            float blastDmg = kRocketBlastCenterDamage * falloff;
                            ApplyComponentDamage(other, boxes[b].component, blastDmg, boxes[b].localCenter, {0.0f, 1.0f, 0.0f}, true, world);
                        }
                    }
                    if ((other.position - playerPos).Length() < 80.0f) {
                        m_telemetry.cameraShakeImpulse = std::max(m_telemetry.cameraShakeImpulse, 0.35f);
                    }
                }
            }

            p.active = false;
        } else if (earliestEnvT <= 1.0f) {
            // Hit scenery, terrain, or sea surface!
            bool isWaterImpact = (surfT < scenT) && hitWater;
            Vec3 impactWorld = (scenT < surfT) ? scenHit.worldPoint : surfHitPos;
            Vec3 impactNorm = (scenT < surfT) ? scenHit.worldNormal : surfHitNormal;

            if (p.kind == ProjectileKind::Bullet) {
                if (isWaterImpact) {
                    // Small splash at exact ocean impact point!
                    Particle& sp = AllocateParticle(ParticleKind::WaterSpray);
                    sp.position = {impactWorld.x, 0.05f, impactWorld.z};
                    sp.prevPosition = sp.position;
                    sp.velocity = {m_rng.Signed() * 1.2f, m_rng.Range(4.5f, 8.5f), m_rng.Signed() * 1.2f};
                    sp.color = {0.90f, 0.95f, 1.0f, 0.78f};
                    sp.sizeStart = 0.25f;
                    sp.sizeEnd = 1.45f;
                    sp.lifetimeSec = 0.75f;

                    Particle& ring = AllocateParticle(ParticleKind::WaterFoamRing);
                    ring.position = {impactWorld.x, 0.06f, impactWorld.z};
                    ring.prevPosition = ring.position;
                    ring.color = {0.92f, 0.97f, 1.0f, 0.65f};
                    ring.sizeStart = 0.35f;
                    ring.sizeEnd = 2.6f;
                    ring.lifetimeSec = 1.1f;
                } else {
                    // Ground/scenery bullet dust puff
                    Particle& dust = AllocateParticle(ParticleKind::DustPlume);
                    dust.position = impactWorld + impactNorm * 0.1f;
                    dust.prevPosition = dust.position;
                    dust.velocity = impactNorm * m_rng.Range(2.0f, 5.0f) + m_rng.UnitVector() * 1.5f;
                    dust.color = {0.52f, 0.46f, 0.38f, 0.65f};
                    dust.sizeStart = 0.25f;
                    dust.sizeEnd = 1.35f;
                    dust.lifetimeSec = 0.85f;
                }
            } else {
                // Rocket detonation on terrain/water/scenery + blast check (blocked by terrain!)
                if (isWaterImpact) {
                    SpawnWaterImpactEffects(impactWorld, 0.75f);
                } else {
                    SpawnMajorExplosion(impactWorld + impactNorm * 0.4f, {0.0f, 0.0f, 0.0f}, 0.75f);
                    SpawnLandImpactEffects(impactWorld, impactNorm, 0.55f);
                }

                Vec3 blastOrigin = impactWorld + impactNorm * 0.8f;
                bool creditedEnemyHit = false;
                for (auto& other : aircraft) {
                    if (!other.active) continue;
                    if ((other.position - blastOrigin).Length() > kRocketBlastRadiusM + GetAircraftBroadphaseRadius(other.type)) continue;
                    // Do NOT let explosions pass through terrain!
                    if (!world.HasTerrainLineOfSight(blastOrigin, other.position)) continue;

                    std::array<ComponentCollisionBox, 7> boxes{};
                    int nBoxes = GetAircraftCollisionBoxes(other, boxes);
                    for (int b = 0; b < nBoxes; ++b) {
                        Vec3 compWorld = other.position + other.orientation.Rotate(boxes[b].localCenter);
                        float d = (compWorld - blastOrigin).Length();
                        if (d < kRocketBlastRadiusM && world.HasTerrainLineOfSight(blastOrigin, compWorld)) {
                            float falloff = SmoothStep(kRocketBlastRadiusM, 0.0f, d);
                            ApplyComponentDamage(other, boxes[b].component, kRocketBlastCenterDamage * falloff, boxes[b].localCenter, {0.0f, 1.0f, 0.0f}, true, world);
                            if (p.ownerIsPlayer && !other.isPlayer) creditedEnemyHit = true;
                        }
                    }
                }
                if (creditedEnemyHit) {
                    m_telemetry.playerRocketsHitEnemy++;
                    m_telemetry.hitConfirmTimerSec = 0.32f;
                }
            }
            p.active = false;
        }
    }

    // 3. Step Detached Debris Pieces (differentiating flat fluttering panels/wings vs heavy engine blocks!)
    for (auto& d : m_debris) {
        if (!d.active) continue;
        d.prevPosition = d.position;
        d.prevOrientation = d.orientation;
        d.ageSec += dt;
        if (d.ageSec >= d.maxLifetimeSec) {
            d.active = false;
            continue;
        }

        if (d.inWater) {
            // Heavy parts sink beneath foam
            d.velocity.x *= std::exp(-3.0f * dt);
            d.velocity.z *= std::exp(-3.0f * dt);
            d.velocity.y = Lerp(d.velocity.y, -2.2f, Saturate(2.0f * dt));
            d.angularVelocity *= std::exp(-2.5f * dt);
            d.position += d.velocity * dt;
            d.orientation = d.orientation.IntegrateBodyAngularVelocity(d.angularVelocity, dt);
            continue;
        }
        if (d.settledOnGround) {
            continue;
        }

        Vec3 vRel = d.velocity - windWorld;
        float spd = vRel.Length();

        bool isHeavyBlock = (d.kind == DebrisKind::EngineBlock);
        bool isFlatFlutter = (d.kind == DebrisKind::DetachedLeftWing ||
                              d.kind == DebrisKind::DetachedRightWing ||
                              d.kind == DebrisKind::CowlingPanel ||
                              d.kind == DebrisKind::MetalShard);

        float dragCoeff = isHeavyBlock ? 0.0012f : (isFlatFlutter ? 0.0085f : 0.0045f);
        Vec3 aeroAccel = -vRel * (dragCoeff * spd);

        if (isFlatFlutter && spd > 2.0f) {
            // Tumbling flat-plate flutter lift oscillation perpendicular to fall
            Vec3 plateNormal = d.orientation.Up();
            float ndotv = plateNormal.Dot(vRel / spd);
            aeroAccel += plateNormal * (-ndotv * spd * spd * 0.011f);
        }

        d.velocity += (Vec3{0.0f, -kGravity, 0.0f} + aeroAccel) * dt;
        d.position += d.velocity * dt;
        d.angularVelocity *= std::exp((isHeavyBlock ? -0.25f : -0.45f) * dt);
        d.orientation = d.orientation.IntegrateBodyAngularVelocity(d.angularVelocity, dt);

        // Smoke trail on burning engine blocks & major wing sections
        if ((d.kind == DebrisKind::EngineBlock || d.kind == DebrisKind::DetachedLeftWing || d.kind == DebrisKind::DetachedRightWing) && d.ageSec < 10.0f) {
            d.smokeEmitAccum += dt * 18.0f;
            if (d.smokeEmitAccum >= 1.0f) {
                d.smokeEmitAccum -= 1.0f;
                Particle& smk = AllocateParticle(ParticleKind::SmokeDark);
                smk.position = d.position;
                smk.prevPosition = d.position;
                smk.velocity = windWorld + Vec3{0.0f, 1.0f, 0.0f} + m_rng.UnitVector() * 0.8f;
                smk.color = {0.18f, 0.18f, 0.18f, 0.68f};
                smk.sizeStart = 0.65f;
                smk.sizeEnd = 4.5f;
                smk.lifetimeSec = 4.2f;
            }
        }

        // Surface impact check
        float terrH = world.GetTerrainHeightWorld(d.position.x, d.position.z);
        float surfH = std::max(0.0f, terrH);
        if (d.position.y <= surfH + 0.18f) {
            if (terrH <= 0.0f) {
                d.inWater = true;
                if (d.kind != DebrisKind::MetalShard) {
                    SpawnWaterImpactEffects(d.position, isHeavyBlock ? 0.65f : 0.48f);
                }
            } else {
                d.position.y = surfH + 0.18f;
                if (d.velocity.Length() > 14.0f && d.kind != DebrisKind::MetalShard) {
                    SpawnLandImpactEffects(d.position, world.GetTerrainNormalWorld(d.position.x, d.position.z), 0.42f);
                }
                d.velocity = {0.0f, 0.0f, 0.0f};
                d.angularVelocity = {0.0f, 0.0f, 0.0f};
                d.settledOnGround = true;
            }
        }
    }

    // 4. Step World-Space Particles & Flash Lights
    for (auto& pt : m_particles) {
        if (!pt.active) continue;
        pt.prevPosition = pt.position;
        pt.ageSec += dt;
        if (pt.ageSec >= pt.lifetimeSec) {
            pt.active = false;
            continue;
        }

        switch (pt.kind) {
            case ParticleKind::SmokeGray:
            case ParticleKind::SmokeDark:
            case ParticleKind::RocketSmoke: {
                // World-space drift toward windVelocityWorld + buoyant rise & drag
                Vec3 toWind = windWorld - Vec3{pt.velocity.x, 0.0f, pt.velocity.z};
                pt.velocity.x += toWind.x * 1.4f * dt;
                pt.velocity.z += toWind.z * 1.4f * dt;
                pt.velocity.y = Lerp(pt.velocity.y, 1.1f, Saturate(1.2f * dt));
                pt.position += pt.velocity * dt;
                pt.rotationRad += pt.angularVel * dt;
                break;
            }
            case ParticleKind::FireFlash:
                pt.velocity *= std::exp(-2.8f * dt);
                pt.position += pt.velocity * dt;
                pt.rotationRad += pt.angularVel * dt;
                break;
            case ParticleKind::Spark:
            case ParticleKind::BrassCasing:
                pt.velocity.y -= kGravity * dt;
                pt.velocity *= std::exp(-0.8f * dt);
                pt.position += pt.velocity * dt;
                pt.rotationRad += pt.angularVel * dt;
                break;
            case ParticleKind::WaterSpray:
            case ParticleKind::DustPlume:
                pt.velocity.y -= kGravity * 0.85f * dt;
                pt.velocity.x = Lerp(pt.velocity.x, windWorld.x, Saturate(0.8f * dt));
                pt.velocity.z = Lerp(pt.velocity.z, windWorld.z, Saturate(0.8f * dt));
                pt.position += pt.velocity * dt;
                if (pt.position.y < 0.05f && pt.kind == ParticleKind::WaterSpray) {
                    pt.position.y = 0.05f;
                    pt.velocity.y = 0.0f;
                }
                break;
            case ParticleKind::WaterFoamRing:
            case ParticleKind::GroundScorch:
                // Anchored on surface
                break;
        }
    }

    for (auto& fl : m_flashLights) {
        if (!fl.active) continue;
        fl.ageSec += dt;
        if (fl.ageSec >= fl.lifetimeSec) {
            fl.active = false;
        }
    }
}

int CombatSystem::CountLiveProjectiles() const {
    int c = 0;
    for (const auto& p : m_projectiles) if (p.active) ++c;
    return c;
}

int CombatSystem::CountActiveDebris() const {
    int c = 0;
    for (const auto& d : m_debris) if (d.active) ++c;
    return c;
}

int CombatSystem::CountActiveParticles() const {
    int c = 0;
    for (const auto& p : m_particles) if (p.active) ++c;
    return c;
}

} // namespace bw
