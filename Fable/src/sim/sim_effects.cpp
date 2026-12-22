// BREAKWATER - visual effects simulation: particles, debris, breakup, explosions, splashes and marks.
// Everything here uses bounded pools and its own random stream so that gameplay stays deterministic.
#include "sim/sim.h"

namespace bw {

namespace {

struct PieceProps {
    Vec3 center;
    float mass, dragArea, flutter, radius;
};

PieceProps pieceProps(AircraftType type, DebrisKind kind) {
    if (type == AircraftType::Manta) {
        switch (kind) {
            case DebrisKind::Fuselage: return {{0.0f, 0.0f, 2.0f}, 2600.0f, 3.2f, 0.2f, 7.0f};
            case DebrisKind::WingL: return {{-6.3f, 0.4f, 0.4f}, 620.0f, 13.0f, 1.0f, 3.6f};
            case DebrisKind::WingR: return {{6.3f, 0.4f, 0.4f}, 620.0f, 13.0f, 1.0f, 3.6f};
            case DebrisKind::Tail: return {{0.0f, 0.7f, 7.9f}, 300.0f, 6.0f, 0.85f, 3.0f};
            case DebrisKind::Engine0: return {{-2.9f, 0.0f, -1.6f}, 700.0f, 0.9f, 0.0f, 1.3f};
            case DebrisKind::Engine1: return {{2.9f, 0.0f, -1.6f}, 700.0f, 0.9f, 0.0f, 1.3f};
            case DebrisKind::Propeller: return {{-2.9f, 0.05f, -2.95f}, 80.0f, 0.6f, 0.6f, 1.5f};
            default: return {{0.0f, 0.6f, -2.0f}, 16.0f, 0.6f, 1.0f, 0.6f};
        }
    }
    switch (kind) {
        case DebrisKind::Fuselage: return {{0.0f, 0.0f, 1.6f}, 1250.0f, 1.4f, 0.2f, 3.6f};
        case DebrisKind::WingL: return {{-3.0f, -0.2f, 0.25f}, 340.0f, 6.5f, 1.0f, 2.9f};
        case DebrisKind::WingR: return {{3.0f, -0.2f, 0.25f}, 340.0f, 6.5f, 1.0f, 2.9f};
        case DebrisKind::Tail: return {{0.0f, 0.5f, 5.4f}, 130.0f, 2.6f, 0.85f, 1.7f};
        case DebrisKind::Engine0: return {{0.0f, 0.0f, -2.2f}, 620.0f, 0.7f, 0.0f, 1.0f};
        case DebrisKind::Propeller: return {{0.0f, 0.0f, -2.75f}, 85.0f, 0.6f, 0.6f, 1.5f};
        default: return {{0.0f, 0.3f, -1.6f}, 14.0f, 0.5f, 1.0f, 0.55f};
    }
}

DebrisKind kindForComponent(Component c) {
    switch (c) {
        case CompWingL: return DebrisKind::WingL;
        case CompWingR: return DebrisKind::WingR;
        case CompTail: return DebrisKind::Tail;
        case CompEngine0: return DebrisKind::Engine0;
        case CompEngine1: return DebrisKind::Engine1;
        default: return DebrisKind::Fuselage;
    }
}

} // namespace

Particle* Sim::allocParticle(Vec3 pos) {
    // Look for a free slot first, then recycle the most faded distant particle among a few candidates.
    for (int probe = 0; probe < 48; ++probe) {
        Particle& p = particles[static_cast<size_t>(m_particleCursor)];
        m_particleCursor = (m_particleCursor + 1) % kMaxParticles;
        if (!p.active) {
            p = Particle{};
            p.active = true;
            p.pos = pos;
            return &p;
        }
    }
    Vec3 eye = aircraft[0].pos;
    Particle* best = nullptr;
    float bestScore = -1.0f;
    for (int probe = 0; probe < 24; ++probe) {
        Particle& p = particles[static_cast<size_t>(m_particleCursor)];
        m_particleCursor = (m_particleCursor + 7) % kMaxParticles;
        // Old particles far from the player are the cheapest to lose; fresh nearby ones are protected.
        float score = (p.age / maxf(p.life, 0.01f)) + minf(distance(p.pos, eye) / 3000.0f, 1.0f);
        if (score > bestScore) { bestScore = score; best = &p; }
    }
    if (!best || bestScore < 0.75f) return nullptr;
    *best = Particle{};
    best->active = true;
    best->pos = pos;
    return best;
}

Debris* Sim::allocDebris() {
    for (Debris& d : debris)
        if (!d.active) { d = Debris{}; d.active = true; return &d; }
    // Reuse the oldest resting or sinking piece, otherwise the oldest piece of all.
    Debris* best = nullptr;
    float bestAge = -1.0f;
    for (Debris& d : debris) {
        float age = d.age + ((d.resting || d.sinking) ? 1000.0f : 0.0f) - (distance(d.pos, aircraft[0].pos) < 400.0f ? 500.0f : 0.0f);
        if (age > bestAge) { bestAge = age; best = &d; }
    }
    if (best) { *best = Debris{}; best->active = true; }
    return best;
}

void Sim::addMark(Vec3 pos, float radius, uint8_t kind) {
    WorldMark* slot = nullptr;
    float oldest = -1.0f;
    for (WorldMark& m : marks) {
        if (!m.active) { slot = &m; break; }
        if (m.age > oldest) { oldest = m.age; slot = &m; }
    }
    if (!slot) return;
    slot->active = true;
    slot->pos = pos;
    slot->radius = radius;
    slot->age = 0.0f;
    slot->kind = kind;
}

void Sim::addLight(Vec3 pos, Vec3 color, float radius, float life) {
    LightFlash* slot = nullptr;
    float oldest = -1.0f;
    for (LightFlash& l : lights) {
        if (!l.active) { slot = &l; break; }
        if (l.age / l.life > oldest) { oldest = l.age / l.life; slot = &l; }
    }
    if (!slot) return;
    slot->active = true;
    slot->pos = pos;
    slot->color = color;
    slot->radius = radius;
    slot->age = 0.0f;
    slot->life = life;
}

void Sim::fxImpactSparks(Vec3 pos, Vec3 dir, Vec3 baseVel) {
    // Brief flash plus a directional spray of sparks and small fragments.
    if (Particle* f = allocParticle(pos)) {
        f->type = ParticleType::Flash;
        f->vel = baseVel;
        f->life = 0.07f;
        f->size0 = 0.3f; f->size1 = 1.1f;
        f->heat = 10.0f;
        f->r = 1.0f; f->g = 0.85f; f->b = 0.55f;
        f->drag = 0.0f;
        f->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
        f->rot = m_rngFx.range(0.0f, kTwoPi);
    }
    for (int k = 0; k < 5; ++k) {
        Particle* p = allocParticle(pos);
        if (!p) break;
        bool shard = k >= 3;
        p->type = shard ? ParticleType::Shard : ParticleType::Spark;
        Vec3 spread = normalize(dir + m_rngFx.unitVector() * 0.75f);
        p->vel = baseVel + spread * m_rngFx.range(8.0f, 26.0f);
        p->life = shard ? m_rngFx.range(0.8f, 1.6f) : m_rngFx.range(0.25f, 0.6f);
        p->size0 = shard ? 0.10f : 0.06f;
        p->size1 = p->size0;
        p->gravity = 1.0f;
        p->drag = shard ? 0.8f : 0.4f;
        p->heat = shard ? 0.0f : 6.0f;
        p->r = shard ? 0.45f : 1.0f; p->g = shard ? 0.45f : 0.7f; p->b = shard ? 0.45f : 0.3f;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-20.0f, 20.0f);
    }
}

