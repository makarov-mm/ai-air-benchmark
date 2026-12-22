#include "app/effects.h"

#include <algorithm>
#include <utility>

#include "world/world.h"

namespace bw {
namespace {

constexpr Vec3 kDirt{0.155f, 0.118f, 0.074f};
constexpr Vec3 kSpray{0.86f, 0.89f, 0.91f};
constexpr Vec3 kSpark{34.0f, 14.5f, 3.2f};

/// Packs a linear color as square roots. The alpha channel selects metal (1), glowing (0.5) or a dull material (0).
uint32_t PackColor(const Vec3& c, float kind) {
    const auto pack = [](float v) { return static_cast<uint32_t>(std::lround(Saturate(v) * 255.0f)); };
    return pack(std::sqrt(c.x)) | (pack(std::sqrt(c.y)) << 8) | (pack(std::sqrt(c.z)) << 16) | (pack(kind) << 24);
}

Vec3 Gray(float v) { return {v, v * 0.985f, v * 0.96f}; }

}  // namespace

void Effects::Reset() {
    particles_.clear();
    chunks_.clear();
    lights_.clear();
    sources_.clear();
    foam_.clear();
    scorch_.clear();
    trails_ = {};
    engineOut_ = {};
    rocketTrails_ = {};
    debrisTrails_ = {};
    random_ = Random(kWorldSeed, 401);
    shake_ = 0.0f;
    bornAge_ = 0.0f;
    time_ = 0.0;
    particles_.reserve(kMaxParticles);
    chunks_.reserve(kMaxChunks);
}

float Effects::TakeShake() { return std::exchange(shake_, 0.0f); }

Effects::Particle& Effects::Add(ParticleKind kind, const Vec3d& position, const Vec3& velocity, float life, float startSize, float endSize, const Vec3& color, float alpha) {
    Particle* p;
    if (particles_.size() < kMaxParticles) {
        p = &particles_.emplace_back();
    } else {
        // The pool is full: reuse the most faded of a few random candidates.
        size_t best = random_.Next() % particles_.size();
        for (int i = 0; i < 12; ++i) {
            const size_t candidate = random_.Next() % particles_.size();
            if (particles_[candidate].age / particles_[candidate].life > particles_[best].age / particles_[best].life) best = candidate;
        }
        p = &particles_[best];
        *p = {};
    }
    p->kind = kind;
    p->position = position + Vec3d(velocity * bornAge_);
    p->velocity = velocity;
    p->age = std::max(bornAge_, 0.0f);
    p->life = life;
    p->startSize = startSize;
    p->endSize = endSize;
    p->color = color;
    p->alpha = alpha;
    p->rotation = random_.Range(0.0f, 2.0f * kPiF);
    p->spin = random_.Range(-0.5f, 0.5f);
    p->seed = random_.Unit();
    p->drag = 1.4f;
    p->softness = std::max(startSize, 0.3f);
    return *p;
}

void Effects::AddChunk(const Vec3d& position, const Vec3& velocity, const Vec3& half, uint32_t color, float life, float drag) {
    if (chunks_.size() >= kMaxChunks) chunks_.erase(chunks_.begin());
    Chunk c;
    c.position = position + Vec3d(velocity * bornAge_);
    c.velocity = velocity;
    c.half = half;
    c.color = color;
    c.life = life;
    c.drag = drag;
    c.orientation = Quat::FromRotationVector(random_.Direction() * random_.Range(0.0f, 3.0f));
    c.omega = random_.Direction() * random_.Range(4.0f, 28.0f);
    c.seed = static_cast<float>(random_.Next() & 0xFFFF);
    chunks_.push_back(c);
}

void Effects::AddLight(const Vec3d& position, const Vec3& color, float radius, float life) {
    if (lights_.size() >= 24) lights_.erase(lights_.begin());
    lights_.push_back({position, color, radius, 0.0f, life});
}

void Effects::AddFoam(const Vec3d& position, float radius, float life) {
    if (foam_.size() >= 48) foam_.erase(foam_.begin());
    foam_.push_back({position, radius, 0.0f, life, radius * 0.16f});
}

void Effects::AddScorch(const Vec3d& position, float radius) {
    if (scorch_.size() >= 32) scorch_.erase(scorch_.begin());
    scorch_.push_back({position, radius, 0.0f, 1e9f, 0.0f});
}

Effects::Particle& Effects::SmokePuff(const Vec3d& at, const Vec3& velocity, float darkness, float size, float life, float alpha, float heat) {
    Particle& p = Add(ParticleKind::Smoke, at, velocity, life, size, size * random_.Range(4.4f, 6.4f), Gray(Lerp(0.52f, 0.030f, darkness)), alpha);
    p.buoyancy = 0.7f;
    p.heat = heat;
    p.cooling = 2.2f;
    return p;
}

void Effects::Sparks(const Vec3d& at, const Vec3& base, const Vec3& direction, int count, float speed, float life) {
    for (int i = 0; i < count; ++i) {
        const Vec3 d = Normalize(direction + random_.Direction() * 0.85f, direction);
        Particle& p = Add(ParticleKind::Streak, at, base + d * (speed * random_.Range(0.35f, 1.0f)), life * random_.Range(0.45f, 1.0f), 0.030f, 0.014f, kSpark * random_.Range(0.5f, 1.2f), 1.0f);
        p.gravity = 9.8f;
        p.drag = 1.1f;
        p.length = 0.018f;
        p.heat = 0.6f;
        p.softness = 0.05f;
    }
}

void Effects::AirExplosion(const Vec3d& at, const Vec3& drift, float scale) {
    Add(ParticleKind::Flash, at, drift, 0.10f, 15.0f * scale, 21.0f * scale, {95.0f, 68.0f, 38.0f}, 1.0f).softness = 4.0f;
    Add(ParticleKind::Flash, at, drift, 0.26f, 8.0f * scale, 14.0f * scale, {30.0f, 15.0f, 5.5f}, 1.0f).softness = 4.0f;
    AddLight(at, Vec3{1500.0f, 820.0f, 330.0f} * (scale * scale), 150.0f * scale, 0.55f);
    const int flames = static_cast<int>(20.0f * scale);
    for (int i = 0; i < flames; ++i) {
        const Vec3 d = random_.Direction();
        const float reach = random_.Range(0.25f, 1.0f);
        Particle& p = Add(ParticleKind::Flame, at + Vec3d(d) * (0.9 * scale), drift * 0.75f + d * (19.0f * reach * scale) + Vec3{0, 2.5f, 0}, random_.Range(0.55f, 1.25f), random_.Range(1.1f, 2.0f) * scale,
                          random_.Range(3.8f, 6.0f) * scale, Gray(0.045f), 0.95f);
        p.drag = 3.4f;
        p.buoyancy = 5.0f;
        p.heat = random_.Range(0.95f, 1.30f);
        p.cooling = random_.Range(0.9f, 1.5f);
        p.spin = random_.Range(-1.6f, 1.6f);
        p.softness = 2.0f * scale;
    }
    const int smoke = static_cast<int>(19.0f * scale);
    for (int i = 0; i < smoke; ++i) {
        const Vec3 d = random_.Direction();
        Particle& p = Add(ParticleKind::Smoke, at + Vec3d(d) * (1.4 * scale), drift * 0.6f + d * (random_.Range(3.0f, 13.0f) * scale), random_.Range(5.0f, 12.0f), random_.Range(1.6f, 2.6f) * scale,
                          random_.Range(8.0f, 13.5f) * scale, Gray(random_.Range(0.030f, 0.085f)), random_.Range(0.70f, 0.92f));
        p.drag = 2.3f;
        p.buoyancy = 1.1f;
        p.heat = random_.Range(0.30f, 0.75f);
        p.cooling = 1.1f;
        p.fadeIn = 0.12f;
        p.spin = random_.Range(-0.35f, 0.35f);
        p.softness = 3.0f * scale;
    }
    Sparks(at, drift, {0, 0.25f, 0}, static_cast<int>(44.0f * scale), 78.0f * scale, 1.5f);
    for (int i = 0; i < static_cast<int>(9.0f * scale); ++i) {
        AddChunk(at, drift + random_.Direction() * random_.Range(14.0f, 42.0f) * scale, {random_.Range(0.04f, 0.13f), random_.Range(0.01f, 0.03f), random_.Range(0.05f, 0.16f)},
                 PackColor({0.35f, 0.22f, 0.12f}, 0.55f), random_.Range(1.8f, 3.6f), 0.35f);
    }
}

void Effects::GroundExplosion(const Vec3d& at, const Vec3& drift, float scale) {
    AirExplosion(at + Vec3d{0, 1.2 * scale, 0}, drift * 0.12f + Vec3{0, 4.0f, 0}, scale * 0.92f);
    for (int i = 0; i < static_cast<int>(26.0f * scale); ++i) {
        const float a = random_.Range(0.0f, 2.0f * kPiF), cone = random_.Range(0.05f, 0.62f);
        const Vec3 d{std::cos(a) * cone, 1.0f, std::sin(a) * cone};
        Particle& p = Add(ParticleKind::Dust, at, drift * 0.08f + d * (random_.Range(8.0f, 24.0f) * std::sqrt(scale)), random_.Range(1.5f, 3.4f), 0.7f * scale, random_.Range(3.6f, 6.0f) * scale,
                          kDirt * random_.Range(0.55f, 1.15f), 0.92f);
        p.gravity = 8.0f;
        p.drag = 0.75f;
    }
    for (int i = 0; i < static_cast<int>(16.0f * scale); ++i) {
        const float a = random_.Range(0.0f, 2.0f * kPiF);
        Particle& p = Add(ParticleKind::Dust, at, Vec3{std::cos(a), 0.12f, std::sin(a)} * (random_.Range(7.0f, 15.0f) * scale), random_.Range(2.5f, 5.0f), 1.1f * scale, random_.Range(5.0f, 8.0f) * scale, kDirt * 1.5f, 0.55f);
        p.drag = 2.2f;
    }
    for (int i = 0; i < static_cast<int>(24.0f * scale); ++i) {
        AddChunk(at, random_.Direction() * random_.Range(3.0f, 10.0f) + Vec3{0, random_.Range(8.0f, 22.0f), 0}, {random_.Range(0.05f, 0.17f), random_.Range(0.05f, 0.12f), random_.Range(0.05f, 0.17f)}, PackColor(kDirt * 0.6f, 0.0f),
                 random_.Range(1.6f, 3.4f), 0.15f);
    }
    AddScorch(at, 5.5f * scale);
}

void Effects::WaterColumn(const Vec3d& at, const Vec3& drift, float scale) {
    const Vec3d base{at.x, 0.2, at.z};
    const Vec3 slide{drift.x * 0.10f, 0.0f, drift.z * 0.10f};
    const float up = std::sqrt(scale);
    for (int i = 0; i < static_cast<int>(30.0f * scale) + 4; ++i) {
        const float a = random_.Range(0.0f, 2.0f * kPiF), cone = random_.Range(0.0f, 0.16f);
        Particle& p = Add(ParticleKind::Spray, base, slide + Vec3{std::cos(a) * cone, 1.0f, std::sin(a) * cone} * (random_.Range(9.0f, 27.0f) * up), random_.Range(1.5f, 3.1f) * std::min(up, 1.2f), 0.55f * scale + 0.15f,
                          random_.Range(1.9f, 3.6f) * scale + 0.3f, kSpray, 0.88f);
        p.gravity = 9.8f;
        p.drag = 0.28f;
        p.softness = 0.6f * scale;
    }
    for (int i = 0; i < static_cast<int>(20.0f * scale) + 2; ++i) {
        const float a = random_.Range(0.0f, 2.0f * kPiF);
        Particle& p = Add(ParticleKind::Spray, base, slide + Vec3{std::cos(a) * 0.72f, random_.Range(0.5f, 1.1f), std::sin(a) * 0.72f} * (random_.Range(6.0f, 13.0f) * up), random_.Range(0.9f, 1.9f) * std::min(up, 1.2f), 0.45f * scale + 0.1f,
                          random_.Range(1.4f, 2.8f) * scale + 0.2f, kSpray, 0.72f);
        p.gravity = 9.8f;
        p.drag = 0.4f;
        p.softness = 0.5f * scale;
    }
    for (int i = 0; i < static_cast<int>(9.0f * scale); ++i) {
        Particle& p = Add(ParticleKind::Smoke, base + Vec3d{0, 1.5 * scale, 0}, slide + random_.Direction() * (3.5f * scale) + Vec3{0, 3.0f * scale, 0}, random_.Range(3.5f, 6.5f), 2.6f * scale, random_.Range(7.0f, 11.0f) * scale, {0.80f, 0.83f, 0.86f}, 0.26f);
        p.drag = 1.6f;
        p.fadeIn = 0.3f;
        p.softness = 3.0f * scale;
    }
    for (int i = 0; i < static_cast<int>(28.0f * scale) + 4; ++i) {
        const Vec3 d = Normalize(random_.Direction() + Vec3{0, 1.7f, 0});
        Particle& p = Add(ParticleKind::Streak, base, slide + d * (random_.Range(7.0f, 24.0f) * up), random_.Range(0.8f, 2.0f), 0.045f, 0.030f, {2.9f, 3.0f, 3.1f}, 0.9f);
        p.gravity = 9.8f;
        p.drag = 0.2f;
        p.length = 0.030f;
    }
    AddFoam(base, 3.6f * scale + 0.4f, 5.0f + 13.0f * std::min(scale, 1.4f));
}

void Effects::Consume(const Simulation& simulation, const std::vector<SimEvent>& events, double age) {
    bornAge_ = static_cast<float>(age);
    const Vec3d player = simulation.Player().Position();
    const auto aircraftVelocity = [&](const SimEvent& e) { return Vec3(e.velocity); };
    for (const SimEvent& e : events) {
        const float distance = static_cast<float>(Distance(e.position, player));
        const Vec3 velocity = aircraftVelocity(e);
        switch (e.type) {
        case EventType::Muzzle: {
            if (distance > 2500.0f) break;
            const Vec3d at = e.position + Vec3d(e.normal) * 0.12;
            Particle& p = Add(ParticleKind::Flash, at, velocity, random_.Range(0.030f, 0.045f), random_.Range(0.42f, 0.66f), 0.8f, Vec3{30.0f, 18.5f, 8.0f} * random_.Range(0.7f, 1.2f), 1.0f);
            p.drag = 0.0f;
            p.softness = 0.08f;
            Particle& flame = Add(ParticleKind::Streak, at + Vec3d(e.normal) * 0.18, velocity, 0.030f, 0.10f, 0.06f, {30.0f, 15.0f, 4.0f}, 1.0f);
            flame.drag = 0.0f;
            flame.length = -random_.Range(0.22f, 0.42f);     // Negative values store a fixed length along the bore.
            flame.softness = 0.08f;
            if (e.aircraft == kPlayer) {
                shake_ += 0.045f;
                if (lights_.size() < 5) AddLight(at, {26.0f, 16.0f, 7.0f}, 7.0f, 0.045f);
            }
            if (random_.Chance(0.5f)) {
                Particle& smoke = Add(ParticleKind::Smoke, at, velocity * 0.86f, 0.45f, 0.10f, 0.55f, Gray(0.5f), 0.20f);
                smoke.drag = 5.0f;
            }
            break;
        }
        case EventType::Casing:
            if (distance < 400.0f) AddChunk(e.position, velocity, {0.011f, 0.011f, 0.046f}, PackColor({0.72f, 0.47f, 0.17f}, 1.0f), 1.9f, 0.5f);
            break;
        case EventType::RoundHit: {
            Particle& flash = Add(ParticleKind::Flash, e.position, velocity, 0.055f, 0.65f, 1.1f, {34.0f, 25.0f, 13.0f}, 1.0f);
            flash.drag = 0.0f;
            flash.softness = 0.2f;
            Sparks(e.position, velocity, e.normal, 9, 34.0f, 0.42f);
            Particle& puff = Add(ParticleKind::Smoke, e.position, velocity * 0.72f, 0.75f, 0.22f, 1.25f, Gray(0.30f), 0.55f);
            puff.drag = 3.5f;
            for (int i = 0; i < 3; ++i) {
                AddChunk(e.position, velocity * 0.9f + e.normal * random_.Range(3.0f, 11.0f) + random_.Direction() * 5.0f, {random_.Range(0.02f, 0.07f), 0.004f, random_.Range(0.03f, 0.09f)}, PackColor({0.62f, 0.62f, 0.60f}, 1.0f),
                         random_.Range(1.0f, 2.4f), 1.6f);
            }
            if (e.aircraft == kPlayer) shake_ += 0.32f;
            break;
        }
        case EventType::RoundGround:
            for (int i = 0; i < 4; ++i) {
                Particle& p = Add(ParticleKind::Dust, e.position, e.normal * random_.Range(2.0f, 7.5f) + random_.Direction() * 1.2f, random_.Range(0.6f, 1.3f), 0.18f, random_.Range(0.9f, 1.6f), kDirt * 1.2f, 0.7f);
                p.gravity = 5.0f;
            }
            break;
        case EventType::RoundWater:
            for (int i = 0; i < 7; ++i) {
                Particle& p = Add(ParticleKind::Spray, {e.position.x, 0.1, e.position.z}, Vec3{random_.Range(-0.7f, 0.7f), random_.Range(4.0f, 11.0f), random_.Range(-0.7f, 0.7f)}, random_.Range(0.6f, 1.15f), 0.20f, random_.Range(0.7f, 1.15f), kSpray, 0.85f);
                p.gravity = 9.8f;
                p.drag = 0.4f;
            }
            if (random_.Chance(0.25f)) AddFoam(e.position, 1.0f, 3.0f);
            break;
        case EventType::RoundStructure:
            Sparks(e.position, {}, e.normal, 5, 22.0f, 0.35f);
            for (int i = 0; i < 3; ++i) Add(ParticleKind::Dust, e.position, e.normal * random_.Range(1.0f, 4.0f) + random_.Direction(), 1.0f, 0.15f, 1.0f, {0.36f, 0.33f, 0.29f}, 0.6f);
            break;
        case EventType::RocketLaunch: {
            const Vec3 back = -e.normal;
            Add(ParticleKind::Flash, e.position + Vec3d(back) * 0.7, velocity, 0.10f, 1.3f, 2.0f, {36.0f, 21.0f, 8.0f}, 1.0f).drag = 0.0f;
            for (int i = 0; i < 9; ++i) {
                Particle& p = Add(ParticleKind::Smoke, e.position + Vec3d(back) * 0.7, velocity * 0.80f + back * random_.Range(4.0f, 22.0f) + random_.Direction() * 2.0f, random_.Range(0.9f, 1.9f), 0.25f, random_.Range(1.5f, 2.4f), Gray(0.62f), 0.5f);
                p.drag = 2.6f;
            }
            if (e.aircraft == kPlayer) shake_ += 0.22f;
            break;
        }
        case EventType::Explosion:
            AirExplosion(e.position, velocity * 0.75f, 0.85f * e.magnitude);
            shake_ += 2.4f * std::exp(-distance / 70.0f);
            break;
        case EventType::GroundExplosion:
            GroundExplosion(e.position, velocity, 0.85f * e.magnitude);
            shake_ += 2.4f * std::exp(-distance / 70.0f);
            break;
        case EventType::WaterExplosion:
            WaterColumn(e.position, velocity, 1.35f * e.magnitude);
            Add(ParticleKind::Flash, e.position, {}, 0.09f, 7.0f, 10.0f, {40.0f, 28.0f, 15.0f}, 1.0f);
            shake_ += 1.6f * std::exp(-distance / 70.0f);
            break;
        case EventType::SectionLost:
        case EventType::Breakup: {
            const bool whole = e.type == EventType::Breakup;
            const int fragments = whole ? 46 : 18;
            for (int i = 0; i < fragments; ++i) {
                AddChunk(e.position + Vec3d(random_.Direction()) * 0.8, velocity * 0.94f + random_.Direction() * random_.Range(3.0f, 19.0f), {random_.Range(0.03f, 0.20f), random_.Range(0.004f, 0.012f), random_.Range(0.05f, 0.30f)},
                         PackColor(random_.Chance(0.5f) ? Vec3{0.60f, 0.60f, 0.58f} : Vec3{0.10f, 0.11f, 0.08f}, random_.Chance(0.6f) ? 1.0f : 0.0f), random_.Range(2.5f, 6.0f), 1.1f);
            }
            Sparks(e.position, velocity, {0, 0.3f, 0}, whole ? 30 : 20, 38.0f, 0.8f);
            for (int i = 0; i < (whole ? 12 : 7); ++i) SmokePuff(e.position, velocity * 0.7f + random_.Direction() * 5.0f, 0.75f, 0.8f, random_.Range(2.0f, 4.5f), 0.65f, 0.35f);
            if (e.aircraft == kPlayer) shake_ += 1.5f;
            break;
        }
        case EventType::WreckGround:
            if (e.magnitude > 0.35f) {
                GroundExplosion(e.position, velocity, 0.7f + 0.75f * e.magnitude);
                sources_.push_back({e.position, 55.0f, 55.0f, 0.75f + 0.5f * e.magnitude, 0.0f, false});
            } else {
                for (int i = 0; i < 14; ++i) Add(ParticleKind::Dust, e.position, velocity * 0.25f + random_.Direction() * 4.0f + Vec3{0, 3.0f, 0}, random_.Range(1.5f, 3.0f), 0.6f, random_.Range(2.5f, 4.5f), kDirt * 1.4f, 0.6f);
                sources_.push_back({e.position, 30.0f, 30.0f, 0.35f, 0.0f, false});
            }
            shake_ += 2.0f * std::exp(-distance / 90.0f);
            break;
        case EventType::WreckWater:
            WaterColumn(e.position, velocity, 0.7f + 1.25f * e.magnitude);
            if (e.magnitude > 0.5f) sources_.push_back({{e.position.x, 0.3, e.position.z}, 16.0f, 16.0f, 0.5f, 0.0f, true});
            shake_ += 1.5f * std::exp(-distance / 90.0f);
            break;
        case EventType::DebrisGround:
            for (int i = 0; i < static_cast<int>(8.0f * e.magnitude) + 2; ++i) {
                Particle& p = Add(ParticleKind::Dust, e.position, velocity * 0.15f + random_.Direction() * 3.0f + Vec3{0, 3.5f * e.magnitude, 0}, random_.Range(1.0f, 2.6f), 0.4f, random_.Range(1.6f, 3.4f) * (0.6f + e.magnitude), kDirt * 1.3f, 0.65f);
                p.gravity = 2.0f;
            }
            Sparks(e.position, velocity * 0.4f, e.normal, 5, 18.0f, 0.5f);
            break;
        case EventType::DebrisWater:
            if (e.magnitude > 0.3f) WaterColumn(e.position, velocity, 0.38f * e.magnitude);
            else {
                for (int i = 0; i < 4; ++i) {
                    Particle& p = Add(ParticleKind::Spray, e.position, Vec3{random_.Range(-1.0f, 1.0f), random_.Range(2.5f, 7.0f), random_.Range(-1.0f, 1.0f)}, 0.8f, 0.15f, 0.7f, kSpray, 0.8f);
                    p.gravity = 9.8f;
                }
            }
            break;
        case EventType::TireSmoke:
            for (int i = 0; i < 3; ++i) {
                Particle& p = Add(ParticleKind::Smoke, e.position, velocity * 0.22f + random_.Direction() * 0.9f + Vec3{0, 0.8f, 0}, random_.Range(0.8f, 1.7f), 0.20f, random_.Range(1.3f, 2.2f), {0.66f, 0.67f, 0.70f}, 0.30f + 0.45f * e.magnitude);
                p.drag = 2.0f;
            }
            break;
        case EventType::Scrape:
            Sparks(e.position, velocity * 0.7f, Vec3{0, 0.5f, 0}, 4 + static_cast<int>(12.0f * e.magnitude), 14.0f, 0.55f);
            for (int i = 0; i < 2; ++i) Add(ParticleKind::Dust, e.position, velocity * 0.25f + random_.Direction() * 1.5f + Vec3{0, 1.5f, 0}, random_.Range(1.0f, 2.2f), 0.4f, 2.6f, kDirt * 1.6f, 0.45f);
            if (e.aircraft == kPlayer) shake_ += 0.25f * e.magnitude;
            break;
        case EventType::EngineOut:
            for (int i = 0; i < 10; ++i) SmokePuff(e.position, velocity * 0.85f + random_.Direction() * 3.0f, 0.9f, 0.6f, random_.Range(2.0f, 4.0f), 0.8f, 0.7f);
            Sparks(e.position, velocity, {0, 0.6f, 0}, 16, 22.0f, 0.7f);
            break;
        case EventType::TreeStrike:
            for (int i = 0; i < 26; ++i) {
                AddChunk(e.position, velocity * 0.35f + random_.Direction() * 7.0f, {random_.Range(0.03f, 0.09f), 0.003f, random_.Range(0.04f, 0.12f)}, PackColor({0.09f, 0.14f, 0.04f}, 0.0f), random_.Range(2.0f, 4.0f), 2.4f);
            }
            shake_ += 1.0f * std::exp(-distance / 30.0f);
            break;
        case EventType::Destroyed: break;
        }
    }
    bornAge_ = 0.0f;
}

int Effects::Follow(Trail& trail, const Vec3d& position, float spacing, float dt, Samples& samples) {
    const double distance = Distance(trail.last, position);
    if (!trail.active || distance > 90.0) {
        trail = {position, 0.0f, true};
        return 0;
    }
    int count = 0;
    double along = spacing - trail.debt;
    const Vec3 stretch = distance > 1e-6 ? Vec3((position - trail.last) / distance) * (spacing * 0.62f) : Vec3{};
    while (along <= distance && count < static_cast<int>(samples.size())) {
        const double t = along / distance;
        samples[static_cast<size_t>(count++)] = {Lerp(trail.last, position, t), static_cast<float>(1.0 - t) * dt, stretch};
        along += spacing;
    }
    trail.debt = static_cast<float>(std::fmod(trail.debt + distance, spacing));
    trail.last = position;
    return count;
}

void Effects::EmitAircraft(const Aircraft& a, double alpha, float dt) {
    const size_t first = static_cast<size_t>(a.id) * 4;
    if (!a.Present()) {
        for (size_t i = 0; i < 4; ++i) trails_[first + i].active = false;
        return;
    }
    const Pose pose = Interpolate(a.previousPose, a.flight.pose, alpha);
    const Vec3 velocity(a.Velocity());
    Samples samples;
    const bool falling = a.life == LifeState::Falling;
    for (int e = 0; e < a.spec->engines; ++e) {
        const Part part = e == 0 ? Part::EngineLeft : Part::EngineRight;
        if (a.flight.health.Lost(part)) {
            trails_[first + static_cast<size_t>(e)].active = false;
            continue;
        }
        const double health = a.Fraction(part);
        const Vec3d source = pose.ToWorld(a.spec->propeller[static_cast<size_t>(e)] + Vec3d{0.0, 0.28, a.spec->engines == 2 ? 1.5 : 1.7});
        Trail& trail = trails_[first + static_cast<size_t>(e)];
        if (health >= 0.6) {
            trail.active = false;
            continue;
        }
        // A dead engine keeps burning for a while before the fire dies down.
        float& out = engineOut_[static_cast<size_t>(a.id) * 2 + static_cast<size_t>(e)];
        out = health > 0.0 ? 0.0f : out + dt;
        const float fire = health > 0.0 ? 0.34f : 0.85f * Saturate(1.0f - out / 13.0f);
        const bool dense = health < 0.25 && (health > 0.0 || out < 13.0f);
        const int n = Follow(trail, source, dense ? 0.95f : 1.2f, dt, samples);
        // Moderate damage smokes in bursts, heavy damage continuously.
        const double pulse = std::sin(time_ * 2.3 + a.id * 1.7) + 0.6 * std::sin(time_ * 5.1 + a.id);
        const float amount = static_cast<float>(Saturate((0.6 - health) / 0.35));
        // The bursts swell and fade instead of switching on and off.
        const float burst = health > 0.0 ? static_cast<float>(SmoothStep(0.15 - 1.3 * amount, 0.75 - 1.1 * amount, pulse)) : 1.0f;
        for (int i = 0; i < n; ++i) {
            if (!dense && burst < 0.04f) continue;
            const Sample& sample = samples[static_cast<size_t>(i)];
            bornAge_ = sample.age;
            const Vec3 drift = velocity * 0.05f + random_.Direction() * 0.7f;
            if (dense) {
                SmokePuff(sample.position, drift, 0.94f, random_.Range(0.72f, 1.00f), random_.Range(4.5f, 7.5f), 0.86f, 0.0f).stretch = sample.stretch;
                if (random_.Chance(fire + 0.3f * static_cast<float>(pulse) * (fire > 0.2f ? 1.0f : 0.0f))) {
                    Particle& f = Add(ParticleKind::Flame, sample.position, velocity * 0.86f, random_.Range(0.10f, 0.20f) * (health > 0.0 ? 1.0f : 1.4f), 0.35f, 0.85f, Gray(0.05f), 0.9f);
                    f.heat = 1.1f;
                    f.cooling = 3.0f;
                    f.drag = 2.0f;
                    f.stretch = sample.stretch;
                }
            } else {
                SmokePuff(sample.position, drift, health > 0.0 ? 0.35f : 0.72f, random_.Range(0.46f, 0.62f), random_.Range(2.6f, 4.4f), (0.34f + 0.34f * amount) * burst, 0.0f).stretch = sample.stretch;
            }
        }
    }
    // Fire and black smoke behind a falling wreck
    Trail& body = trails_[first + 2];
    if (falling) {
        const int n = Follow(body, pose.ToWorld({0.0, 0.2, 0.6}), 1.15f, dt, samples);
        for (int i = 0; i < n; ++i) {
            const Vec3d& at = samples[static_cast<size_t>(i)].position;
            bornAge_ = samples[static_cast<size_t>(i)].age;
            SmokePuff(at, velocity * 0.08f + random_.Direction(), 0.97f, random_.Range(1.0f, 1.5f), random_.Range(6.0f, 11.0f), 0.90f, 0.5f).stretch = samples[static_cast<size_t>(i)].stretch;
            Particle& f = Add(ParticleKind::Flame, at, velocity * 0.80f + random_.Direction() * 1.5f, random_.Range(0.18f, 0.38f), 0.7f, 1.7f, Gray(0.04f), 0.95f);
            f.heat = 1.2f;
            f.cooling = 2.2f;
            f.drag = 2.5f;
            f.stretch = samples[static_cast<size_t>(i)].stretch;
        }
        bornAge_ = 0.0f;
        if (random_.Chance(dt * 14.0f)) AddLight(pose.position, {160.0f, 78.0f, 24.0f}, 40.0f, 0.12f);
    } else {
        body.active = false;
    }
    // Fuel vapor from a damaged wing and condensation at the wing tips in hard turns
    Trail& vapor = trails_[first + 3];
    const double load = std::abs(a.flight.loadFactor);
    const bool condensation = load > 4.0 && a.flight.airspeed > 75.0;
    const bool leakLeft = a.Fraction(Part::WingLeft) < 0.55 && !a.flight.health.Lost(Part::WingLeft), leakRight = a.Fraction(Part::WingRight) < 0.55 && !a.flight.health.Lost(Part::WingRight);
    if (condensation || leakLeft || leakRight) {
        const int n = Follow(vapor, pose.position, 1.5f, dt, samples);
        for (int i = 0; i < n; ++i) {
            const Vec3d center = samples[static_cast<size_t>(i)].position;
            bornAge_ = samples[static_cast<size_t>(i)].age;
            for (const double side : {-1.0, 1.0}) {
                if (a.flight.health.Lost(side < 0 ? Part::WingLeft : Part::WingRight)) continue;
                if (condensation) {
                    Particle& p = Add(ParticleKind::Vapor, center + pose.orientation.Rotate({side * a.spec->span * 0.49, 0.06, 0.55}), velocity * 0.02f, 0.95f, 0.13f, 0.34f, {0.85f, 0.88f, 0.92f}, 0.20f * static_cast<float>(Saturate((load - 4.0) / 1.6)));
                    p.softness = 0.3f;
                    p.stretch = samples[static_cast<size_t>(i)].stretch;
                }
                if (side < 0 ? leakLeft : leakRight) {
                    Particle& p = Add(ParticleKind::Vapor, center + pose.orientation.Rotate({side * a.spec->span * 0.26, 0.0, 1.0}), velocity * 0.03f, random_.Range(1.6f, 2.6f), 0.14f, 0.95f, {0.80f, 0.82f, 0.84f}, 0.24f);
                    p.softness = 0.3f;
                    p.stretch = samples[static_cast<size_t>(i)].stretch;
                }
            }
        }
    } else {
        vapor.active = false;
    }
    bornAge_ = 0.0f;
    // Faint exhaust while idling on the ground
    if (a.flight.onGround && a.flight.engine[0].rpm > 100.0 && random_.Chance(dt * 16.0f)) {
        const double side = random_.Chance(0.5f) ? 1.0 : -1.0;
        Particle& p = Add(ParticleKind::Smoke, pose.ToWorld({side * 0.60, 0.05, -0.72}), velocity + Vec3(pose.orientation.Rotate({side * 0.5, 0.2, 7.0})), 0.9f, 0.09f, 0.75f, {0.40f, 0.43f, 0.48f}, 0.16f);
        p.drag = 2.5f;
    }
}

void Effects::EmitDebris(const Simulation& simulation, double alpha, float dt) {
    Samples samples;
    const auto& pieces = simulation.Weapons().DebrisPieces();
    for (size_t i = 0; i < pieces.size(); ++i) {
        const Debris& d = pieces[i];
        Trail& trail = debrisTrails_[i];
        if (!d.alive || d.settled || d.inWater || d.heat < 0.12) {
            trail.active = false;
            continue;
        }
        const bool major = d.section != Section::Shard;
        const int n = Follow(trail, Lerp(d.previousPose.position, d.pose.position, alpha), major ? 1.2f : 2.6f, dt, samples);
        const float heat = static_cast<float>(d.heat);
        for (int k = 0; k < n; ++k) {
            const Vec3 v(d.velocity);
            const Vec3d& at = samples[static_cast<size_t>(k)].position;
            bornAge_ = samples[static_cast<size_t>(k)].age;
            SmokePuff(at, v * 0.06f + random_.Direction() * 0.6f, 0.92f, major ? 0.60f : 0.24f, random_.Range(2.2f, 4.6f) * (major ? 1.0f : 0.5f), 0.70f * heat + 0.1f, 0.3f * heat).stretch = samples[static_cast<size_t>(k)].stretch;
            if (major && random_.Chance(0.7f * heat)) {
                Particle& f = Add(ParticleKind::Flame, at, v * 0.8f, random_.Range(0.14f, 0.28f), 0.38f, 1.0f, Gray(0.04f), 0.9f);
                f.heat = 0.7f + 0.5f * heat;
                f.cooling = 2.6f;
            }
        }
        bornAge_ = 0.0f;
    }
}

void Effects::EmitRockets(const Simulation& simulation, double alpha, float dt) {
    Samples samples;
    const auto& rockets = simulation.Weapons().Rockets();
    for (size_t i = 0; i < rockets.size(); ++i) {
        const Rocket& r = rockets[i];
        Trail& trail = rocketTrails_[i];
        if (!r.alive) {
            trail.active = false;
            continue;
        }
        const Vec3d back = -r.orientation.Forward(), at = Lerp(r.previous, r.position, alpha) + back * 0.62;
        const bool burning = r.age < static_cast<float>(kRocketBoostTime);
        const int n = Follow(trail, at, burning ? 0.72f : 4.0f, dt, samples);
        for (int k = 0; k < n; ++k) {
            bornAge_ = samples[static_cast<size_t>(k)].age;
            Particle& p = Add(ParticleKind::Smoke, samples[static_cast<size_t>(k)].position, Vec3(r.velocity) * 0.03f + random_.Direction() * 0.45f, burning ? random_.Range(2.6f, 5.4f) : 1.4f, burning ? 0.34f : 0.26f, burning ? random_.Range(1.9f, 3.1f) : 1.0f, Gray(0.70f), burning ? 0.66f : 0.24f);
            p.heat = burning ? 1.0f : 0.0f;
            p.cooling = 38.0f;
            p.drag = 2.4f;
            p.stretch = samples[static_cast<size_t>(k)].stretch;
        }
        bornAge_ = 0.0f;
        if (burning) {
            Particle& glow = Add(ParticleKind::Flash, at, Vec3(r.velocity), 0.030f, 1.25f, 1.45f, {30.0f, 16.0f, 6.0f}, 1.0f);
            glow.drag = 0.0f;
            Particle& jet = Add(ParticleKind::Streak, at + back * 0.45, Vec3(r.velocity), 0.030f, 0.13f, 0.09f, {50.0f, 28.0f, 10.0f}, 1.0f);
            jet.drag = 0.0f;
            jet.length = -0.55f;
        }
    }
}

void Effects::EmitSurf(const Simulation& simulation, float dt) {
    if (rocks_.empty()) {
        const Terrain& terrain = simulation.Environment().terrain;
        constexpr double kStep = 14.0;
        for (double north = -2600.0; north < 8300.0; north += kStep) {
            for (double east = -3400.0; east < 3900.0; east += kStep) {
                const Vec3d p = FromEna(east, north, 0.0);
                const double h = terrain.Height(p.x, p.z);
                if (h < -4.5 || h > 0.2) continue;
                const Vec3d n = terrain.Normal(p.x, p.z);
                const Vec3 seaward = Normalize(Vec3{static_cast<float>(n.x), 0.0f, static_cast<float>(n.z)});
                if (terrain.Height(p.x - seaward.x * 17.0, p.z - seaward.z * 17.0) > 9.0) rocks_.push_back({p, seaward});
            }
        }
        if (rocks_.empty()) return;
    }
    const Vec3d viewer = simulation.Player().Position();
    for (const Shore& shore : rocks_) {
        const double distance = Distance(shore.position, viewer);
        if (distance > 1700.0 || !random_.Chance(dt / 4.5f)) continue;
        // Distant bursts consist of fewer and larger puffs.
        const bool near = distance < 750.0;
        const float strength = random_.Range(0.45f, 1.0f) * random_.Range(0.7f, 1.3f), up = std::sqrt(strength);
        const Vec3 aside{-shore.seaward.z, 0.0f, shore.seaward.x};
        const Vec3d origin = shore.position + Vec3d(aside) * random_.Range(-7.0, 7.0) + Vec3d{0, 0.2, 0};
        for (int i = 0; i < (near ? 13 : 4); ++i) {
            // The curtain is highest in the middle of the wave front.
            const float offset = random_.Range(-1.0f, 1.0f), rise = random_.Range(3.0f, 12.0f) * (1.0f - 0.6f * std::abs(offset)) * up;
            const Vec3 velocity = Vec3{0, rise, 0} + shore.seaward * random_.Range(-1.0f, 3.2f) + aside * (offset * 2.8f);
            Particle& p = Add(ParticleKind::Spray, origin + Vec3d(aside) * (offset * 5.0), velocity, random_.Range(1.0f, 1.9f) * up, 0.4f * up, random_.Range(1.5f, 3.2f) * up * (near ? 1.0f : 1.7f), kSpray, near ? 0.40f : 0.55f);
            p.gravity = 8.5f;
            p.drag = 0.6f;
            p.fadeIn = 0.15f;
            p.softness = 1.2f;
            p.stretch = Normalize(velocity) * (random_.Range(0.5f, 1.5f) * up);
        }
        for (int i = 0; i < (near ? 12 : 0); ++i) {
            const Vec3 velocity = Vec3{0, random_.Range(5.0f, 14.0f) * up, 0} + shore.seaward * random_.Range(-1.0f, 6.0f) + aside * random_.Range(-5.0f, 5.0f);
            Particle& p = Add(ParticleKind::Streak, origin + Vec3d(aside) * random_.Range(-4.0, 4.0), velocity, random_.Range(0.8f, 1.7f), 0.05f, 0.03f, {2.4f, 2.5f, 2.6f}, 0.7f);
            p.gravity = 9.8f;
            p.drag = 0.2f;
            p.length = 0.03f;
        }
        Particle& mist = Add(ParticleKind::Smoke, origin + Vec3d{0, 1.5, 0}, shore.seaward * 1.2f + Vec3{0, 1.6f, 0}, random_.Range(2.2f, 3.8f), 2.0f * up, random_.Range(6.0f, 9.0f) * up, {0.80f, 0.83f, 0.86f}, 0.15f);
        mist.fadeIn = 0.4f;
        mist.softness = 3.0f;
    }
}

void Effects::Advance(const World& world, double step) {
    const auto dt = static_cast<float>(step);
    if (dt <= 0.0f) return;
    time_ += step;
    const Vec3 wind(geo::kWind);
    for (size_t i = 0; i < particles_.size();) {
        Particle& p = particles_[i];
        p.age += dt;
        if (p.age >= p.life) {
            p = particles_.back();
            particles_.pop_back();
            continue;
        }
        if (p.drag > 0.0f) p.velocity += (wind - p.velocity) * (1.0f - std::exp(-p.drag * dt));
        p.velocity.y += (p.buoyancy - p.gravity) * dt;
        p.position += Vec3d(p.velocity) * step;
        ++i;
    }
    for (size_t i = 0; i < chunks_.size();) {
        Chunk& c = chunks_[i];
        c.age += dt;
        if (c.age >= c.life) {
            chunks_[i] = chunks_.back();
            chunks_.pop_back();
            continue;
        }
        c.velocity += (wind - c.velocity) * (1.0f - std::exp(-c.drag * dt));
        c.velocity.y -= static_cast<float>(kGravity) * dt;
        c.position += Vec3d(c.velocity) * step;
        c.orientation = (c.orientation * Quat::FromRotationVector(c.omega * dt)).Normalized();
        const double ground = world.terrain.Height(c.position);
        if (c.position.y < std::max(ground, 0.0)) {
            if (ground < 0.0) {
                c.age = c.life;
            } else {
                c.position.y = ground + 0.01;
                c.velocity = {c.velocity.x * 0.45f, std::abs(c.velocity.y) * 0.28f, c.velocity.z * 0.45f};
                c.omega = c.omega * 0.4f;
            }
        }
        ++i;
    }
    for (Light& light : lights_) light.age += dt;
    std::erase_if(lights_, [](const Light& l) { return l.age >= l.life; });
    for (Mark& m : foam_) {
        m.age += dt;
        m.position += geo::kWind * (0.12 * step);
    }
    std::erase_if(foam_, [](const Mark& m) { return m.age >= m.life; });
}

void Effects::Emit(const Simulation& simulation, double alpha, double step) {
    const auto dt = static_cast<float>(step);
    if (dt <= 0.0f) return;
    for (const Aircraft& a : simulation.AllAircraft()) EmitAircraft(a, alpha, dt);
    EmitDebris(simulation, alpha, dt);
    EmitRockets(simulation, alpha, dt);
    EmitSurf(simulation, dt);
    for (Source& s : sources_) {
        s.remaining -= dt;
        const float strength = Saturate(s.remaining / std::max(s.total * 0.4f, 1.0f));
        s.debt += dt * (s.water ? 3.0f : 7.0f) * (0.35f + 0.65f * strength);
        while (s.debt >= 1.0f) {
            s.debt -= 1.0f;
            const Vec3d at = s.position + Vec3d{random_.Range(-1.4, 1.4) * s.scale, 0.6 * s.scale, random_.Range(-1.4, 1.4) * s.scale};
            Particle& p = Add(ParticleKind::Smoke, at, Vec3{random_.Range(-0.6f, 0.6f), random_.Range(2.5f, 4.5f), random_.Range(-0.6f, 0.6f)}, random_.Range(8.0f, 14.0f), 1.3f * s.scale, random_.Range(7.0f, 11.0f) * s.scale, Gray(s.water ? 0.10f : 0.035f),
                              (s.water ? 0.45f : 0.82f) * (0.4f + 0.6f * strength));
            p.buoyancy = 1.9f;
            p.drag = 0.8f;
            p.fadeIn = 0.35f;
            if (!s.water && random_.Chance(0.4f + strength)) {
                for (int i = 0; i < 2; ++i) {
                    Particle& f = Add(ParticleKind::Flame, at - Vec3d{0, 0.4 * s.scale, 0}, Vec3{random_.Range(-0.5f, 0.5f), random_.Range(2.0f, 5.0f), random_.Range(-0.5f, 0.5f)}, random_.Range(0.5f, 0.95f), 0.9f * s.scale, 1.7f * s.scale, Gray(0.04f), 0.9f);
                    f.heat = 0.8f + 0.4f * strength;
                    f.cooling = 1.2f;
                    f.buoyancy = 4.0f;
                }
            }
        }
    }
    std::erase_if(sources_, [](const Source& s) { return s.remaining <= 0.0f; });
}

void Effects::Fill(SceneView& scene, const Simulation& simulation, double alpha) const {
    const Vec3d camera = scene.camera.position;
    const Vec3 forward = scene.camera.orientation.Forward();
    for (const Particle& p : particles_) {
        const Vec3 relative(p.position - camera);
        const float t = p.age / p.life, ease = 1.0f - (1.0f - t) * (1.0f - t), size = Lerp(p.startSize, p.endSize, p.kind == ParticleKind::Streak ? t : ease);
        const float depth = Dot(relative, forward);
        if (depth < -size * 1.5f || size < 0.00045f * depth) continue;
        ParticleView v;
        v.position = relative;
        v.size = size;
        v.color = p.color;
        const bool light = p.kind == ParticleKind::Flash || p.kind == ParticleKind::Streak;
        const float in = light ? 1.0f : Saturate((p.age + 0.005f) / std::max(p.fadeIn, 1e-3f));
        v.alpha = p.alpha * in * (light ? 1.0f - t * t : std::pow(1.0f - t, p.kind == ParticleKind::Smoke ? 1.15f : 0.8f));
        v.rotation = p.rotation + p.spin * p.age;
        v.heat = p.kind == ParticleKind::Streak ? p.heat : p.heat * std::max(1.0f - p.age * p.cooling, 0.0f);
        v.seed = p.seed;
        v.softness = p.softness;
        v.kind = p.kind;
        if (p.kind == ParticleKind::Streak) {
            v.stretch = p.length < 0.0f ? Normalize(p.velocity, Vec3{0, 0, -1}) * (-p.length * 0.5f) : p.velocity * (p.length * 0.5f);
            // Thin streaks keep a visible width at a distance.
            v.size = std::max(size, depth * 0.0009f);
        } else {
            v.stretch = p.stretch;
        }
        scene.particles.push_back(v);
    }

    // Tracer rounds follow the simulated projectiles exactly.
    for (const Round& r : simulation.Weapons().Rounds()) {
        if (!r.alive || !r.tracer) continue;
        const Vec3d head = Lerp(r.previous, r.position, alpha);
        const Vec3 direction = Normalize(Vec3(r.velocity));
        const float reach = std::min(static_cast<float>(Length(r.velocity)) * 0.0125f, r.age * static_cast<float>(Length(r.velocity)));
        const Vec3 relative = Vec3(head - camera) - direction * (reach * 0.5f);
        const float depth = Dot(relative, forward);
        if (depth < -reach) continue;
        ParticleView v;
        v.kind = ParticleKind::Streak;
        v.position = relative;
        v.size = std::max(0.045f, depth * 0.00115f);
        v.stretch = direction * (reach * 0.5f);
        v.color = r.owner == kPlayer ? Vec3{52.0f, 27.0f, 7.5f} : Vec3{16.0f, 44.0f, 13.0f};
        v.alpha = static_cast<float>(Saturate((kRoundLifetime - r.age) / 0.4));
        v.heat = 1.0f;
        v.softness = 0.1f;
        scene.particles.push_back(v);
    }

    for (const Chunk& c : chunks_) {
        const Vec3 relative(c.position - camera);
        const float fade = Saturate((c.life - c.age) * 2.0f);
        if (Length(relative) > 900.0f || Dot(relative, forward) < -1.0f) continue;
        scene.chunks.push_back({relative, c.seed, c.half * fade, c.color, c.orientation});
    }
    // Fragments of the simulation that have no recognizable section
    for (const DebrisView& d : scene.debris) {
        if (d.section != Section::Shard && d.section != Section::CowlPanel) continue;
        const Vec3 relative(d.position - camera);
        const bool painted = Hash(d.seed) % 2 == 0;
        const Vec3 color = !painted || d.spec == nullptr ? Vec3{0.62f, 0.62f, 0.60f} : (d.spec->type == AircraftType::Kestrel ? Vec3{0.02f, 0.04f, 0.10f} : (d.spec->type == AircraftType::Viper ? Vec3{0.07f, 0.08f, 0.035f} : Vec3{0.10f, 0.15f, 0.18f}));
        scene.chunks.push_back({relative, static_cast<float>(d.seed & 0xFFFF), d.half * d.fade, PackColor(color, painted ? 0.0f : 1.0f), d.orientation});
    }

    std::vector<Light> lights = lights_;
    for (const Source& s : sources_) {
        if (s.water) continue;
        const float flicker = 0.75f + 0.25f * std::sin(static_cast<float>(time_) * 17.0f + static_cast<float>(s.position.x)) * std::sin(static_cast<float>(time_) * 11.0f);
        lights.push_back({s.position + Vec3d{0, 1.8, 0}, Vec3{70.0f, 32.0f, 9.0f} * (flicker * s.scale * Saturate(s.remaining / 10.0f)), 32.0f, 0.0f, 1.0f});
    }
    std::sort(lights.begin(), lights.end(), [&](const Light& a, const Light& b) {
        const auto weight = [&](const Light& l) { return Length(l.color) * (1.0f - l.age / l.life) / (100.0f + static_cast<float>(LengthSq(l.position - camera))); };
        return weight(a) > weight(b);
    });
    for (size_t i = 0; i < std::min<size_t>(lights.size(), kMaxLights); ++i) {
        const float fade = Square(1.0f - lights[i].age / lights[i].life);
        scene.lights.push_back({Vec3(lights[i].position - camera), lights[i].radius, lights[i].color * fade, 0.0f});
    }

    const auto marks = [&](const std::vector<Mark>& list, std::vector<SurfaceMark>& out, size_t limit) {
        // The latest marks matter most, old ones make room.
        for (size_t i = list.size() > limit ? list.size() - limit : 0; i < list.size(); ++i) {
            const Mark& m = list[i];
            const float t = m.life > 1e6f ? 0.0f : m.age / m.life;
            out.push_back({{static_cast<float>(m.position.x), static_cast<float>(m.position.z)}, m.radius + m.growth * m.age, 1.0f - t});
        }
    };
    marks(foam_, scene.foam, kMaxFoam);
    marks(scorch_, scene.scorch, kMaxScorch);
}

}  // namespace bw
