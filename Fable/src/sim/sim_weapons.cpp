// BREAKWATER - guns, rockets, projectile hit detection, component damage and airframe collisions.
#include "sim/sim.h"

namespace bw {

namespace {
constexpr float kBulletDrag = 0.00045f;      // 1/m: dv/dt = -k v^2
constexpr float kBulletLife = 2.6f;
constexpr float kHarmonizationRise = 0.72f;  // the guns are angled up by this much at the convergence range
constexpr float kGunDispersion = 0.0022f;    // radians, one sigma
constexpr int kGunPeriodTicks = 10;          // 12 rounds per second per gun at 120 Hz
constexpr int kRocketCooldownTicks = 42;     // 0.35 s

// Time for a round to cover a distance when it starts at v0 and decelerates with dv/dt = -k v^2.
float bulletTime(float dist, float v0) { return (std::exp(kBulletDrag * dist) - 1.0f) / (kBulletDrag * v0); }
} // namespace

Vec3 Sim::convergencePoint(const Aircraft& a) const {
    return bodyToWorld(a, Vec3{0.0f, 0.0f, -kGunConvergence});
}

// Computes the world point the shooter's gun line must pass through to hit the target, taking the
// shooter's own motion, projectile travel time and gravity into account.
bool Sim::computeLead(const Aircraft& shooter, const Aircraft& target, Vec3& leadPoint, float& timeOfFlight) const {
    Vec3 rel = target.pos - shooter.pos;
    float dist = length(rel);
    if (dist < 1.0f) return false;
    float t = dist / (kGunMuzzleSpeed + 60.0f);
    Vec3 aim{};
    float d = dist;
    for (int it = 0; it < 4; ++it) {
        Vec3 intercept = target.pos + target.vel * t;
        intercept.y += 0.5f * kGravity * t * t; // aim above the target by the bullet drop
        Vec3 toI = intercept - shooter.pos;
        d = length(toI);
        if (d < 1.0f) return false;
        Vec3 u = toI / d;
        // Launch direction relative to the aircraft so that (own velocity + muzzle velocity) points along u.
        Vec3 w = shooter.vel - u * dot(shooter.vel, u);
        Vec3 perp = w * (-1.0f / kGunMuzzleSpeed);
        float pl = lengthSq(perp);
        if (pl > 0.9f) return false;
        float par = std::sqrt(1.0f - pl);
        aim = u * par + perp;
        float v0 = dot(shooter.vel, u) + kGunMuzzleSpeed * par;
        if (v0 < 100.0f) return false;
        t = bulletTime(d, v0);
        if (t > kBulletLife) return false;
    }
    timeOfFlight = t;
    // The gun line sits below the bullet path by the harmonization angle.
    Vec3 up = aircraftUp(shooter);
    leadPoint = shooter.pos + aim * d - up * (kHarmonizationRise * d / kGunConvergence);
    return true;
}

void Sim::fireGuns(Aircraft& a) {
    const AircraftSpec& s = *a.spec;
    int slot = a.id;
    bool trigger = a.input.fire && a.flyable();
    bool rising = trigger && !m_prevFire[slot];
    m_prevFire[slot] = trigger;
    for (int g = 0; g < s.gunCount; ++g) {
        if (a.gunTimer[g] > 0) --a.gunTimer[g];
        if (rising && a.gunTimer[g] < g * 2) a.gunTimer[g] = g * 2; // stagger the guns of one aircraft
        if (!trigger || a.gunTimer[g] > 0 || a.ammo[g] <= 0) continue;
        a.gunTimer[g] = kGunPeriodTicks;
        --a.ammo[g];
        ++a.roundsFired;
        Vec3 muzzleLocal = s.guns[static_cast<size_t>(g)];
        Vec3 aimLocal = normalize(Vec3{0.0f, kHarmonizationRise, -kGunConvergence} - muzzleLocal);
        // Modest dispersion.
        Vec3 jitter{m_rngGameplay.gaussian() * kGunDispersion, m_rngGameplay.gaussian() * kGunDispersion, 0.0f};
        aimLocal = normalize(aimLocal + jitter);
        Bullet* slotPtr = nullptr;
        for (int probe = 0; probe < kMaxBullets; ++probe) {
            Bullet& b = bullets[static_cast<size_t>(m_bulletCursor)];
            m_bulletCursor = (m_bulletCursor + 1) % kMaxBullets;
            if (!b.active) { slotPtr = &b; break; }
        }
        if (!slotPtr) continue;
        Bullet& b = *slotPtr;
        b.active = true;
        b.owner = static_cast<uint8_t>(slot);
        b.pos = bodyToWorld(a, muzzleLocal);
        b.prevPos = b.pos;
        b.vel = pointVelocity(a, muzzleLocal) + rotate(a.rot, aimLocal) * kGunMuzzleSpeed;
        b.age = 0.0f;
        ++a.tracerCount[g];
        b.tracer = (a.tracerCount[g] % kTracerInterval) == 0;
        a.gunFlash = 1.0f;

        // Muzzle flash and the occasional spent casing.
        if (Particle* f = allocParticle(b.pos)) {
            f->type = ParticleType::Flash;
            f->vel = pointVelocity(a, muzzleLocal);
            f->life = 0.045f + 0.02f * m_rngFx.next01();
            f->size0 = 0.35f + 0.2f * m_rngFx.next01();
            f->size1 = 0.8f + 0.4f * m_rngFx.next01();
            f->heat = 8.0f;
            f->r = 1.0f; f->g = 0.75f; f->b = 0.4f;
            f->drag = 0.0f;
            f->rot = m_rngFx.range(0.0f, kTwoPi);
            f->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
        }
        if ((a.roundsFired % 4) == 0) {
            if (Particle* c = allocParticle(bodyToWorld(a, muzzleLocal + Vec3{0.0f, -0.12f, 0.9f}))) {
                c->type = ParticleType::Casing;
                c->vel = pointVelocity(a, muzzleLocal) + rotate(a.rot, Vec3{m_rngFx.signedUnit() * 1.5f, -3.0f, 2.0f});
                c->life = 2.2f;
                c->size0 = c->size1 = 0.07f;
                c->gravity = 1.0f;
                c->drag = 0.25f;
                c->r = 0.85f; c->g = 0.7f; c->b = 0.35f;
                c->rot = m_rngFx.range(0.0f, kTwoPi);
                c->rotVel = m_rngFx.range(-25.0f, 25.0f);
            }
        }
        if (slot == 0) {
            feedback.playerFired = true;
            feedback.shake += 0.012f;
        }
    }
}

bool Sim::fireRocket(Aircraft& a) {
    const AircraftSpec& s = *a.spec;
    if (!a.flyable() || a.rocketsLeft <= 0 || a.rocketCooldownTicks > 0) return false;
    int index = s.rocketCount - a.rocketsLeft; // rails are stored in firing order
    Rocket* slotPtr = nullptr;
    for (Rocket& r : rockets)
        if (!r.active) { slotPtr = &r; break; }
    if (!slotPtr) return false;
    Vec3 rail = s.rocketRails[static_cast<size_t>(index)];
    Rocket& r = *slotPtr;
    r = Rocket{};
    r.active = true;
    r.owner = static_cast<uint8_t>(a.id);
    r.pos = bodyToWorld(a, rail);
    r.prevPos = r.pos;
    r.vel = pointVelocity(a, rail);
    r.dir = aircraftForward(a);
    r.age = 0.0f;
    r.seed = m_rngFx.nextU32();
    a.rocketOnRail[index] = false;
    --a.rocketsLeft;
    ++a.rocketsFired;
    a.rocketCooldownTicks = kRocketCooldownTicks;
    if (a.id == 0) feedback.shake += 0.25f;
    return true;
}

bool Sim::segmentHitsAircraft(const Aircraft& a, Vec3 w0, Vec3 w1, float& t, int& volumeIndex, Vec3& localPoint, Vec3& localNormal) const {
    const AircraftSpec& s = *a.spec;
    // Start point in the pose of the previous tick, end point in the current pose: a swept test
    // against the moving aircraft.
    Vec3 l0 = rotateInv(a.prevRot, w0 - a.prevPos);
    Vec3 l1 = rotateInv(a.rot, w1 - a.pos);
    float best = 2.0f;
    int bestIndex = -1;
    Vec3 bestNormal{};
    for (int i = 0; i < s.hitVolumeCount; ++i) {
        const HitVolume& hv = s.hitVolumes[static_cast<size_t>(i)];
        if (a.detached[hv.component]) continue;
        float th;
        Vec3 n;
        if (segmentVsBox(l0 - hv.center, l1 - hv.center, hv.half, th, n) && th < best) {
            best = th;
            bestIndex = i;
            bestNormal = n;
        }
    }
    if (bestIndex < 0) return false;
    t = best;
    volumeIndex = bestIndex;
    localPoint = l0 + (l1 - l0) * best;
    localNormal = bestNormal;
    return true;
}

void Sim::addDecal(int slot, Component comp, Vec3 localPos, Vec3 localNormal, DecalKind kind, float size) {
    auto& list = decals[static_cast<size_t>(slot)];
    int& count = decalCount[static_cast<size_t>(slot)];
    HitDecal d;
    d.localPos = localPos;
    d.localNormal = localNormal;
    d.size = size;
    d.kind = kind;
    d.component = static_cast<uint8_t>(comp);
    d.seed = m_rngFx.next01();
    if (count < kMaxDecalsPerAircraft) {
        list[static_cast<size_t>(count++)] = d;
    } else {
        // Reuse the oldest slot.
        for (int i = 1; i < kMaxDecalsPerAircraft; ++i) list[static_cast<size_t>(i - 1)] = list[static_cast<size_t>(i)];
        list[static_cast<size_t>(kMaxDecalsPerAircraft - 1)] = d;
    }
}

bool Sim::applyDamage(int target, Component comp, float amount, Vec3 worldPos, Vec3 worldDir, int attacker, bool explosive) {
    Aircraft& a = aircraft[static_cast<size_t>(target)];
    if (!a.active() || a.detached[comp] || amount <= 0.0f) return false;
    if (target == 0 && testInvulnerable) return false;
    float before = a.integrity[comp];
    if (before <= 0.0f && comp != CompEngine0 && comp != CompEngine1) return false;
    a.integrity[comp] = maxf(0.0f, before - amount);
    a.damageTaken += before - a.integrity[comp];
    a.lastDamagedTime = simTime;
    a.lastDamageDir = worldDir;
    if (target == 0) {
        feedback.playerHit = true;
        feedback.shake += explosive ? 1.2f : 0.35f;
        mission.incomingTime = mission.clock;
        mission.incomingDir = worldDir * -1.0f;
    }
    if (attacker == 0 && target != 0) mission.hitMarkerTime = mission.clock;
    (void)worldPos;
    bool failed = before > 0.0f && a.integrity[comp] <= 0.0f;
    if (comp == CompEngine0 || comp == CompEngine1) {
        float h = componentHealth(a, comp);
        if (h < 0.25f) a.fire = maxf(a.fire, 0.35f);
        if (failed) a.fire = maxf(a.fire, 0.7f);
    }
    if (failed) {
        if (comp == CompFuselage) {
            breakUp(target, worldDir);
            fxExplosion(a.pos, a.vel, a.spec->type == AircraftType::Manta ? 1.6f : 1.1f, false);
            markDestroyed(target, attacker);
        } else if (comp == CompWingL || comp == CompWingR || comp == CompTail) {
            detachComponent(target, comp);
            markDestroyed(target, attacker);
        }
    }
    return failed;
}

void Sim::markDestroyed(int slot, int attacker) {
    Aircraft& a = aircraft[static_cast<size_t>(slot)];
    (void)attacker;
    if (a.destroyedCounted) return;
    a.destroyedCounted = true;
    if (slot == 0) return; // the mission logic reports the player's fate
    ++mission.kills;
    bool manta = a.spec->type == AircraftType::Manta;
    mission.score += manta ? 2000 : 1000;
    setEventMessage(manta ? "STRIKE AIRCRAFT DESTROYED" : "FIGHTER DESTROYED", 3.5f);
    if (mission.selectedTarget == slot) selectNearestTarget();
}

void Sim::stepBullets(float dt) {
    liveBullets = 0;
    for (Bullet& b : bullets) {
        if (!b.active) continue;
        b.age += dt;
        if (b.age > kBulletLife) { b.active = false; continue; }
        ++liveBullets;
        b.prevPos = b.pos;
        float speed = length(b.vel);
        b.vel = b.vel * (1.0f / (1.0f + kBulletDrag * speed * dt));
        b.vel.y -= kGravity * dt;
        b.pos = b.pos + b.vel * dt;

        float bestT = 2.0f;
        int hitAircraft = -1, hitVolume = -1;
        Vec3 hitLocal{}, hitNormalLocal{};
        for (int i = 0; i < kMaxAircraft; ++i) {
            if (i == b.owner) continue;
            const Aircraft& a = aircraft[static_cast<size_t>(i)];
            if (!a.active()) continue;
            float reach = a.spec->boundingRadius + speed * dt + 12.0f;
            if (lengthSq(a.pos - b.pos) > reach * reach) continue;
            float t;
            int vol;
            Vec3 lp, ln;
            if (segmentHitsAircraft(a, b.prevPos, b.pos, t, vol, lp, ln) && t < bestT) {
                bestT = t;
                hitAircraft = i;
                hitVolume = vol;
                hitLocal = lp;
                hitNormalLocal = ln;
            }
        }
        // Terrain, water and solid scenery.
        bool surfaceHit = false, water = false, sceneryHit = false;
        float surfT = 2.0f;
        if (minf(b.prevPos.y, b.pos.y) < 1030.0f) {
            float t;
            bool w;
            if (m_world->segmentHitsSurface(b.prevPos, b.pos, t, w) && t < bestT) {
                surfT = t;
                surfaceHit = true;
                water = w;
            }
            Vec3 n;
            float tc;
            if (m_world->segmentHitsCollider(b.prevPos, b.pos, tc, n) && tc < bestT && tc < surfT) {
                surfT = tc;
                sceneryHit = true;
                surfaceHit = false;
            }
        }
        if (surfaceHit || sceneryHit) {
            Vec3 at = b.prevPos + (b.pos - b.prevPos) * surfT;
            if (surfaceHit && water) {
                // A small splash at the actual impact point.
                for (int k = 0; k < 2; ++k) {
                    Particle* p = allocParticle(Vec3{at.x, 0.1f, at.z});
                    if (!p) break;
                    p->type = ParticleType::Spray;
                    p->vel = Vec3{m_rngFx.signedUnit() * 1.2f, 5.0f + 3.0f * m_rngFx.next01(), m_rngFx.signedUnit() * 1.2f};
                    p->life = 0.7f + 0.3f * m_rngFx.next01();
                    p->size0 = 0.35f; p->size1 = 1.5f;
                    p->gravity = 0.9f; p->drag = 0.6f;
                    p->alpha = 0.7f;
                    p->r = 0.92f; p->g = 0.96f; p->b = 1.0f;
                    p->rot = m_rngFx.range(0.0f, kTwoPi);
                }
            } else if (surfaceHit) {
                fxDustPuff(at, 0.45f);
            } else {
                fxImpactSparks(at, normalize(b.vel) * -1.0f, Vec3{});
            }
            b.active = false;
            continue;
        }
        if (hitAircraft >= 0) {
            Aircraft& a = aircraft[static_cast<size_t>(hitAircraft)];
            const HitVolume& hv = a.spec->hitVolumes[static_cast<size_t>(hitVolume)];
            Vec3 worldHit = bodyToWorld(a, hitLocal);
            Vec3 dir = normalize(b.vel);
            if (hv.control != ControlKind::None) {
                float& ch = a.controlHealth[static_cast<size_t>(hv.control)];
                ch = maxf(0.2f, ch - 0.2f);
            }
            addDecal(hitAircraft, hv.component, hitLocal, hitNormalLocal, DecalKind::BulletHole, 0.11f + 0.05f * m_rngFx.next01());
            fxImpactSparks(worldHit, rotate(a.rot, hitNormalLocal), a.vel);
            if (aircraft[b.owner].team != a.team) ++aircraft[b.owner].roundsHit;
            if (b.owner == 0 && a.team == 1 && mission.firstEngagementTime < 0.0f) mission.firstEngagementTime = mission.clock;
            if (hitAircraft == 0 && mission.firstEngagementTime < 0.0f) mission.firstEngagementTime = mission.clock;
            applyDamage(hitAircraft, hv.component, kGunDamage, worldHit, dir, b.owner, false);
            b.active = false;
        }
    }
}

void Sim::explodeRocket(Rocket& r, Vec3 pos, int directTarget, Component directComp, bool hitWater) {
    r.active = false;
    bool damagedEnemy = false;
    // Direct hit.
    if (directTarget >= 0) {
        Aircraft& a = aircraft[static_cast<size_t>(directTarget)];
        Vec3 local = rotateInv(a.rot, pos - a.pos);
        addDecal(directTarget, directComp, local, normalizeOr(local, Vec3{0.0f, 1.0f, 0.0f}), DecalKind::Scorch, 0.9f);
        if (a.team != aircraft[r.owner].team) damagedEnemy = true;
        applyDamage(directTarget, directComp, kRocketDirectDamage, pos, normalize(r.vel), r.owner, true);
    }
    // Blast: once per affected component, falling smoothly to zero at the blast radius, blocked by terrain.
    for (int i = 0; i < kMaxAircraft; ++i) {
        Aircraft& a = aircraft[static_cast<size_t>(i)];
        if (!a.active()) continue;
        if (lengthSq(a.pos - pos) > sqr(kRocketBlastRadius + a.spec->boundingRadius + 2.0f)) continue;
        float nearest[CompCount];
        Vec3 nearestPos[CompCount];
        for (int c = 0; c < CompCount; ++c) nearest[c] = 1e9f;
        for (int v = 0; v < a.spec->hitVolumeCount; ++v) {
            const HitVolume& hv = a.spec->hitVolumes[static_cast<size_t>(v)];
            if (a.detached[hv.component]) continue;
            // Distance from the blast center to the surface of the volume.
            Vec3 local = rotateInv(a.rot, pos - a.pos) - hv.center;
            Vec3 q = vmax(vabs(local) - hv.half, Vec3{0.0f, 0.0f, 0.0f});
            float d = length(q);
            if (d < nearest[hv.component]) {
                nearest[hv.component] = d;
                nearestPos[hv.component] = bodyToWorld(a, hv.center);
            }
        }
        for (int c = 0; c < CompCount; ++c) {
            if (nearest[c] >= kRocketBlastRadius) continue;
            if (!a.active()) break;
            if (!m_world->terrainLineOfSight(pos + Vec3{0.0f, 0.3f, 0.0f}, nearestPos[c])) continue;
            float falloff = 1.0f - smoothstep(0.0f, kRocketBlastRadius, nearest[c]);
            float dmg = kRocketBlastDamage * falloff;
            if (dmg < 0.5f) continue;
            if (a.team != aircraft[r.owner].team) damagedEnemy = true;
            applyDamage(i, static_cast<Component>(c), dmg, pos, normalizeOr(nearestPos[c] - pos, Vec3{0.0f, 1.0f, 0.0f}), r.owner, true);
        }
    }
    if (damagedEnemy && r.owner == 0) {
        ++aircraft[0].rocketsHit;
        ++mission.rocketHits;
        if (mission.firstEngagementTime < 0.0f) mission.firstEngagementTime = mission.clock;
    }
    if (hitWater) fxSplash(Vec3{pos.x, 0.0f, pos.z}, 1.2f);
    fxExplosion(pos, Vec3{}, directTarget >= 0 ? 0.75f : 0.6f, hitWater);
    float distToPlayer = distance(pos, aircraft[0].pos);
    feedback.shake += clampf(60.0f / maxf(distToPlayer, 15.0f), 0.0f, 1.5f);
    if (distToPlayer < 250.0f) feedback.explosionNear = true;
}

void Sim::stepRockets(float dt) {
    for (Rocket& r : rockets) {
        if (!r.active) continue;
        r.age += dt;
        if (r.age > kRocketLife) {
            // Expired: burn out with a small puff, no blast.
            r.active = false;
            if (Particle* p = allocParticle(r.pos)) {
                p->type = ParticleType::SmokeLight;
                p->life = 1.5f; p->size0 = 1.0f; p->size1 = 4.0f; p->alpha = 0.5f;
                p->r = p->g = p->b = 0.6f;
            }
            continue;
        }
        r.prevPos = r.pos;
        bool burning = r.age < kRocketBurnTime;
        if (burning) r.vel += r.dir * (kRocketDeltaV / kRocketBurnTime * dt);
        r.vel.y -= kGravity * dt;
        float speed = length(r.vel);
        r.vel = r.vel * (1.0f / (1.0f + 0.00009f * speed * dt));
        // The rocket weathervanes into its own airflow; it never steers toward anything.
        if (speed > 1.0f) r.dir = normalize(lerp(r.dir, r.vel / speed, minf(1.0f, 2.5f * dt)));
        r.pos = r.pos + r.vel * dt;

        // Motor flame and smoke trail, left behind in world space.
        if (burning || r.age < kRocketBurnTime + 0.6f) {
            int puffs = burning ? 2 : 1;
            for (int k = 0; k < puffs; ++k) {
                float f = (static_cast<float>(k) + m_rngFx.next01()) / static_cast<float>(puffs);
                Particle* p = allocParticle(lerp(r.prevPos, r.pos, f) - r.dir * 0.8f);
                if (!p) break;
                p->type = ParticleType::SmokeWhite;
                p->vel = r.vel * 0.04f + m_rngFx.unitVector() * 0.8f;
                p->life = burning ? 3.2f + m_rngFx.next01() * 1.5f : 2.0f;
                p->size0 = 0.45f; p->size1 = 3.2f + m_rngFx.next01();
                p->alpha = burning ? 0.55f : 0.3f;
                p->drag = 2.0f;
                p->gravity = -0.01f;
                p->r = p->g = p->b = 0.9f;
                p->heat = burning && k == 0 ? 1.5f : 0.0f;
                p->rot = m_rngFx.range(0.0f, kTwoPi);
                p->rotVel = m_rngFx.range(-0.6f, 0.6f);
                p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
            }
        }

        // Impact tests: aircraft, terrain or water, solid scenery.
        float bestT = 2.0f;
        int hitAircraft = -1;
        Component hitComp = CompFuselage;
        for (int i = 0; i < kMaxAircraft; ++i) {
            const Aircraft& a = aircraft[static_cast<size_t>(i)];
            if (!a.active()) continue;
            if (i == r.owner && r.age < 0.35f) continue; // owner exclusion during separation
            float reach = a.spec->boundingRadius + speed * dt + 12.0f;
            if (lengthSq(a.pos - r.pos) > reach * reach) continue;
            float t;
            int vol;
            Vec3 lp, ln;
            if (segmentHitsAircraft(a, r.prevPos, r.pos, t, vol, lp, ln) && t < bestT) {
                bestT = t;
                hitAircraft = i;
                hitComp = a.spec->hitVolumes[static_cast<size_t>(vol)].component;
            }
        }
        float ts;
        bool water = false;
        bool surface = m_world->segmentHitsSurface(r.prevPos, r.pos, ts, water) && ts < bestT;
        if (surface) { bestT = ts; hitAircraft = -1; }
        Vec3 n;
        float tc;
        if (m_world->segmentHitsCollider(r.prevPos, r.pos, tc, n) && tc < bestT) {
            bestT = tc;
            hitAircraft = -1;
            surface = true;
            water = false;
        }
        if (hitAircraft >= 0 || surface) {
            Vec3 at = r.prevPos + (r.pos - r.prevPos) * bestT;
            if (surface && !water) {
                addMark(at, 5.5f, 0);
                fxGroundImpact(at, 0.6f);
            }
            explodeRocket(r, at, hitAircraft, hitComp, surface && water);
        }
    }
}

void Sim::stepWeapons(float dt) {
    for (int i = 0; i < kMaxAircraft; ++i) {
        Aircraft& a = aircraft[static_cast<size_t>(i)];
        if (!a.active()) continue;
        if (a.rocketCooldownTicks > 0) --a.rocketCooldownTicks;
        fireGuns(a);
    }
    stepBullets(dt);
    stepRockets(dt);
}

// Airframe against airframe: swept contact points of one aircraft against the volumes of the other.
void Sim::stepCollisions() {
    for (int i = 0; i < kMaxAircraft; ++i) {
        Aircraft& a = aircraft[static_cast<size_t>(i)];
        if (!a.active()) continue;
        for (int j = i + 1; j < kMaxAircraft; ++j) {
            Aircraft& b = aircraft[static_cast<size_t>(j)];
            if (!b.active()) continue;
            float reach = a.spec->boundingRadius + b.spec->boundingRadius + 4.0f;
            if (lengthSq(a.pos - b.pos) > reach * reach) continue;
            for (int pass = 0; pass < 2; ++pass) {
                Aircraft& src = pass == 0 ? a : b;
                Aircraft& dst = pass == 0 ? b : a;
                int srcSlot = pass == 0 ? i : j, dstSlot = pass == 0 ? j : i;
                bool hit = false;
                for (int c = 0; c < src.spec->contactPointCount && !hit; ++c) {
                    const ContactPoint& cp = src.spec->contactPoints[static_cast<size_t>(c)];
                    if (src.detached[cp.component]) continue;
                    Vec3 w0 = src.prevPos + rotate(src.prevRot, cp.pos);
                    Vec3 w1 = bodyToWorld(src, cp.pos);
                    float t;
                    int vol;
                    Vec3 lp, ln;
                    if (segmentHitsAircraft(dst, w0, w1, t, vol, lp, ln)) {
                        Component dc = dst.spec->hitVolumes[static_cast<size_t>(vol)].component;
                        Vec3 at = w0 + (w1 - w0) * t;
                        Vec3 rel = normalizeOr(src.vel - dst.vel, Vec3{0.0f, 1.0f, 0.0f});
                        fxImpactSparks(at, rel * -1.0f, dst.vel);
                        applyDamage(dstSlot, dc, 170.0f, at, rel, srcSlot, true);
                        applyDamage(srcSlot, cp.component, 170.0f, at, rel * -1.0f, dstSlot, true);
                        hit = true;
                    }
                }
                if (hit || !a.active() || !b.active()) break;
            }
        }
    }
}

} // namespace bw