void Sim::fxDustPuff(Vec3 pos, float scale) {
    Particle* p = allocParticle(pos);
    if (!p) return;
    p->type = ParticleType::Dust;
    p->vel = Vec3{m_rngFx.signedUnit() * 1.5f, 1.2f + m_rngFx.next01() * 1.5f, m_rngFx.signedUnit() * 1.5f} * minf(scale, 2.0f);
    p->life = 1.4f + m_rngFx.next01() * 1.2f;
    p->size0 = 0.6f * scale; p->size1 = 3.2f * scale;
    p->alpha = 0.5f;
    p->drag = 1.2f;
    p->gravity = 0.02f;
    p->r = 0.62f; p->g = 0.55f; p->b = 0.44f;
    p->rot = m_rngFx.range(0.0f, kTwoPi);
    p->rotVel = m_rngFx.range(-0.5f, 0.5f);
    p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
}

void Sim::fxGroundImpact(Vec3 pos, float scale) {
    // Dust, flying dirt and a dark scorch mark that stays.
    for (int k = 0; k < static_cast<int>(14.0f * scale); ++k) {
        Particle* p = allocParticle(pos + Vec3{m_rngFx.signedUnit() * 2.5f * scale, 0.3f, m_rngFx.signedUnit() * 2.5f * scale});
        if (!p) break;
        p->type = ParticleType::Dust;
        Vec3 d = m_rngFx.unitVector();
        d.y = absf(d.y) * 1.4f + 0.3f;
        p->vel = d * m_rngFx.range(3.0f, 11.0f) * scale;
        p->life = m_rngFx.range(2.5f, 5.5f);
        p->size0 = 1.4f * scale; p->size1 = m_rngFx.range(7.0f, 12.0f) * scale;
        p->alpha = 0.6f;
        p->drag = 0.9f;
        p->gravity = 0.03f;
        p->r = 0.52f; p->g = 0.46f; p->b = 0.37f;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-0.4f, 0.4f);
        p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
    }
    for (int k = 0; k < static_cast<int>(18.0f * scale); ++k) {
        Particle* p = allocParticle(pos + Vec3{0.0f, 0.3f, 0.0f});
        if (!p) break;
        p->type = ParticleType::Shard;
        Vec3 d = m_rngFx.unitVector();
        d.y = absf(d.y) + 0.4f;
        p->vel = normalize(d) * m_rngFx.range(6.0f, 22.0f);
        p->life = m_rngFx.range(1.5f, 3.5f);
        p->size0 = p->size1 = m_rngFx.range(0.08f, 0.22f);
        p->gravity = 1.0f; p->drag = 0.3f;
        p->r = 0.3f; p->g = 0.25f; p->b = 0.2f;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-15.0f, 15.0f);
    }
    addMark(pos, 7.0f * scale, 0);
}

