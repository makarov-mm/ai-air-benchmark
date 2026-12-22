#include "Combat.h"
#include <cmath>
#include <algorithm>

namespace bw {

CombatSystem::CombatSystem() {
    m_bullets.resize(kMaxBullets);
    m_rockets.resize(kMaxRockets);
    m_debris.resize(kMaxDebris);
    m_particles.resize(kMaxParticles);
    m_flashes.resize(kMaxFlashLights);
    m_scorches.resize(kMaxGroundScorches);
    m_ripples.resize(kMaxWaterRipples);
    Reset(kDefaultSeed);
}

void CombatSystem::Reset(uint64_t seed) {
    m_rng = Rng64(seed ^ 0x51A7F3E2ULL);
    for (auto& b : m_bullets) b.active = false;
    for (auto& r : m_rockets) r.active = false;
    for (auto& d : m_debris) { d.active = false; d.decals.clear(); }
    for (auto& p : m_particles) p.active = false;
    for (auto& f : m_flashes) f.active = false;
    for (auto& s : m_scorches) s.active = false;
    for (auto& w : m_ripples) w.active = false;
    m_bulletCursor = 0;
    m_debrisCursor = 0;
    m_particleCursor = 0;
    m_flashCursor = 0;
    m_scorchCursor = 0;
    m_rippleCursor = 0;
    m_stats = CombatStats{};
    m_engineSmokeAccum.fill(0.0f);
}

Particle& CombatSystem::AllocParticle(int /*priority*/, const Vec3& /*pos*/, const Vec3& camPos) {
    // First look for an inactive slot
    for (size_t n = 0; n < 32; ++n) {
        size_t idx = (m_particleCursor + n) % m_particles.size();
        if (!m_particles[idx].active) {
            m_particleCursor = (idx + 1) % m_particles.size();
            return m_particles[idx];
        }
    }
    // Otherwise evict lowest priority / oldest / farthest particle without erasing fresh nearby explosions
    size_t bestIdx = m_particleCursor;
    float bestScore = 1e30f;
    for (size_t n = 0; n < 48; ++n) {
        size_t idx = (m_particleCursor + n) % m_particles.size();
        const auto& p = m_particles[idx];
        float lifeLeft = 1.0f - Saturate(p.age / std::max(0.05f, p.maxAge));
        float dist = Distance(p.pos, camPos);
        float keepScore = static_cast<float>(p.priority) * 500.0f + lifeLeft * 200.0f - dist * 0.05f;
        if (keepScore < bestScore) {
            bestScore = keepScore;
            bestIdx = idx;
        }
    }
    m_particleCursor = (bestIdx + 1) % m_particles.size();
    return m_particles[bestIdx];
}

DebrisPiece& CombatSystem::AllocDebris() {
    for (size_t n = 0; n < m_debris.size(); ++n) {
        size_t idx = (m_debrisCursor + n) % m_debris.size();
        if (!m_debris[idx].active) {
            m_debrisCursor = (idx + 1) % m_debris.size();
            return m_debris[idx];
        }
    }
    // Evict spent casings or oldest shard before major wings/engines
    size_t bestIdx = m_debrisCursor;
    float bestPriority = 1e9f;
    for (size_t n = 0; n < m_debris.size(); ++n) {
        const auto& d = m_debris[n];
        float prio = (d.shape == DebrisShape::SpentCasing) ? 0.0f :
                     (d.shape == DebrisShape::MetalShard) ? 10.0f : 100.0f;
        prio -= d.age;
        if (prio < bestPriority) {
            bestPriority = prio;
            bestIdx = n;
        }
    }
    m_debrisCursor = (bestIdx + 1) % m_debris.size();
    return m_debris[bestIdx];
}

void CombatSystem::ProcessAircraftWeapons(Aircraft& ac, float dt) {
    (void)dt;
    if (!ac.active || !ac.alive) return;
    const AircraftSpec& s = ac.Spec();

    // 1. Wing Guns (converging at 300 m ahead, 12 rps/gun, 820 m/s relative, tracer every 5th round)
    if (ac.controls.fireGuns && s.gunCount > 0) {
        Vec3 convergeWorld = ac.LocalToWorld({0.0f, 0.0f, -kGunConvergenceDist});
        float period = 1.0f / s.gunRatePerSec;

        for (int g = 0; g < s.gunCount; ++g) {
            // Do not fire guns on a detached outer wing
            if (s.gunMuzzlePos[g].x < -2.6f && ac.leftWingDetached) continue;
            if (s.gunMuzzlePos[g].x >  2.6f && ac.rightWingDetached) continue;

            if (ac.gunAmmo[g] > 0 && ac.gunCooldown[g] <= 0.0f) {
                ac.gunAmmo[g]--;
                // Slight stagger between barrels on first shot for crisp alternating tracers
                ac.gunCooldown[g] = period + ((ac.shotsFiredCounter < static_cast<uint32_t>(s.gunCount)) ? (g * 0.015f) : 0.0f);
                ac.shotsFiredCounter++;
                ac.muzzleFlashTimer[g] = 0.045f;

                Vec3 muzzleWorld = ac.LocalToWorld(s.gunMuzzlePos[g]);
                Vec3 aimDir = NormalizeOr(convergeWorld - muzzleWorld, ac.rot.Forward());

                // Modest realistic dispersion (~2.4 mrad)
                Vec3 spreadRight = ac.rot.Right() * m_rng.Range(-0.0024f, 0.0024f);
                Vec3 spreadUp    = ac.rot.Up()    * m_rng.Range(-0.0024f, 0.0024f);
                Vec3 dir = Normalize(aimDir + spreadRight + spreadUp);

                // Allocate bullet in bounded ring buffer
                BulletProjectile& b = m_bullets[m_bulletCursor];
                m_bulletCursor = (m_bulletCursor + 1) % m_bullets.size();
                b.active = true;
                b.ownerId = ac.id;
                b.ownerIsPlayer = ac.isPlayer;
                b.isTracer = (ac.shotsFiredCounter % 5u == 1u);
                b.pos = muzzleWorld;
                b.prevPos = muzzleWorld;
                b.vel = ac.vel + dir * kGunMuzzleSpeed;
                b.age = 0.0f;
                b.maxAge = 3.2f;

                if (ac.isPlayer) {
                    m_stats.playerGunShotsFired++;
                    m_stats.cameraTraumaImpulse = std::max(m_stats.cameraTraumaImpulse, 0.055f);
                }

                // Emit visible spent brass casing occasionally from underwing ejection port
                if ((ac.shotsFiredCounter % 6u) == 0u) {
                    DebrisPiece& c = AllocDebris();
                    c.active = true;
                    c.sourceType = ac.type;
                    c.shape = DebrisShape::SpentCasing;
                    Vec3 portLocal = s.gunMuzzlePos[g] + Vec3{0.0f, -0.18f, 0.45f};
                    c.pos = ac.LocalToWorld(portLocal);
                    c.prevPos = c.pos;
                    c.rot = ac.rot;
                    c.prevRot = ac.rot;
                    c.vel = ac.vel + ac.rot.Rotate({m_rng.Range(-1.5f, 1.5f), -3.5f, 2.0f});
                    c.omega = {m_rng.Range(-18.0f, 18.0f), m_rng.Range(-18.0f, 18.0f), m_rng.Range(-18.0f, 18.0f)};
                    c.scale = {0.06f, 0.06f, 0.18f};
                    c.dragCoeff = 0.3f;
                    c.flutterStrength = 0.0f;
                    c.age = 0.0f;
                    c.maxAge = 1.4f;
                    c.onFire = false;
                    c.smoking = false;
                    c.hitSurface = false;
                    c.sinking = false;
                    c.decals.clear();
                }
            }
        }
    }

    // 2. Unguided Rockets (1 per R press, alternating outer rails inward, 0.35 s minimum interval)
    if (ac.controls.fireRocket && s.rocketCount > 0 && ac.rocketsRemaining > 0 && ac.rocketCooldown <= 0.0f) {
        int railIdx = -1;
        for (int i = 0; i < s.rocketCount; ++i) {
            if (!ac.rocketLoaded[i]) continue;
            // Skip rockets on detached wing
            if (s.rocketRailPos[i].x < -2.6f && ac.leftWingDetached) continue;
            if (s.rocketRailPos[i].x >  2.6f && ac.rightWingDetached) continue;
            railIdx = i;
            break;
        }
        if (railIdx >= 0) {
            ac.rocketLoaded[railIdx] = false;
            ac.rocketsRemaining--;
            ac.rocketCooldown = kRocketMinInterval;

            // Find free rocket slot
            RocketProjectile* slot = nullptr;
            for (auto& r : m_rockets) {
                if (!r.active) { slot = &r; break; }
            }
            if (!slot) slot = &m_rockets[0];

            Vec3 launchPos = ac.LocalToWorld(s.rocketRailPos[railIdx]);
            Vec3 railDir = ac.rot.Forward();

            slot->active = true;
            slot->ownerId = ac.id;
            slot->ownerIsPlayer = ac.isPlayer;
            slot->pos = launchPos;
            slot->prevPos = launchPos;
            slot->vel = ac.vel + railDir * 12.0f; // Initial rail kick + aircraft velocity
            slot->railDir = railDir;
            slot->age = 0.0f;
            slot->smokeAccum = 0.0f;

            if (ac.isPlayer) {
                m_stats.playerRocketsFired++;
                m_stats.cameraTraumaImpulse = std::max(m_stats.cameraTraumaImpulse, 0.16f);
            }
        }
    }
    // Consume edge-triggered rocket command
    ac.controls.fireRocket = false;
}

void CombatSystem::SpawnDetachedPart(Aircraft& ac, DebrisShape shape, const Vec3& localOrigin,
                                     const Vec3& extraVel, float drag, float flutter,
                                     bool smoking, bool onFire, DamageComponent decalSource) {
    DebrisPiece& d = AllocDebris();
    d.active = true;
    d.sourceType = ac.type;
    d.shape = shape;
    d.pos = ac.LocalToWorld(localOrigin);
    d.prevPos = d.pos;
    d.rot = ac.rot;
    d.prevRot = ac.rot;
    // Exact attachment-point velocity (v_body + omega x r) + bounded separation impulse
    d.vel = ac.VelocityAtLocalPoint(localOrigin) + extraVel;
    d.omega = {
        m_rng.Range(-3.2f, 3.2f),
        m_rng.Range(-2.8f, 2.8f),
        m_rng.Range(-4.5f, 4.5f)
    };
    d.scale = {1.0f, 1.0f, 1.0f};
    d.dragCoeff = drag;
    d.flutterStrength = flutter;
    d.age = 0.0f;
    d.maxAge = 35.0f;
    d.onFire = onFire;
    d.smoking = smoking;
    d.hitSurface = false;
    d.sinking = false;
    d.smokeAccum = 0.0f;
    d.decals.clear();

    // Transfer persistent bullet/scorch decals from detached aircraft section to debris piece!
    auto it = ac.decals.begin();
    while (it != ac.decals.end()) {
        if (it->attachedTo == decalSource) {
            SurfaceDecal moved = *it;
            moved.localPos -= localOrigin;
            d.decals.push_back(moved);
            it = ac.decals.erase(it);
        } else {
            ++it;
        }
    }
}

void CombatSystem::TriggerCatastrophicBreakup(Aircraft& ac, const Vec3& impulseDir) {
    if (ac.brokeUp) return;
    ac.brokeUp = true;
    ac.alive = false;

    const AircraftSpec& s = ac.Spec();
    Vec3 up = ac.rot.Up();
    Vec3 right = ac.rot.Right();
    Vec3 fwd = ac.rot.Forward();

    // Major staged explosion at breakup center
    SpawnMajorExplosion(ac.pos, (ac.type == AircraftType::Manta) ? 1.55f : 1.15f, false);

    // Spawn 3-8 recognizable major detached sections without duplicating already-detached parts!
    if (!ac.leftWingDetached) {
        ac.leftWingDetached = true;
        Vec3 sep = -right * m_rng.Range(8.0f, 15.0f) + up * m_rng.Range(3.0f, 9.0f) + impulseDir * 5.0f;
        SpawnDetachedPart(ac, DebrisShape::LeftWingOuter, {-s.wingspan * 0.25f, 0.0f, -0.3f},
                          sep, 0.85f, 1.8f, true, false, DamageComponent::LeftWing);
    }
    if (!ac.rightWingDetached) {
        ac.rightWingDetached = true;
        Vec3 sep = right * m_rng.Range(8.0f, 15.0f) + up * m_rng.Range(2.0f, 8.0f) + impulseDir * 5.0f;
        SpawnDetachedPart(ac, DebrisShape::RightWingOuter, {s.wingspan * 0.25f, 0.0f, -0.3f},
                          sep, 0.85f, 1.8f, true, true, DamageComponent::RightWing);
    }
    if (!ac.tailDetached) {
        ac.tailDetached = true;
        Vec3 sep = -fwd * m_rng.Range(6.0f, 12.0f) + up * m_rng.Range(4.0f, 10.0f);
        SpawnDetachedPart(ac, DebrisShape::TailSection, {0.0f, 0.2f, s.length * 0.38f},
                          sep, 0.72f, 1.4f, true, false, DamageComponent::Tail);
    }

    // Heavy engine block(s) — low drag, no flutter, heavy ballistic tumble with fire & smoke!
    for (int e = 0; e < s.engineCount; ++e) {
        Vec3 sep = fwd * m_rng.Range(6.0f, 14.0f) + right * ((e == 0 ? -1.0f : 1.0f) * m_rng.Range(2.0f, 7.0f)) - up * 3.0f;
        SpawnDetachedPart(ac, DebrisShape::EngineBlock, s.enginePos[e],
                          sep, 0.14f, 0.0f, true, true, (e == 0) ? DamageComponent::Engine0 : DamageComponent::Engine1);
    }

    // Cowling panel + propeller hub part
    SpawnDetachedPart(ac, DebrisShape::CowlingPanel, {0.0f, 0.4f, -s.length * 0.28f},
                      up * m_rng.Range(9.0f, 16.0f) + right * m_rng.Range(-6.0f, 6.0f),
                      1.15f, 2.2f, false, false, DamageComponent::Fuselage);
    SpawnDetachedPart(ac, DebrisShape::PropPart, s.enginePos[0] + Vec3{0, 0, -0.6f},
                      fwd * m_rng.Range(10.0f, 18.0f) + up * 4.0f,
                      0.55f, 0.6f, false, false, DamageComponent::Engine0);

    // 36 lightweight metal shards & glowing fragments
    for (int i = 0; i < 36; ++i) {
        DebrisPiece& sh = AllocDebris();
        sh.active = true;
        sh.sourceType = ac.type;
        sh.shape = DebrisShape::MetalShard;
        Vec3 localOff{
            m_rng.Range(-s.wingspan * 0.28f, s.wingspan * 0.28f),
            m_rng.Range(-0.5f, 0.6f),
            m_rng.Range(-s.length * 0.35f, s.length * 0.35f)
        };
        sh.pos = ac.LocalToWorld(localOff);
        sh.prevPos = sh.pos;
        sh.rot = Quat::FromHeadingPitchBank(m_rng.Range(0, 360), m_rng.Range(-90, 90), m_rng.Range(-180, 180));
        sh.prevRot = sh.rot;
        Vec3 burst{m_rng.Range(-24.0f, 24.0f), m_rng.Range(-12.0f, 22.0f), m_rng.Range(-24.0f, 24.0f)};
        sh.vel = ac.VelocityAtLocalPoint(localOff) + burst;
        sh.omega = {m_rng.Range(-12.0f, 12.0f), m_rng.Range(-12.0f, 12.0f), m_rng.Range(-12.0f, 12.0f)};
        float sc = m_rng.Range(0.28f, 0.95f);
        sh.scale = {sc, sc * 0.22f, sc * m_rng.Range(0.7f, 1.6f)};
        sh.dragCoeff = m_rng.Range(0.7f, 1.5f);
        sh.flutterStrength = m_rng.Range(1.0f, 2.6f);
        sh.age = 0.0f;
        sh.maxAge = m_rng.Range(8.0f, 18.0f);
        sh.onFire = (i < 10);
        sh.smoking = (i < 16);
        sh.hitSurface = false;
        sh.sinking = false;
        sh.smokeAccum = 0.0f;
        sh.decals.clear();
    }

    // Impart tumble to remaining fuselage wreck so the player can watch it fall into the sea/land
    ac.omegaBody += Vec3{m_rng.Range(-2.5f, 2.5f), m_rng.Range(-2.0f, 2.0f), m_rng.Range(-4.5f, 4.5f)};
}

void CombatSystem::TriggerSurfaceImpact(Aircraft& ac, const Vec3& pos, const Vec3& normal, bool water, float energy) {
    bool highEnergy = (energy > 1.8e6f); // > ~33 m/s impact for fighter
    float scale = highEnergy ? ((ac.type == AircraftType::Manta) ? 1.65f : 1.25f) : 0.55f;
    if (water) {
        SpawnWaterSplash(pos, scale * 1.35f);
        if (highEnergy && !ac.brokeUp) {
            SpawnMajorExplosion(pos + Vec3{0.0f, 3.0f, 0.0f}, scale * 0.85f, true);
        }
        ac.active = false; // Wreck sinks under water after visible spray column
    } else {
        SpawnLandImpactEffects(pos, normal, scale);
        if (highEnergy) {
            SpawnMajorExplosion(pos + Vec3{0.0f, 2.5f, 0.0f}, scale, false);
        }
    }
    if (!ac.brokeUp && highEnergy) {
        TriggerCatastrophicBreakup(ac, normal);
    }
}

bool CombatSystem::ApplyComponentDamage(Aircraft& victim, DamageComponent comp, float damage,
                                        const Vec3& hitWorldPos, const Vec3& hitWorldNormal,
                                        bool isBlastOrFire, int attackerId, bool attackerIsPlayer,
                                        bool wasRocket, std::vector<HitCallbackInfo>& outHits) {
    if (!victim.active || damage <= 0.0f) return false;

    int ci = static_cast<int>(comp);
    if (ci < 0 || ci >= static_cast<int>(DamageComponent::Count)) return false;

    // If component is a wing/tail already detached, redirect minimal glancing damage? No: detached collision volume is removed!
    bool wasAlive = victim.alive;

    victim.integrity[ci] = std::max(0.0f, victim.integrity[ci] - damage);
    victim.totalDamageTaken += damage;
    victim.recentHitFlash = 1.0f;
    victim.underFireTimer = 4.5f;

    // Attach persistent local surface decal (bullet hole/chipped paint or blast scorch)
    Vec3 localP = victim.WorldToLocal(hitWorldPos);
    Vec3 localN = NormalizeOr(victim.rot.InvRotate(hitWorldNormal), {0.0f, 1.0f, 0.0f});
    victim.AddDecal(localP, localN, isBlastOrFire ? m_rng.Range(0.55f, 1.05f) : m_rng.Range(0.16f, 0.30f),
                    isBlastOrFire ? 1.0f : 0.18f, comp);

    // Impact flash + directional sparks + tiny chipped fragment spray
    {
        Particle& fl = AllocParticle(3, hitWorldPos, hitWorldPos);
        fl.active = true;
        fl.kind = ParticleKind::FlameCore;
        fl.pos = hitWorldPos;
        fl.vel = victim.vel * 0.4f;
        fl.colorStart = {1.0f, 0.92f, 0.55f, 1.0f};
        fl.colorEnd   = {1.0f, 0.45f, 0.10f, 0.0f};
        fl.sizeStart = isBlastOrFire ? 2.4f : 0.9f;
        fl.sizeEnd   = isBlastOrFire ? 5.5f : 2.0f;
        fl.age = 0.0f;
        fl.maxAge = isBlastOrFire ? 0.16f : 0.09f;
        fl.drag = 2.0f;
        fl.emissive = 6.0f;
        fl.priority = 3;

        int sparkCount = isBlastOrFire ? 12 : 6;
        for (int i = 0; i < sparkCount; ++i) {
            Particle& sp = AllocParticle(2, hitWorldPos, hitWorldPos);
            sp.active = true;
            sp.kind = ParticleKind::Spark;
            sp.pos = hitWorldPos;
            Vec3 spray = hitWorldNormal * m_rng.Range(6.0f, 22.0f) +
                         Vec3{m_rng.Range(-12, 12), m_rng.Range(-10, 14), m_rng.Range(-12, 12)};
            sp.vel = victim.vel * 0.55f + spray;
            sp.colorStart = {1.0f, 0.85f, 0.35f, 1.0f};
            sp.colorEnd   = {0.9f, 0.25f, 0.05f, 0.0f};
            sp.sizeStart = 0.22f;
            sp.sizeEnd   = 0.05f;
            sp.age = 0.0f;
            sp.maxAge = m_rng.Range(0.22f, 0.55f);
            sp.drag = 1.6f;
            sp.gravityScale = 1.0f;
            sp.emissive = 4.5f;
            sp.priority = 2;
        }
        // Small knocked-off skin panel fragment on heavier hits
        if (!isBlastOrFire && m_rng.NextFloat01() < 0.24f) {
            DebrisPiece& sh = AllocDebris();
            sh.active = true;
            sh.sourceType = victim.type;
            sh.shape = DebrisShape::MetalShard;
            sh.pos = hitWorldPos;
            sh.prevPos = hitWorldPos;
            sh.rot = victim.rot;
            sh.prevRot = victim.rot;
            sh.vel = victim.vel * 0.7f + hitWorldNormal * m_rng.Range(4.0f, 11.0f) + Vec3{m_rng.Range(-4, 4), m_rng.Range(-2, 6), m_rng.Range(-4, 4)};
            sh.omega = {m_rng.Range(-14, 14), m_rng.Range(-14, 14), m_rng.Range(-14, 14)};
            sh.scale = {0.55f, 0.08f, 0.45f};
            sh.dragCoeff = 1.1f;
            sh.flutterStrength = 2.0f;
            sh.age = 0.0f;
            sh.maxAge = 7.0f;
            sh.onFire = false;
            sh.smoking = false;
            sh.hitSurface = false;
            sh.sinking = false;
            sh.decals.clear();
        }
    }

    // Structural failure checks!
    const AircraftSpec& s = victim.Spec();
    bool structuralKill = false;

    if (comp == DamageComponent::LeftWing && victim.integrity[ci] <= 0.0f && !victim.leftWingDetached) {
        victim.leftWingDetached = true;
        Vec3 sep = -victim.rot.Right() * 11.0f + victim.rot.Up() * 5.0f;
        SpawnDetachedPart(victim, DebrisShape::LeftWingOuter, {-s.wingspan * 0.25f, 0.0f, -0.3f},
                          sep, 0.85f, 1.9f, true, true, DamageComponent::LeftWing);
        SpawnMajorExplosion(victim.LocalToWorld({-s.wingspan * 0.24f, 0.0f, -0.3f}), 0.65f, false);
        // Immediate roll impulse from violent wing separation
        victim.omegaBody.z -= 2.4f;
        victim.alive = false;
        structuralKill = true;
    } else if (comp == DamageComponent::RightWing && victim.integrity[ci] <= 0.0f && !victim.rightWingDetached) {
        victim.rightWingDetached = true;
        Vec3 sep = victim.rot.Right() * 11.0f + victim.rot.Up() * 5.0f;
        SpawnDetachedPart(victim, DebrisShape::RightWingOuter, {s.wingspan * 0.25f, 0.0f, -0.3f},
                          sep, 0.85f, 1.9f, true, true, DamageComponent::RightWing);
        SpawnMajorExplosion(victim.LocalToWorld({s.wingspan * 0.24f, 0.0f, -0.3f}), 0.65f, false);
        victim.omegaBody.z += 2.4f;
        victim.alive = false;
        structuralKill = true;
    } else if (comp == DamageComponent::Tail && victim.integrity[ci] <= 0.0f && !victim.tailDetached) {
        victim.tailDetached = true;
        Vec3 sep = -victim.rot.Forward() * 9.0f + victim.rot.Up() * 6.0f;
        SpawnDetachedPart(victim, DebrisShape::TailSection, {0.0f, 0.2f, s.length * 0.38f},
                          sep, 0.72f, 1.5f, true, false, DamageComponent::Tail);
        SpawnMajorExplosion(victim.LocalToWorld({0.0f, 0.2f, s.length * 0.38f}), 0.55f, false);
        victim.omegaBody.x -= 1.8f;
        victim.alive = false;
        structuralKill = true;
    } else if (comp == DamageComponent::Fuselage && victim.integrity[ci] <= 0.0f) {
        victim.alive = false;
        structuralKill = true;
        TriggerCatastrophicBreakup(victim, hitWorldNormal);
    }
    // Note: Engine at 0 does NOT instantly destroy aircraft! Single-engine can glide; Manta flies on 1 engine!

    bool causedKill = wasAlive && (!victim.alive || structuralKill);

    if (attackerIsPlayer && !victim.isPlayer) {
        m_stats.playerHitMarkerTimer = causedKill ? 0.42f : 0.18f;
        m_stats.playerHitMarkerKill = causedKill;
    }
    if (victim.isPlayer) {
        m_stats.cameraTraumaImpulse = std::max(m_stats.cameraTraumaImpulse, isBlastOrFire ? 0.55f : 0.26f);
    }

    outHits.push_back({victim.id, attackerId, attackerIsPlayer, wasRocket, comp, damage, causedKill, hitWorldPos});
    return causedKill;
}

void CombatSystem::DetonateRocket(const RocketProjectile& r, const Vec3& hitPos, const Vec3& hitNormal,
                                  bool hitWater, int directVictimId, DamageComponent directComp,
                                  const World& world, std::vector<Aircraft>& aircraft,
                                  std::vector<HitCallbackInfo>& outHits) {
    if (hitWater) {
        SpawnWaterSplash(hitPos, 1.15f);
        SpawnMajorExplosion(hitPos + Vec3{0.0f, 2.0f, 0.0f}, 0.8f, true);
    } else {
        SpawnMajorExplosion(hitPos + hitNormal * 0.8f, 1.0f, false);
    }

    // Apply direct hit (110) and smooth distance-based blast damage (up to 45 at center, 14 m radius),
    // once per affected component, blocked by terrain!
    for (auto& ac : aircraft) {
        if (!ac.active) continue;
        // Broad-phase check
        float distCenter = Distance(hitPos, ac.pos);
        if (distCenter > kRocketBlastRadius + ac.Spec().boundingRadius) continue;

        bool componentHit[static_cast<int>(DamageComponent::Count)] = {};

        // 1. Direct hit to the struck component
        if (ac.id == directVictimId) {
            int ci = static_cast<int>(directComp);
            componentHit[ci] = true;
            ApplyComponentDamage(ac, directComp, kRocketDirectDamage, hitPos, hitNormal,
                                 true, r.ownerId, r.ownerIsPlayer, true, outHits);
            if (r.ownerIsPlayer && !ac.isPlayer) {
                m_stats.playerRocketHits++;
            }
        }

        // 2. Blast damage once per component within 14 m, occluded by terrain
        const AircraftSpec& s = ac.Spec();
        for (const auto& col : s.colliders) {
            if (col.requiresOuterWing) {
                if (col.component == DamageComponent::LeftWing && ac.leftWingDetached) continue;
                if (col.component == DamageComponent::RightWing && ac.rightWingDetached) continue;
            }
            if (col.requiresTail && ac.tailDetached) continue;

            int ci = static_cast<int>(col.component);
            if (componentHit[ci]) continue; // Apply blast once per affected component!

            Vec3 compWorld = ac.LocalToWorld(col.obb.center);
            // Distance from explosion to component box surface
            Vec3 localBlast = ac.WorldToLocal(hitPos);
            Vec3 clamped = ClampVec(localBlast, col.obb.center - col.obb.halfExtents, col.obb.center + col.obb.halfExtents);
            float d = Distance(localBlast, clamped);
            if (d >= kRocketBlastRadius) continue;

            // Do not let explosions pass through terrain
            if (!world.HasTerrainLineOfSight(hitPos + hitNormal * 0.3f, compWorld)) continue;

            float falloff = 1.0f - (d / kRocketBlastRadius);
            float blastDmg = kRocketBlastDamage * falloff * falloff;
            if (blastDmg > 0.5f) {
                componentHit[ci] = true;
                Vec3 dirN = NormalizeOr(compWorld - hitPos, {0.0f, 1.0f, 0.0f});
                ApplyComponentDamage(ac, col.component, blastDmg, compWorld, dirN,
                                     true, r.ownerId, r.ownerIsPlayer, true, outHits);
                if (r.ownerIsPlayer && !ac.isPlayer && ac.id != directVictimId) {
                    // Splash hit counts as rocket hit once per rocket
                    m_stats.playerRocketHits++;
                    directVictimId = ac.id;
                }
            }
        }
    }
}

void CombatSystem::SpawnMajorExplosion(const Vec3& pos, float scale, bool overWater) {
    // Dynamic short-lived point flash illuminating nearby wings/smoke/terrain
    ExplosionFlash& fl = m_flashes[m_flashCursor];
    m_flashCursor = (m_flashCursor + 1) % m_flashes.size();
    fl.active = true;
    fl.pos = pos;
    fl.color = {1.0f, 0.68f, 0.28f};
    fl.intensity = 14.0f * scale;
    fl.radius = 55.0f * scale;
    fl.age = 0.0f;
    fl.maxAge = 0.36f;

    // 1. Very brief brilliant incandescent core
    for (int i = 0; i < 4; ++i) {
        Particle& p = AllocParticle(5, pos, pos);
        p.active = true;
        p.kind = ParticleKind::FlameCore;
        p.pos = pos + Vec3{m_rng.Range(-1.2f, 1.2f), m_rng.Range(-1.2f, 1.2f), m_rng.Range(-1.2f, 1.2f)} * scale;
        p.vel = Vec3{m_rng.Range(-6, 6), m_rng.Range(-4, 8), m_rng.Range(-6, 6)} * scale;
        p.colorStart = {1.0f, 0.96f, 0.80f, 1.0f};
        p.colorEnd   = {1.0f, 0.55f, 0.14f, 0.0f};
        p.sizeStart = 2.6f * scale;
        p.sizeEnd   = 9.5f * scale;
        p.age = 0.0f;
        p.maxAge = m_rng.Range(0.14f, 0.24f);
        p.drag = 2.2f;
        p.gravityScale = 0.0f;
        p.windInfluence = 0.2f;
        p.rotation = m_rng.Range(0.0f, kTwoPi);
        p.rotSpeed = m_rng.Range(-2.0f, 2.0f);
        p.emissive = 9.0f;
        p.priority = 5;
    }

    // 2. Expanding turbulent orange flame puffs
    for (int i = 0; i < 16; ++i) {
        Particle& p = AllocParticle(4, pos, pos);
        p.active = true;
        p.kind = ParticleKind::FlameOrange;
        Vec3 dir = NormalizeOr({m_rng.Range(-1, 1), m_rng.Range(-0.6f, 1.1f), m_rng.Range(-1, 1)}, {0, 1, 0});
        p.pos = pos + dir * m_rng.Range(0.5f, 3.0f) * scale;
        p.vel = dir * m_rng.Range(8.0f, 26.0f) * scale + Vec3{0.0f, 4.0f * scale, 0.0f};
        p.colorStart = {1.0f, 0.62f, 0.14f, 0.95f};
        p.colorEnd   = {0.35f, 0.10f, 0.04f, 0.0f};
        p.sizeStart = m_rng.Range(2.2f, 4.2f) * scale;
        p.sizeEnd   = m_rng.Range(10.0f, 18.0f) * scale;
        p.age = 0.0f;
        p.maxAge = m_rng.Range(0.45f, 0.95f);
        p.drag = 2.5f;
        p.gravityScale = -0.35f; // Buoyant rise
        p.windInfluence = 0.7f;
        p.rotation = m_rng.Range(0.0f, kTwoPi);
        p.rotSpeed = m_rng.Range(-1.8f, 1.8f);
        p.emissive = 4.2f;
        p.priority = 4;
    }

    // 3. Darker rolling oil-fire smoke clouds & lingering drifting smoke column
    for (int i = 0; i < 22; ++i) {
        Particle& p = AllocParticle(3, pos, pos);
        p.active = true;
        p.kind = ParticleKind::SmokeDark;
        Vec3 dir = NormalizeOr({m_rng.Range(-1, 1), m_rng.Range(-0.4f, 1.2f), m_rng.Range(-1, 1)}, {0, 1, 0});
        p.pos = pos + dir * m_rng.Range(1.0f, 5.0f) * scale;
        p.vel = dir * m_rng.Range(5.0f, 18.0f) * scale + Vec3{0.0f, m_rng.Range(4.0f, 11.0f) * scale, 0.0f};
        float shade = overWater ? m_rng.Range(0.20f, 0.36f) : m_rng.Range(0.11f, 0.22f);
        p.colorStart = {shade * 1.1f, shade * 1.02f, shade, 0.85f};
        p.colorEnd   = {shade * 1.3f, shade * 1.3f, shade * 1.35f, 0.0f};
        p.sizeStart = m_rng.Range(4.0f, 7.5f) * scale;
        p.sizeEnd   = m_rng.Range(22.0f, 38.0f) * scale;
        p.age = 0.0f;
        p.maxAge = m_rng.Range(3.5f, 7.5f);
        p.drag = 1.15f;
        p.gravityScale = -0.18f;
        p.windInfluence = 1.0f;
        p.rotation = m_rng.Range(0.0f, kTwoPi);
        p.rotSpeed = m_rng.Range(-0.7f, 0.7f);
        p.emissive = 0.0f;
        p.priority = 3;
    }

    // 4. Glowing ember streaks flying outward
    for (int i = 0; i < 24; ++i) {
        Particle& p = AllocParticle(3, pos, pos);
        p.active = true;
        p.kind = ParticleKind::Spark;
        Vec3 dir = NormalizeOr({m_rng.Range(-1, 1), m_rng.Range(-0.3f, 1.1f), m_rng.Range(-1, 1)}, {0, 1, 0});
        p.pos = pos;
        p.vel = dir * m_rng.Range(24.0f, 68.0f) * scale;
        p.colorStart = {1.0f, 0.82f, 0.32f, 1.0f};
        p.colorEnd   = {0.85f, 0.22f, 0.04f, 0.0f};
        p.sizeStart = 0.45f * scale;
        p.sizeEnd   = 0.12f * scale;
        p.age = 0.0f;
        p.maxAge = m_rng.Range(0.6f, 1.6f);
        p.drag = 0.85f;
        p.gravityScale = 1.0f;
        p.windInfluence = 0.3f;
        p.emissive = 5.5f;
        p.priority = 3;
    }
}

void CombatSystem::SpawnWaterSplash(const Vec3& pos, float scale) {
    Vec3 surfPos{pos.x, 0.2f, pos.z};

    // Expanding foam & ripple ring on ocean surface
    WaterRipple& rip = m_ripples[m_rippleCursor];
    m_rippleCursor = (m_rippleCursor + 1) % m_ripples.size();
    rip.active = true;
    rip.pos = surfPos;
    rip.age = 0.0f;
    rip.maxAge = 5.5f + 2.5f * scale;
    rip.startRadius = 2.0f * scale;
    rip.endRadius = 32.0f * scale;

    // Tall vertical column of spray plume
    int count = (scale > 0.6f) ? 28 : 8;
    for (int i = 0; i < count; ++i) {
        Particle& p = AllocParticle(4, surfPos, surfPos);
        p.active = true;
        p.kind = ParticleKind::WaterSpray;
        float spread = (i < count / 2) ? 0.25f : 0.75f;
        float upSpeed = (i < count / 2) ? m_rng.Range(22.0f, 44.0f) * scale : m_rng.Range(8.0f, 20.0f) * scale;
        p.pos = surfPos + Vec3{m_rng.Range(-2.5f, 2.5f), 0.5f, m_rng.Range(-2.5f, 2.5f)} * scale;
        p.vel = Vec3{m_rng.Range(-14.0f, 14.0f) * spread * scale, upSpeed, m_rng.Range(-14.0f, 14.0f) * spread * scale};
        p.colorStart = {0.92f, 0.96f, 0.98f, 0.86f};
        p.colorEnd   = {0.82f, 0.90f, 0.94f, 0.0f};
        p.sizeStart = m_rng.Range(2.2f, 5.2f) * scale;
        p.sizeEnd   = m_rng.Range(10.0f, 22.0f) * scale;
        p.age = 0.0f;
        p.maxAge = m_rng.Range(1.6f, 3.4f) * Clamp(scale, 0.6f, 1.5f);
        p.drag = 0.55f;
        p.gravityScale = 1.35f;
        p.windInfluence = 0.8f;
        p.rotation = m_rng.Range(0.0f, kTwoPi);
        p.rotSpeed = m_rng.Range(-1.0f, 1.0f);
        p.emissive = 0.0f;
        p.priority = 4;
    }
}

void CombatSystem::SpawnLandImpactEffects(const Vec3& pos, const Vec3& normal, float scale) {
    // Persistent dark ground scorch mark with lingering rising smoke
    GroundScorch& sc = m_scorches[m_scorchCursor];
    m_scorchCursor = (m_scorchCursor + 1) % m_scorches.size();
    sc.active = true;
    sc.pos = pos + normal * 0.12f;
    sc.normal = normal;
    sc.radius = 5.5f * scale;
    sc.smokeTimer = 18.0f * Clamp(scale, 0.5f, 1.5f);
    sc.smokeAccum = 0.0f;

    // Dust & dirt ejecta plume
    int count = (scale > 0.7f) ? 24 : 10;
    for (int i = 0; i < count; ++i) {
        Particle& p = AllocParticle(3, pos, pos);
        p.active = true;
        p.kind = ParticleKind::LandDust;
        p.pos = pos + Vec3{m_rng.Range(-3, 3), 0.6f, m_rng.Range(-3, 3)} * scale;
        p.vel = normal * m_rng.Range(8.0f, 26.0f) * scale +
                Vec3{m_rng.Range(-16, 16), m_rng.Range(2, 12), m_rng.Range(-16, 16)} * scale;
        p.colorStart = {0.42f, 0.36f, 0.28f, 0.82f};
        p.colorEnd   = {0.50f, 0.46f, 0.38f, 0.0f};
        p.sizeStart = m_rng.Range(2.5f, 5.0f) * scale;
        p.sizeEnd   = m_rng.Range(14.0f, 26.0f) * scale;
        p.age = 0.0f;
        p.maxAge = m_rng.Range(2.2f, 5.0f);
        p.drag = 1.1f;
        p.gravityScale = 0.45f;
        p.windInfluence = 1.0f;
        p.rotation = m_rng.Range(0.0f, kTwoPi);
        p.rotSpeed = m_rng.Range(-0.9f, 0.9f);
        p.priority = 3;
    }
}

void CombatSystem::SpawnTireSmoke(const Vec3& pos, float intensity) {
    int count = std::clamp(static_cast<int>(intensity * 3.0f), 3, 10);
    for (int i = 0; i < count; ++i) {
        Particle& p = AllocParticle(2, pos, pos);
        p.active = true;
        p.kind = ParticleKind::TireSmoke;
        p.pos = pos + Vec3{m_rng.Range(-0.5f, 0.5f), 0.25f, m_rng.Range(-0.5f, 0.5f)};
        p.vel = Vec3{m_rng.Range(-2.5f, 2.5f), m_rng.Range(0.8f, 2.4f), m_rng.Range(-2.5f, 2.5f)};
        p.colorStart = {0.78f, 0.78f, 0.80f, 0.55f};
        p.colorEnd   = {0.85f, 0.85f, 0.88f, 0.0f};
        p.sizeStart = 0.85f;
        p.sizeEnd   = 3.8f;
        p.age = 0.0f;
        p.maxAge = m_rng.Range(1.0f, 1.9f);
        p.drag = 1.6f;
        p.gravityScale = -0.05f;
        p.windInfluence = 1.0f;
        p.rotation = m_rng.Range(0.0f, kTwoPi);
        p.rotSpeed = m_rng.Range(-0.8f, 0.8f);
        p.priority = 2;
    }
}

void CombatSystem::EmitAircraftDamageSmoke(Aircraft& ac, float dt, const Vec3& camPos) {
    if (!ac.active) return;
    const AircraftSpec& s = ac.Spec();
    size_t slot = static_cast<size_t>(std::clamp(ac.id, 0, static_cast<int>(m_engineSmokeAccum.size() - 1)));
    m_engineSmokeAccum[slot] += dt;

    for (int e = 0; e < s.engineCount; ++e) {
        DamageComponent ec = (e == 0) ? DamageComponent::Engine0 : DamageComponent::Engine1;
        float frac = ac.IntegrityFrac(ec);
        bool deadOrBurning = (!ac.alive) || (frac < 0.60f);
        if (!deadOrBurning) continue;

        float rate = (!ac.alive || frac < 0.25f) ? 32.0f : 12.0f;
        float interval = 1.0f / rate;
        if (m_engineSmokeAccum[slot] < interval) continue;

        // World-space exhaust/engine point — trails remain in world space after emission!
        Vec3 emitPos = ac.LocalToWorld(s.enginePos[e] + Vec3{0.0f, 0.1f, 0.75f});

        Particle& p = AllocParticle(3, emitPos, camPos);
        p.active = true;
        p.kind = ParticleKind::SmokeEngine;
        p.pos = emitPos + Vec3{m_rng.Range(-0.25f, 0.25f), m_rng.Range(-0.25f, 0.25f), m_rng.Range(-0.25f, 0.25f)};
        p.vel = ac.vel * 0.10f + Vec3{m_rng.Range(-1.4f, 1.4f), m_rng.Range(0.5f, 2.2f), m_rng.Range(-1.4f, 1.4f)};

        if (!ac.alive || frac < 0.25f) {
            // Dense dark oily smoke
            p.colorStart = {0.14f, 0.13f, 0.13f, 0.84f};
            p.colorEnd   = {0.26f, 0.26f, 0.28f, 0.0f};
            p.sizeStart = 1.4f;
            p.sizeEnd   = 11.5f;
            p.maxAge = m_rng.Range(3.2f, 5.2f);
        } else {
            // Intermittent gray smoke (< 60%)
            p.colorStart = {0.52f, 0.54f, 0.56f, 0.52f};
            p.colorEnd   = {0.66f, 0.68f, 0.70f, 0.0f};
            p.sizeStart = 1.0f;
            p.sizeEnd   = 7.5f;
            p.maxAge = m_rng.Range(2.2f, 3.6f);
        }
        p.age = 0.0f;
        p.drag = 1.2f;
        p.gravityScale = -0.08f;
        p.windInfluence = 1.0f;
        p.rotation = m_rng.Range(0.0f, kTwoPi);
        p.rotSpeed = m_rng.Range(-0.8f, 0.8f);
        p.emissive = 0.0f;
        p.priority = 3;

        // Occasional engine flame below 25% integrity or when fatally burning
        if ((!ac.alive || frac < 0.25f) && m_rng.NextFloat01() < 0.45f) {
            Particle& fl = AllocParticle(4, emitPos, camPos);
            fl.active = true;
            fl.kind = ParticleKind::FlameOrange;
            fl.pos = emitPos;
            fl.vel = ac.vel * 0.35f + Vec3{m_rng.Range(-1.2f, 1.2f), m_rng.Range(-0.6f, 1.5f), m_rng.Range(-1.2f, 1.2f)};
            fl.colorStart = {1.0f, 0.72f, 0.18f, 0.92f};
            fl.colorEnd   = {0.95f, 0.22f, 0.04f, 0.0f};
            fl.sizeStart = 1.35f;
            fl.sizeEnd   = 3.4f;
            fl.age = 0.0f;
            fl.maxAge = m_rng.Range(0.14f, 0.26f);
            fl.drag = 2.0f;
            fl.gravityScale = -0.2f;
            fl.windInfluence = 0.2f;
            fl.rotation = m_rng.Range(0.0f, kTwoPi);
            fl.rotSpeed = m_rng.Range(-3.0f, 3.0f);
            fl.emissive = 5.0f;
            fl.priority = 4;
        }
    }

    // Consume accumulator after emitting
    if (m_engineSmokeAccum[slot] >= 0.08f) {
        m_engineSmokeAccum[slot] = 0.0f;
    } else if (m_engineSmokeAccum[slot] >= 0.031f) {
        // Keep high-rate burning aircraft smooth
        if (!ac.alive || ac.IntegrityFrac(DamageComponent::Engine0) < 0.25f ||
            (s.engineCount > 1 && ac.IntegrityFrac(DamageComponent::Engine1) < 0.25f)) {
            m_engineSmokeAccum[slot] -= 0.031f;
        }
    }
}

void CombatSystem::Step(float dt, float simTimeSec, const World& world, std::vector<Aircraft>& aircraft,
                        const Vec3& cameraPos, std::vector<HitCallbackInfo>& outHits) {
    (void)simTimeSec;
    outHits.clear();
    m_stats.playerHitMarkerTimer = std::max(0.0f, m_stats.playerHitMarkerTimer - dt);
    m_stats.incomingFireTimer = std::max(0.0f, m_stats.incomingFireTimer - dt);
    m_stats.cameraTraumaImpulse = 0.0f;

    Vec3 wind = GetWindVelocityWorld();

    // Helper: swept segment p0->p1 against moving aircraft component OBBs (resolves earliest hit!)
    auto SweepAircraftHit = [&](const Vec3& p0, const Vec3& p1, int ownerId, float projAge,
                                float ownerExcludeTime, int& outVictimIdx, DamageComponent& outComp,
                                float& outT, Vec3& outPos, Vec3& outNormal) -> bool {
        bool found = false;
        float bestT = 2.0f;

        for (size_t ai = 0; ai < aircraft.size(); ++ai) {
            const Aircraft& ac = aircraft[ai];
            if (!ac.active) continue;
            if (ac.id == ownerId && projAge < ownerExcludeTime) continue;

            // Relative swept segment accounting for moving target velocity over this dt!
            // Target moved from ac.prevPos to ac.pos during this tick.
            Vec3 acDisp = ac.pos - ac.prevPos;
            Vec3 relP0 = p0;
            Vec3 relP1 = p1 - acDisp; // Equivalent to stationary aircraft at prevPos..pos midpoint

            // Broad-phase sphere check
            float broadT = 0.0f;
            if (!SegmentIntersectsSphere(relP0, relP1, ac.prevPos, ac.Spec().boundingRadius + 0.5f, broadT)) {
                continue;
            }

            // Transform swept segment into aircraft local space
            Vec3 loc0 = ac.prevRot.InvRotate(relP0 - ac.prevPos);
            Vec3 loc1 = ac.rot.InvRotate(p1 - ac.pos);

            const AircraftSpec& s = ac.Spec();
            for (const auto& col : s.colliders) {
                if (col.requiresOuterWing) {
                    if (col.component == DamageComponent::LeftWing && ac.leftWingDetached) continue;
                    if (col.component == DamageComponent::RightWing && ac.rightWingDetached) continue;
                }
                if (col.requiresTail && ac.tailDetached) continue;

                float tHit = 0.0f;
                Vec3 nLoc{};
                if (SegmentIntersectsAABB(loc0, loc1, col.obb.center, col.obb.halfExtents, tHit, &nLoc)) {
                    if (tHit < bestT) {
                        bestT = tHit;
                        found = true;
                        outVictimIdx = static_cast<int>(ai);
                        outComp = col.component;
                        outT = tHit;
                        outPos = Lerp(p0, p1, tHit);
                        outNormal = ac.rot.Rotate(nLoc);
                    }
                }
            }
        }
        return found;
    };

    // 1. Update Gun Bullets (swept continuous collision)
    for (auto& b : m_bullets) {
        if (!b.active) continue;
        b.age += dt;
        if (b.age >= b.maxAge) { b.active = false; continue; }

        b.prevPos = b.pos;
        // Gravity + modest aerodynamic drag
        b.vel.y -= kGravity * dt;
        b.vel *= (1.0f - 0.085f * dt);
        b.pos += b.vel * dt;

        // Incoming-fire directional cue if enemy bullet passes within 22 m of player
        if (!b.ownerIsPlayer) {
            for (const auto& ac : aircraft) {
                if (ac.active && ac.isPlayer && ac.alive) {
                    float dSq = DistanceSq(b.pos, ac.pos);
                    if (dSq < 22.0f * 22.0f) {
                        m_stats.incomingFireTimer = 0.65f;
                        m_stats.incomingFireDirWorld = NormalizeOr(-b.vel, {0, 0, -1});
                    }
                    break;
                }
            }
        }

        // Check earliest hit across aircraft, terrain/water, and solid scenery
        int victimIdx = -1;
        DamageComponent hitComp = DamageComponent::Fuselage;
        float acT = 2.0f, terT = 2.0f, propT = 2.0f;
        Vec3 acPos{}, acNorm{}, terPos{}, terNorm{}, propPos{}, propNorm{};

        bool hitAc   = SweepAircraftHit(b.prevPos, b.pos, b.ownerId, b.age, 0.25f, victimIdx, hitComp, acT, acPos, acNorm);
        bool hitTer  = world.RaycastTerrain(b.prevPos, b.pos, terT, terPos, terNorm);
        bool hitProp = world.RaycastScenery(b.prevPos, b.pos, propT, propPos, propNorm);

        if (hitAc && acT <= terT && acT <= propT) {
            b.active = false;
            Aircraft& victim = aircraft[static_cast<size_t>(victimIdx)];
            if (b.ownerIsPlayer && !victim.isPlayer) {
                m_stats.playerGunHits++;
            }
            ApplyComponentDamage(victim, hitComp, kGunDamage, acPos, acNorm, false,
                                 b.ownerId, b.ownerIsPlayer, false, outHits);
        } else if (hitProp && propT <= terT) {
            b.active = false;
            // Small dust/spark puff on building/ship hit
            Particle& sp = AllocParticle(1, propPos, cameraPos);
            sp.active = true;
            sp.kind = ParticleKind::LandDust;
            sp.pos = propPos;
            sp.vel = propNorm * 5.0f;
            sp.colorStart = {0.7f, 0.65f, 0.55f, 0.7f};
            sp.colorEnd   = {0.7f, 0.65f, 0.55f, 0.0f};
            sp.sizeStart = 0.6f;
            sp.sizeEnd = 2.4f;
            sp.age = 0.0f;
            sp.maxAge = 0.5f;
            sp.drag = 2.0f;
        } else if (hitTer) {
            b.active = false;
            bool water = (world.GetTerrainHeight(terPos.x, terPos.z) <= 0.05f);
            if (water) {
                // Small splash at exact water impact point!
                SpawnWaterSplash(terPos, 0.22f);
            } else {
                Particle& sp = AllocParticle(1, terPos, cameraPos);
                sp.active = true;
                sp.kind = ParticleKind::LandDust;
                sp.pos = terPos + terNorm * 0.2f;
                sp.vel = terNorm * 6.0f + Vec3{m_rng.Range(-2, 2), 2.0f, m_rng.Range(-2, 2)};
                sp.colorStart = {0.50f, 0.44f, 0.36f, 0.75f};
                sp.colorEnd   = {0.58f, 0.54f, 0.46f, 0.0f};
                sp.sizeStart = 0.8f;
                sp.sizeEnd = 3.2f;
                sp.age = 0.0f;
                sp.maxAge = 0.75f;
                sp.drag = 1.6f;
                sp.gravityScale = 0.5f;
            }
        }
    }

    // 2. Update Unguided Rockets (1.2 s motor acceleration to +420 m/s rel, then ballistic coast, 8 s expire)
    for (auto& r : m_rockets) {
        if (!r.active) continue;
        r.age += dt;
        if (r.age >= kRocketMaxLifetime) {
            r.active = false;
            SpawnMajorExplosion(r.pos, 0.55f, false);
            continue;
        }

        r.prevPos = r.pos;
        if (r.age <= kRocketAccelDuration) {
            // Unguided straight thrust along launch rail direction
            float accel = (kRocketTargetDeltaV - 12.0f) / kRocketAccelDuration;
            r.vel += r.railDir * (accel * dt);
        } else {
            // Coast under gravity and aerodynamic drag
            r.vel.y -= kGravity * dt;
            r.vel *= (1.0f - 0.14f * dt);
        }
        r.pos += r.vel * dt;

        // Continuous world-space rocket motor smoke trail & flame
        r.smokeAccum += dt;
        float smokeInterval = (r.age <= kRocketAccelDuration) ? 0.012f : 0.045f;
        while (r.smokeAccum >= smokeInterval) {
            r.smokeAccum -= smokeInterval;
            Particle& p = AllocParticle(4, r.pos, cameraPos);
            p.active = true;
            p.kind = ParticleKind::RocketTrail;
            p.pos = r.pos - NormalizeOr(r.vel, r.railDir) * 0.85f;
            p.vel = Vec3{m_rng.Range(-1.5f, 1.5f), m_rng.Range(-1.0f, 1.5f), m_rng.Range(-1.5f, 1.5f)};
            p.colorStart = {0.88f, 0.86f, 0.82f, 0.72f};
            p.colorEnd   = {0.72f, 0.74f, 0.78f, 0.0f};
            p.sizeStart = (r.age <= kRocketAccelDuration) ? 0.85f : 0.55f;
            p.sizeEnd   = (r.age <= kRocketAccelDuration) ? 6.8f : 4.2f;
            p.age = 0.0f;
            p.maxAge = (r.age <= kRocketAccelDuration) ? 4.2f : 2.2f;
            p.drag = 1.4f;
            p.gravityScale = -0.04f;
            p.windInfluence = 1.0f;
            p.rotation = m_rng.Range(0.0f, kTwoPi);
            p.rotSpeed = m_rng.Range(-0.8f, 0.8f);
            p.emissive = 0.0f;
            p.priority = 4;

            if (r.age <= kRocketAccelDuration) {
                Particle& fl = AllocParticle(4, r.pos, cameraPos);
                fl.active = true;
                fl.kind = ParticleKind::FlameCore;
                fl.pos = r.pos - NormalizeOr(r.vel, r.railDir) * 0.65f;
                fl.vel = r.vel * 0.15f;
                fl.colorStart = {1.0f, 0.90f, 0.50f, 1.0f};
                fl.colorEnd   = {1.0f, 0.42f, 0.08f, 0.0f};
                fl.sizeStart = 0.75f;
                fl.sizeEnd   = 1.6f;
                fl.age = 0.0f;
                fl.maxAge = 0.07f;
                fl.drag = 3.0f;
                fl.emissive = 8.0f;
                fl.priority = 4;
            }
        }

        // Swept rocket impact detection
        int victimIdx = -1;
        DamageComponent hitComp = DamageComponent::Fuselage;
        float acT = 2.0f, terT = 2.0f, propT = 2.0f;
        Vec3 acPos{}, acNorm{}, terPos{}, terNorm{}, propPos{}, propNorm{};

        bool hitAc   = SweepAircraftHit(r.prevPos, r.pos, r.ownerId, r.age, kRocketOwnerExclude, victimIdx, hitComp, acT, acPos, acNorm);
        bool hitTer  = world.RaycastTerrain(r.prevPos, r.pos, terT, terPos, terNorm);
        bool hitProp = world.RaycastScenery(r.prevPos, r.pos, propT, propPos, propNorm);

        if (hitAc && acT <= terT && acT <= propT) {
            r.active = false;
            DetonateRocket(r, acPos, acNorm, false, aircraft[static_cast<size_t>(victimIdx)].id,
                           hitComp, world, aircraft, outHits);
        } else if (hitProp && propT <= terT) {
            r.active = false;
            DetonateRocket(r, propPos, propNorm, false, -1, DamageComponent::Fuselage, world, aircraft, outHits);
        } else if (hitTer) {
            r.active = false;
            bool water = (world.GetTerrainHeight(terPos.x, terPos.z) <= 0.05f);
            DetonateRocket(r, terPos, terNorm, water, -1, DamageComponent::Fuselage, world, aircraft, outHits);
        }
    }

    // 3. Emit World-Space Damage Smoke from Damaged / Burning Aircraft
    for (auto& ac : aircraft) {
        EmitAircraftDamageSmoke(ac, dt, cameraPos);
    }

    // 4. Update Physical Tumbling Debris Pieces (gravity, drag, wind, flutter, water/land impacts)
    for (auto& d : m_debris) {
        if (!d.active) continue;
        d.age += dt;
        if (d.age >= d.maxAge) { d.active = false; continue; }

        d.prevPos = d.pos;
        d.prevRot = d.rot;

        if (d.sinking) {
            // Heavy piece sinking slowly under water surface
            d.vel = {0.0f, -2.5f, 0.0f};
            d.pos += d.vel * dt;
            if (d.pos.y < -12.0f) d.active = false;
            continue;
        }

        if (!d.hitSurface) {
            Vec3 relV = d.vel - wind;
            float spd = relV.Length();
            Vec3 dragAcc = -relV * (d.dragCoeff * 0.014f * spd);
            // Flat wings/panels flutter sideways in airflow as they tumble
            Vec3 flutterAcc{0.0f};
            if (d.flutterStrength > 0.0f && spd > 2.0f) {
                Vec3 flatNormal = d.rot.Up();
                float proj = Dot(relV, flatNormal);
                flutterAcc = -flatNormal * (proj * d.flutterStrength * 0.12f);
                // Aerodynamic tumble torque
                d.omega += Cross(flatNormal, Normalize(relV)) * (d.flutterStrength * 1.4f * dt);
            }
            d.vel += (Vec3{0.0f, -kGravity, 0.0f} + dragAcc + flutterAcc) * dt;
            d.pos += d.vel * dt;
            d.rot = IntegrateQuatWorld(d.rot, d.omega, dt);

            // Emit trailing smoke/fire from burning detached wings/engines
            if (d.smoking || d.onFire) {
                d.smokeAccum += dt;
                if (d.smokeAccum >= 0.045f) {
                    d.smokeAccum = 0.0f;
                    Particle& p = AllocParticle(3, d.pos, cameraPos);
                    p.active = true;
                    p.kind = d.onFire ? ParticleKind::SmokeDark : ParticleKind::SmokeEngine;
                    p.pos = d.pos;
                    p.vel = d.vel * 0.08f + Vec3{m_rng.Range(-1, 1), 1.5f, m_rng.Range(-1, 1)};
                    p.colorStart = d.onFire ? Vec4{0.15f, 0.14f, 0.14f, 0.80f} : Vec4{0.34f, 0.35f, 0.36f, 0.58f};
                    p.colorEnd   = {0.35f, 0.36f, 0.38f, 0.0f};
                    p.sizeStart = (d.shape == DebrisShape::MetalShard) ? 0.7f : 1.8f;
                    p.sizeEnd   = (d.shape == DebrisShape::MetalShard) ? 4.2f : 11.0f;
                    p.age = 0.0f;
                    p.maxAge = m_rng.Range(2.4f, 4.4f);
                    p.drag = 1.2f;
                    p.gravityScale = -0.1f;
                    p.windInfluence = 1.0f;
                    p.rotation = m_rng.Range(0.0f, kTwoPi);
                    p.rotSpeed = m_rng.Range(-0.8f, 0.8f);
                    p.priority = 3;

                    if (d.onFire && m_rng.NextFloat01() < 0.5f) {
                        Particle& fl = AllocParticle(3, d.pos, cameraPos);
                        fl.active = true;
                        fl.kind = ParticleKind::FlameOrange;
                        fl.pos = d.pos;
                        fl.vel = d.vel * 0.25f;
                        fl.colorStart = {1.0f, 0.65f, 0.15f, 0.90f};
                        fl.colorEnd   = {0.9f, 0.2f, 0.04f, 0.0f};
                        fl.sizeStart = (d.shape == DebrisShape::MetalShard) ? 0.6f : 1.6f;
                        fl.sizeEnd   = (d.shape == DebrisShape::MetalShard) ? 1.5f : 3.8f;
                        fl.age = 0.0f;
                        fl.maxAge = 0.20f;
                        fl.drag = 2.0f;
                        fl.emissive = 4.5f;
                        fl.priority = 3;
                    }
                }
            }

            // Surface impact check
            float surfH = world.GetSurfaceHeight(d.pos.x, d.pos.z);
            if (d.pos.y <= surfH) {
                bool water = (world.GetTerrainHeight(d.pos.x, d.pos.z) <= 0.05f);
                d.pos.y = surfH;
                d.hitSurface = true;
                d.onFire = false;
                bool isMajor = (d.shape != DebrisShape::SpentCasing && d.shape != DebrisShape::MetalShard);
                if (water) {
                    if (isMajor) {
                        SpawnWaterSplash(d.pos, (d.shape == DebrisShape::EngineBlock) ? 1.15f : 0.85f);
                    } else if (d.shape == DebrisShape::MetalShard) {
                        SpawnWaterSplash(d.pos, 0.25f);
                    }
                    d.sinking = true;
                    d.smoking = false;
                } else {
                    if (isMajor) {
                        SpawnLandImpactEffects(d.pos, world.GetTerrainNormal(d.pos.x, d.pos.z), 0.75f);
                    }
                    // Strictly lose energy on impact — no bouncing wreckage gaining energy!
                    d.vel = {0.0f, 0.0f, 0.0f};
                    d.omega = {0.0f, 0.0f, 0.0f};
                    d.smoking = isMajor;
                    d.maxAge = std::min(d.maxAge, d.age + 12.0f);
                }
            }
        }
    }

    // 5. Update World-Space Particles (drift with 3 m/s wind, expand, fade)
    for (auto& p : m_particles) {
        if (!p.active) continue;
        p.age += dt;
        if (p.age >= p.maxAge) { p.active = false; continue; }

        Vec3 targetWind = wind * p.windInfluence;
        p.vel += (targetWind - p.vel) * Clamp(p.drag * dt, 0.0f, 1.0f);
        p.vel.y -= kGravity * p.gravityScale * dt;
        p.pos += p.vel * dt;
        p.rotation += p.rotSpeed * dt;
    }

    // 6. Update Dynamic Explosion Flash Lights
    for (auto& fl : m_flashes) {
        if (!fl.active) continue;
        fl.age += dt;
        if (fl.age >= fl.maxAge) fl.active = false;
    }

    // 7. Update Ground Scorch Marks (lingering smoke columns)
    for (auto& sc : m_scorches) {
        if (!sc.active || sc.smokeTimer <= 0.0f) continue;
        sc.smokeTimer -= dt;
        sc.smokeAccum += dt;
        if (sc.smokeAccum >= 0.16f) {
            sc.smokeAccum = 0.0f;
            Particle& p = AllocParticle(2, sc.pos, cameraPos);
            p.active = true;
            p.kind = ParticleKind::SmokeDark;
            p.pos = sc.pos + Vec3{m_rng.Range(-1.5f, 1.5f), 0.6f, m_rng.Range(-1.5f, 1.5f)};
            p.vel = Vec3{m_rng.Range(-1.0f, 1.0f), m_rng.Range(4.0f, 7.5f), m_rng.Range(-1.0f, 1.0f)};
            p.colorStart = {0.16f, 0.15f, 0.15f, 0.68f};
            p.colorEnd   = {0.32f, 0.33f, 0.34f, 0.0f};
            p.sizeStart = 2.8f;
            p.sizeEnd   = 16.0f;
            p.age = 0.0f;
            p.maxAge = m_rng.Range(4.0f, 6.5f);
            p.drag = 0.7f;
            p.gravityScale = -0.12f;
            p.windInfluence = 1.0f;
            p.rotation = m_rng.Range(0.0f, kTwoPi);
            p.rotSpeed = m_rng.Range(-0.5f, 0.5f);
            p.priority = 2;
        }
    }

    // 8. Update Water Foam Ripples
    for (auto& rip : m_ripples) {
        if (!rip.active) continue;
        rip.age += dt;
        if (rip.age >= rip.maxAge) rip.active = false;
    }
}

bool CombatSystem::HasActivePlayerOrdnance() const noexcept {
    for (const auto& b : m_bullets) {
        if (b.active && b.ownerIsPlayer) return true;
    }
    for (const auto& r : m_rockets) {
        if (r.active && r.ownerIsPlayer) return true;
    }
    return false;
}

uint32_t CombatSystem::ActiveBulletCount() const noexcept {
    uint32_t c = 0;
    for (const auto& b : m_bullets) if (b.active) ++c;
    return c;
}

uint32_t CombatSystem::ActiveRocketCount() const noexcept {
    uint32_t c = 0;
    for (const auto& r : m_rockets) if (r.active) ++c;
    return c;
}

uint32_t CombatSystem::ActiveDebrisCount() const noexcept {
    uint32_t c = 0;
    for (const auto& d : m_debris) if (d.active) ++c;
    return c;
}

uint32_t CombatSystem::ActiveParticleCount() const noexcept {
    uint32_t c = 0;
    for (const auto& p : m_particles) if (p.active) ++c;
    return c;
}

} // namespace bw