void Sim::fxSplash(Vec3 pos, float scale) {
    // Tall spray plume, an expanding foam ring and ripples.
    pos.y = 0.0f;
    int count = static_cast<int>(26.0f * scale);
    for (int k = 0; k < count; ++k) {
        Particle* p = allocParticle(pos + Vec3{m_rngFx.signedUnit() * 1.2f * scale, 0.2f, m_rngFx.signedUnit() * 1.2f * scale});
        if (!p) break;
        p->type = ParticleType::Spray;
        float up = m_rngFx.range(9.0f, 21.0f) * std::sqrt(scale);
        float out = m_rngFx.range(0.5f, 5.5f) * std::sqrt(scale);
        float ang = m_rngFx.range(0.0f, kTwoPi);
        p->vel = Vec3{std::cos(ang) * out, up, std::sin(ang) * out};
        p->life = m_rngFx.range(1.3f, 2.6f) * minf(1.6f, 0.7f + 0.4f * scale);
        p->size0 = 0.9f * scale; p->size1 = m_rngFx.range(3.5f, 7.0f) * scale;
        p->alpha = 0.75f;
        p->gravity = 0.85f;
        p->drag = 0.5f;
        p->r = 0.93f; p->g = 0.96f; p->b = 1.0f;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-0.8f, 0.8f);
        p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
    }
    addMark(pos, 3.0f * scale, 1);
    addMark(pos, 2.0f * scale, 2);
}

void Sim::fxExplosion(Vec3 pos, Vec3 vel, float scale, bool overWater) {
    (void)overWater;
    // 1. Very brief bright core.
    if (Particle* f = allocParticle(pos)) {
        f->type = ParticleType::Flash;
        f->vel = vel;
        f->life = 0.11f;
        f->size0 = 5.0f * scale; f->size1 = 15.0f * scale;
        f->heat = 30.0f;
        f->r = 1.0f; f->g = 0.9f; f->b = 0.7f;
        f->drag = 0.0f;
        f->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
    }
    // 2. Expanding orange flame.
    int fire = static_cast<int>(11.0f * scale) + 4;
    for (int k = 0; k < fire; ++k) {
        Vec3 d = m_rngFx.unitVector();
        Particle* p = allocParticle(pos + d * (1.2f * scale));
        if (!p) break;
        p->type = ParticleType::Fireball;
        p->vel = vel * 0.6f + d * m_rngFx.range(4.0f, 15.0f) * scale;
        p->life = m_rngFx.range(0.55f, 1.15f);
        p->size0 = m_rngFx.range(1.5f, 2.8f) * scale; p->size1 = m_rngFx.range(6.0f, 9.5f) * scale;
        p->heat = m_rngFx.range(9.0f, 16.0f);
        p->drag = 1.6f;
        p->gravity = -0.12f;
        p->r = 1.0f; p->g = 0.55f; p->b = 0.18f;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-1.2f, 1.2f);
        p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
    }
    // 3. Darker rolling smoke.
    int smoke = static_cast<int>(16.0f * scale) + 5;
    for (int k = 0; k < smoke; ++k) {
        Vec3 d = m_rngFx.unitVector();
        Particle* p = allocParticle(pos + d * (2.0f * scale));
        if (!p) break;
        p->type = ParticleType::SmokeDark;
        p->vel = vel * 0.35f + d * m_rngFx.range(2.0f, 8.5f) * scale + Vec3{0.0f, 1.5f, 0.0f};
        p->life = m_rngFx.range(5.0f, 10.0f);
        p->size0 = m_rngFx.range(2.5f, 4.0f) * scale; p->size1 = m_rngFx.range(14.0f, 22.0f) * scale;
        p->alpha = 0.72f;
        p->heat = 1.2f; // glows briefly while young
        p->drag = 0.9f;
        p->gravity = -0.035f;
        float c = m_rngFx.range(0.07f, 0.16f);
        p->r = p->g = p->b = c;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-0.5f, 0.5f);
        p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
    }
    // 4. Glowing fragments.
    int sparks = static_cast<int>(26.0f * scale) + 6;
    for (int k = 0; k < sparks; ++k) {
        Particle* p = allocParticle(pos);
        if (!p) break;
        p->type = ParticleType::Spark;
        p->vel = vel * 0.8f + m_rngFx.unitVector() * m_rngFx.range(12.0f, 46.0f);
        p->life = m_rngFx.range(0.7f, 1.9f);
        p->size0 = p->size1 = m_rngFx.range(0.08f, 0.18f);
        p->gravity = 1.0f; p->drag = 0.35f;
        p->heat = 7.0f;
        p->r = 1.0f; p->g = 0.62f; p->b = 0.25f;
    }
    addLight(pos, Vec3{1.0f, 0.62f, 0.3f} * (26.0f * scale), 150.0f * scale, 0.38f);
    float distToPlayer = distance(pos, aircraft[0].pos);
    feedback.shake += clampf(90.0f * scale / maxf(distToPlayer, 20.0f), 0.0f, 2.2f);
    if (distToPlayer < 300.0f) feedback.explosionNear = true;
}

void Sim::detachComponent(int slot, Component comp) {
    Aircraft& a = aircraft[static_cast<size_t>(slot)];
    if (a.detached[comp]) return;
    Debris* d = allocDebris();
    a.detached[comp] = true;
    a.integrity[comp] = 0.0f;
    if (a.state == AircraftState::Flying) a.state = AircraftState::Falling;
    a.fire = maxf(a.fire, 0.45f);
    if (!d) return;
    DebrisKind kind = kindForComponent(comp);
    PieceProps props = pieceProps(a.spec->type, kind);
    d->kind = kind;
    d->type = a.spec->type;
    d->sourceAircraft = slot;
    d->centerOffset = props.center;
    d->mass = props.mass;
    d->dragArea = props.dragArea;
    d->flutter = props.flutter;
    d->radius = props.radius;
    d->rot = a.rot;
    d->prevRot = a.rot;
    d->pos = bodyToWorld(a, props.center);
    d->prevPos = d->pos;
    // Velocity of the original attachment point plus a bounded separation impulse.
    Vec3 outward = normalizeOr(rotate(a.rot, Vec3{props.center.x, 0.4f, props.center.z * 0.2f}), aircraftUp(a));
    d->vel = pointVelocity(a, props.center) + outward * m_rngFx.range(2.5f, 6.0f);
    d->omega = a.omega + m_rngFx.unitVector() * m_rngFx.range(0.8f, 2.6f);
    d->seed = m_rngFx.nextU32();
    d->smoke = 0.35f;
    // Transfer the damage marks that sit on the departing section.
    auto& list = decals[static_cast<size_t>(slot)];
    int& count = decalCount[static_cast<size_t>(slot)];
    int w = 0;
    for (int i = 0; i < count; ++i) {
        const HitDecal& h = list[static_cast<size_t>(i)];
        if (h.component == static_cast<uint8_t>(comp)) {
            if (d->decalCount < static_cast<int>(d->decals.size())) d->decals[static_cast<size_t>(d->decalCount++)] = h;
        } else {
            list[static_cast<size_t>(w++)] = h;
        }
    }
    count = w;
    // A few torn skin panels and sparks at the break.
    Vec3 breakPos = bodyToWorld(a, Vec3{props.center.x * 0.3f, props.center.y, props.center.z});
    fxImpactSparks(breakPos, outward, a.vel);
    for (int k = 0; k < 10; ++k) {
        Particle* p = allocParticle(breakPos);
        if (!p) break;
        p->type = ParticleType::Shard;
        p->vel = a.vel + m_rngFx.unitVector() * m_rngFx.range(3.0f, 14.0f);
        p->life = m_rngFx.range(2.0f, 5.0f);
        p->size0 = p->size1 = m_rngFx.range(0.12f, 0.4f);
        p->gravity = 1.0f; p->drag = 0.9f;
        p->r = p->g = p->b = 0.55f;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-12.0f, 12.0f);
    }
}

void Sim::breakUp(int slot, Vec3 impulseDir) {
    Aircraft& a = aircraft[static_cast<size_t>(slot)];
    if (!a.spec) return;
    uint32_t alreadyGone = 0;
    for (int c = 0; c < CompCount; ++c)
        if (a.detached[c]) alreadyGone |= 1u << c;
    float surface = m_world->surfaceHeight(a.pos.x, a.pos.z);
    bool onSurface = a.pos.y < surface + 3.0f;
    auto spawn = [&](DebrisKind kind, Vec3 centerOverride, bool useOverride) {
        Debris* d = allocDebris();
        if (!d) return;
        PieceProps props = pieceProps(a.spec->type, kind);
        if (useOverride) props.center = centerOverride;
        d->kind = kind;
        d->type = a.spec->type;
        d->sourceAircraft = slot;
        d->detachedMask = alreadyGone;
        d->centerOffset = props.center;
        d->mass = props.mass;
        d->dragArea = props.dragArea;
        d->flutter = props.flutter;
        d->radius = props.radius;
        d->rot = a.rot;
        d->prevRot = a.rot;
        d->pos = bodyToWorld(a, props.center);
        if (d->pos.y < surface + 0.6f) d->pos.y = surface + 0.6f;
        d->prevPos = d->pos;
        Vec3 outward = normalizeOr(d->pos - a.pos + impulseDir * 0.5f, impulseDir);
        Vec3 base = pointVelocity(a, props.center);
        if (onSurface) {
            // Impact with the surface: keep part of the forward speed and bounce the piece upward a little.
            base = base * 0.45f;
            base.y = absf(base.y) * 0.25f + m_rngFx.range(2.0f, 7.0f);
        }
        d->vel = base + outward * m_rngFx.range(3.0f, 8.0f);
        d->omega = a.omega + m_rngFx.unitVector() * m_rngFx.range(1.0f, 4.0f);
        d->seed = m_rngFx.nextU32();
        d->smoke = (kind == DebrisKind::Fuselage || kind == DebrisKind::Engine0 || kind == DebrisKind::Engine1) ? 1.0f : 0.3f;
        d->fire = (kind == DebrisKind::Fuselage || kind == DebrisKind::Engine0 || kind == DebrisKind::Engine1) ? 1.0f : 0.0f;
        // Damage marks follow their section.
        const auto& list = decals[static_cast<size_t>(slot)];
        for (int i = 0; i < decalCount[static_cast<size_t>(slot)]; ++i) {
            const HitDecal& h = list[static_cast<size_t>(i)];
            if (kindForComponent(static_cast<Component>(h.component)) == kind && d->decalCount < static_cast<int>(d->decals.size()))
                d->decals[static_cast<size_t>(d->decalCount++)] = h;
        }
    };
    // Recognizable major pieces: every section that is still attached becomes its own piece.
    spawn(DebrisKind::Fuselage, Vec3{}, false);
    if (!a.detached[CompWingL]) spawn(DebrisKind::WingL, Vec3{}, false);
    if (!a.detached[CompWingR]) spawn(DebrisKind::WingR, Vec3{}, false);
    if (!a.detached[CompTail]) spawn(DebrisKind::Tail, Vec3{}, false);
    spawn(DebrisKind::Engine0, Vec3{}, false);
    if (a.spec->engineCount > 1) spawn(DebrisKind::Engine1, Vec3{}, false);
    for (int e = 0; e < a.spec->engineCount; ++e)
        spawn(DebrisKind::Propeller, a.spec->engines[static_cast<size_t>(e)].pos, true);
    for (int k = 0; k < 3; ++k) {
        Vec3 c = a.spec->engines[0].pos + Vec3{m_rngFx.signedUnit() * 0.5f, m_rngFx.signedUnit() * 0.5f, 0.8f + m_rngFx.next01()};
        spawn(DebrisKind::Panel, c, true);
    }
    // Several dozen lightweight fragments.
    for (int k = 0; k < 44; ++k) {
        Particle* p = allocParticle(a.pos + m_rngFx.inUnitSphere() * 2.5f);
        if (!p) break;
        p->type = ParticleType::Shard;
        Vec3 base = onSurface ? Vec3{a.vel.x * 0.4f, absf(a.vel.y) * 0.2f + 5.0f, a.vel.z * 0.4f} : a.vel;
        p->vel = base + m_rngFx.unitVector() * m_rngFx.range(4.0f, 24.0f);
        p->life = m_rngFx.range(3.0f, 7.0f);
        p->size0 = p->size1 = m_rngFx.range(0.10f, 0.45f);
        p->gravity = 1.0f;
        p->drag = m_rngFx.range(0.4f, 1.6f);
        float c = m_rngFx.range(0.25f, 0.7f);
        p->r = c; p->g = c; p->b = c * 0.98f;
        p->rot = m_rngFx.range(0.0f, kTwoPi);
        p->rotVel = m_rngFx.range(-14.0f, 14.0f);
    }
    for (int c = 0; c < CompCount; ++c) a.detached[c] = true;
    decalCount[static_cast<size_t>(slot)] = 0;
    a.state = AircraftState::Gone;
}

void Sim::stepDebris(float dt) {
    liveDebris = 0;
    Vec3 wind = windVelocity();
    for (Debris& d : debris) {
        if (!d.active) continue;
        ++liveDebris;
        d.age += dt;
        d.prevPos = d.pos;
        d.prevRot = d.rot;
        if (d.resting) {
            d.restTime += dt;
            d.smoke = maxf(0.0f, d.smoke - dt * 0.012f);
            d.fire = maxf(0.0f, d.fire - dt * 0.04f);
            if (d.restTime > 150.0f) d.active = false;
        } else if (d.sinking) {
            // Heavy parts sink quickly, light panels float for a moment first.
            float rate = d.mass > 200.0f ? 1.6f : 0.35f;
            d.pos.y -= rate * dt;
            d.vel = d.vel * (1.0f - minf(1.0f, 3.0f * dt));
            d.pos.x += d.vel.x * dt;
            d.pos.z += d.vel.z * dt;
            d.omega = d.omega * (1.0f - minf(1.0f, 2.0f * dt));
            d.rot = integrateBodyRate(d.rot, d.omega, dt);
            d.smoke = 0.0f;
            d.fire = 0.0f;
            if (d.pos.y < -d.radius - 2.5f) d.active = false;
        } else {
            float rho = airDensity(d.pos.y);
            Vec3 vRel = d.vel - wind;
            float speed = length(vRel);
            // Plate-like pieces have strongly anisotropic drag, which makes them flutter and tumble;
            // dense blocks see the same drag in every direction.
            Vec3 normal = rotate(d.rot, Vec3{0.0f, 1.0f, 0.0f});
            float vn = dot(vRel, normal);
            Vec3 vt = vRel - normal * vn;
            Vec3 plate = normal * (-0.5f * rho * d.dragArea * 1.25f * vn * absf(vn)) + vt * (-0.5f * rho * d.dragArea * 0.07f * length(vt));
            Vec3 blunt = vRel * (-0.5f * rho * d.dragArea * 0.9f * speed);
            Vec3 force = lerp(blunt, plate, d.flutter);
            Vec3 accel = force / d.mass + Vec3{0.0f, -kGravity, 0.0f};
            d.vel += accel * dt;
            // Aerodynamic torque: the center of pressure sits ahead of the center of mass on flat pieces.
            float inertia = 0.4f * d.mass * d.radius * d.radius;
            Vec3 cp = rotate(d.rot, Vec3{0.0f, 0.0f, -0.28f * d.radius});
            Vec3 torqueW = cross(cp, force) * d.flutter;
            Vec3 torqueB = rotateInv(d.rot, torqueW);
            d.omega += torqueB * (dt / inertia);
            float damp = 0.5f * rho * d.dragArea * d.radius * d.radius * 0.6f / inertia;
            d.omega = d.omega * (1.0f / (1.0f + damp * length(d.omega) * dt));
            float w = length(d.omega);
            if (w > 14.0f) d.omega = d.omega * (14.0f / w);
            d.pos += d.vel * dt;
            d.rot = integrateBodyRate(d.rot, d.omega, dt);

            float ground = m_world->height(d.pos.x, d.pos.z);
            bool water = ground <= 0.0f;
            float surface = water ? 0.0f : ground;
            if (d.pos.y - d.radius * 0.25f < surface) {
                float impact = length(d.vel);
                if (water) {
                    fxSplash(Vec3{d.pos.x, 0.0f, d.pos.z}, clampf(d.mass / 500.0f, 0.35f, 2.2f) * clampf(impact / 40.0f, 0.5f, 1.3f));
                    d.sinking = true;
                } else {
                    d.pos.y = surface + d.radius * 0.25f;
                    if (impact > 12.0f || d.mass > 300.0f) {
                        fxGroundImpact(d.pos, clampf(d.mass / 900.0f, 0.3f, 1.2f));
                    } else {
                        fxDustPuff(d.pos, 1.2f);
                    }
                    // Strongly inelastic: wreckage never bounces back with more energy.
                    d.vel = Vec3{};
                    d.omega = Vec3{};
                    d.resting = true;
                }
                float distToPlayer = distance(d.pos, aircraft[0].pos);
                if (d.mass > 300.0f) feedback.shake += clampf(40.0f / maxf(distToPlayer, 20.0f), 0.0f, 0.8f);
            }
        }
        // Smoke (and flame) trail left in world space behind burning pieces.
        if (d.active && d.smoke > 0.02f && !d.sinking) {
            d.emitAcc += (d.resting ? 5.0f : 26.0f) * d.smoke * dt;
            while (d.emitAcc >= 1.0f) {
                d.emitAcc -= 1.0f;
                Particle* p = allocParticle(d.pos + m_rngFx.inUnitSphere() * (0.4f * d.radius));
                if (p) {
                    p->type = ParticleType::SmokeDark;
                    p->vel = d.vel * 0.12f + Vec3{m_rngFx.signedUnit(), 1.0f + m_rngFx.next01() * 1.5f, m_rngFx.signedUnit()};
                    p->life = d.resting ? m_rngFx.range(5.0f, 9.0f) : m_rngFx.range(3.0f, 5.5f);
                    p->size0 = 1.0f + 0.4f * d.radius; p->size1 = m_rngFx.range(6.0f, 10.0f) + d.radius;
                    p->alpha = 0.6f;
                    p->drag = 1.1f;
                    p->gravity = -0.05f;
                    float c = m_rngFx.range(0.07f, 0.17f);
                    p->r = p->g = p->b = c;
                    p->heat = d.fire > 0.3f ? 1.0f : 0.0f;
                    p->rot = m_rngFx.range(0.0f, kTwoPi);
                    p->rotVel = m_rngFx.range(-0.5f, 0.5f);
                    p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
                }
                if (d.fire > 0.3f && m_rngFx.next01() < 0.6f) {
                    if (Particle* f = allocParticle(d.pos + m_rngFx.inUnitSphere() * (0.3f * d.radius))) {
                        f->type = ParticleType::Fire;
                        f->vel = d.vel * 0.4f + Vec3{0.0f, 2.0f, 0.0f};
                        f->life = m_rngFx.range(0.25f, 0.5f);
                        f->size0 = 0.8f + 0.3f * d.radius; f->size1 = 1.8f + 0.5f * d.radius;
                        f->heat = 10.0f;
                        f->drag = 1.5f;
                        f->gravity = -0.3f;
                        f->r = 1.0f; f->g = 0.5f; f->b = 0.15f;
                        f->rot = m_rngFx.range(0.0f, kTwoPi);
                        f->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
                    }
                }
            }
            if (!d.resting) d.smoke = maxf(0.0f, d.smoke - dt * 0.03f);
        }
    }
}

void Sim::stepParticles(float dt) {
    liveParticles = 0;
    Vec3 wind = windVelocity();
    for (Particle& p : particles) {
        if (!p.active) continue;
        p.age += dt;
        if (p.age >= p.life) { p.active = false; continue; }
        ++liveParticles;
        if (p.drag > 0.0f) p.vel += (wind - p.vel) * minf(1.0f, p.drag * dt);
        p.vel.y -= kGravity * p.gravity * dt;
        p.pos += p.vel * dt;
        p.rot += p.rotVel * dt;
        if (p.gravity > 0.5f && p.pos.y < 460.0f) {
            // Falling fragments, sparks and spray stop at the surface.
            float ground = m_world->height(p.pos.x, p.pos.z);
            if (p.pos.y < maxf(ground, 0.0f)) {
                if (p.type == ParticleType::Shard && ground > 0.0f) {
                    p.pos.y = ground + 0.03f;
                    p.vel = Vec3{};
                    p.gravity = 0.0f;
                    p.drag = 0.0f;
                    p.rotVel = 0.0f;
                } else {
                    p.active = false;
                }
            }
        }
    }
    for (WorldMark& m : marks) {
        if (!m.active) continue;
        m.age += dt;
        if (m.kind != 0 && m.age > 14.0f) m.active = false;
    }
    for (LightFlash& l : lights) {
        if (!l.active) continue;
        l.age += dt;
        if (l.age >= l.life) l.active = false;
    }
}

void Sim::emitAircraftEffects(int slot, float dt) {
    Aircraft& a = aircraft[static_cast<size_t>(slot)];
    if (!a.active()) return;
    const AircraftSpec& s = *a.spec;
    bool moving = a.state == AircraftState::Flying || a.state == AircraftState::Falling;
    // Engine damage: intermittent gray smoke below 60%, dense smoke and occasional flame below 25%.
    for (int e = 0; e < s.engineCount; ++e) {
        Component comp = s.engines[static_cast<size_t>(e)].component;
        if (a.detached[comp]) continue;
        float h = componentHealth(a, comp);
        if (h >= 0.6f) continue;
        bool dense = h < 0.25f;
        float pulse = dense ? 1.0f : (std::sin(simTime * 2.1f + static_cast<float>(slot * 2 + e)) > 0.15f ? 1.0f : 0.0f);
        float rate = dense ? 34.0f : lerpf(5.0f, 20.0f, (0.6f - h) / 0.35f) * pulse;
        if (!moving) rate *= 0.25f;
        float& acc = m_fxAccumulator[slot][e];
        acc += rate * dt;
        Vec3 src = s.engineCount > 1 ? s.exhaust[static_cast<size_t>(e)] : s.exhaust[(tick / 7) % 2];
        while (acc >= 1.0f) {
            acc -= 1.0f;
            // Emitted in world space with only a small share of the aircraft's velocity, so the trail
            // stays behind instead of being dragged along.
            Particle* p = allocParticle(bodyToWorld(a, src) + m_rngFx.inUnitSphere() * 0.25f);
            if (!p) break;
            p->type = dense ? ParticleType::SmokeDark : ParticleType::SmokeLight;
            p->vel = a.vel * 0.10f + m_rngFx.unitVector() * 1.2f;
            p->life = dense ? m_rngFx.range(4.5f, 7.5f) : m_rngFx.range(2.5f, 4.5f);
            p->size0 = dense ? 1.0f : 0.7f;
            p->size1 = dense ? m_rngFx.range(7.0f, 11.0f) : m_rngFx.range(4.0f, 6.5f);
            p->alpha = dense ? 0.68f : 0.4f;
            p->drag = 1.4f;
            p->gravity = -0.02f;
            float c = dense ? m_rngFx.range(0.08f, 0.18f) : m_rngFx.range(0.42f, 0.6f);
            p->r = p->g = p->b = c;
            p->rot = m_rngFx.range(0.0f, kTwoPi);
            p->rotVel = m_rngFx.range(-0.5f, 0.5f);
            p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
        }
        if (dense && moving && m_rngFx.next01() < 14.0f * dt) {
            if (Particle* f = allocParticle(bodyToWorld(a, src))) {
                f->type = ParticleType::Fire;
                f->vel = a.vel * 0.85f + m_rngFx.unitVector() * 1.5f;
                f->life = m_rngFx.range(0.14f, 0.3f);
                f->size0 = 0.5f; f->size1 = 1.6f;
                f->heat = 12.0f;
                f->drag = 2.0f;
                f->r = 1.0f; f->g = 0.52f; f->b = 0.16f;
                f->rot = m_rngFx.range(0.0f, kTwoPi);
                f->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
            }
        }
    }
    // A burning airframe (structural failure or wreck) trails flame and dark smoke.
    if (a.fire > 0.05f) {
        float rate = (moving ? 30.0f : 6.0f) * a.fire;
        float& acc = m_fxAccumulator[slot][2];
        acc += rate * dt;
        while (acc >= 1.0f) {
            acc -= 1.0f;
            Vec3 at = bodyToWorld(a, Vec3{m_rngFx.signedUnit() * 0.5f, 0.2f, m_rngFx.range(-1.0f, 1.5f)});
            Particle* p = allocParticle(at);
            if (!p) break;
            p->type = ParticleType::SmokeDark;
            p->vel = a.vel * 0.10f + Vec3{m_rngFx.signedUnit(), 1.0f + m_rngFx.next01(), m_rngFx.signedUnit()};
            p->life = m_rngFx.range(4.0f, 8.0f);
            p->size0 = 1.2f; p->size1 = m_rngFx.range(7.0f, 12.0f);
            p->alpha = 0.66f;
            p->drag = 1.2f;
            p->gravity = -0.04f;
            float c = m_rngFx.range(0.06f, 0.15f);
            p->r = p->g = p->b = c;
            p->heat = 0.8f;
            p->rot = m_rngFx.range(0.0f, kTwoPi);
            p->rotVel = m_rngFx.range(-0.5f, 0.5f);
            p->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
            if (m_rngFx.next01() < 0.5f) {
                if (Particle* f = allocParticle(at)) {
                    f->type = ParticleType::Fire;
                    f->vel = a.vel * (moving ? 0.8f : 0.0f) + Vec3{0.0f, 1.5f, 0.0f} + m_rngFx.unitVector();
                    f->life = m_rngFx.range(0.2f, 0.45f);
                    f->size0 = 0.8f; f->size1 = 2.2f;
                    f->heat = 11.0f;
                    f->drag = 1.5f;
                    f->gravity = -0.25f;
                    f->r = 1.0f; f->g = 0.5f; f->b = 0.15f;
                    f->rot = m_rngFx.range(0.0f, kTwoPi);
                    f->variant = static_cast<uint8_t>(m_rngFx.nextU32() & 3u);
                }
            }
        }
        if (a.state == AircraftState::Wreck) a.fire = maxf(0.0f, a.fire - dt * 0.01f);
    }
    // Dust from the wheels on unpaved ground.
    if (a.weightOnWheels && a.tas > 9.0f && a.state == AircraftState::Flying) {
        for (int w = 0; w < 2; ++w) {
            if (!a.wheelContact[w]) continue;
            Vec3 wp = bodyToWorld(a, s.wheels[static_cast<size_t>(w)].pos);
            SurfaceType st = m_world->surfaceAt(wp.x, wp.z);
            if (st == SurfaceType::Runway || st == SurfaceType::Paved) continue;
            if (m_rngFx.next01() < 9.0f * dt) fxDustPuff(wp + Vec3{0.0f, 0.2f, 0.0f}, 0.8f);
            if (slot == 0) feedback.shake += 0.006f * minf(a.tas / 30.0f, 1.5f); // rough ground
        }
    }
}

} // namespace bw
