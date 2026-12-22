#include "sim/combat.h"

#include "world/world.h"

namespace bw {
namespace {

/// Closest distance from a point to an oriented box.
double DistanceToVolume(const HitVolume& volume, const Vec3d& p) {
    const Vec3d q = volume.orientation.InverseRotate(p - volume.center);
    const Vec3d outside{std::max(std::abs(q.x) - volume.half.x, 0.0), std::max(std::abs(q.y) - volume.half.y, 0.0),
                        std::max(std::abs(q.z) - volume.half.z, 0.0)};
    return Length(outside);
}

struct SectionShape {
    Vec3d center;
    Vec3 half;
    double massFraction;
    double flatness;
};

/// Size, position and mass of the sections of each airframe.
SectionShape ShapeOf(const AircraftSpec& spec, Section section) {
    const bool manta = spec.type == AircraftType::Manta;
    const double wing = spec.span * 0.5;
    const auto f = [](double v) { return static_cast<float>(v); };
    switch (section) {
    case Section::WingLeft: return {{-wing * 0.56, spec.wheels[0].axle.y * 0.1, 0.0}, {f(wing * 0.40), 0.12f, f(spec.meanChord * 0.48)}, manta ? 0.10 : 0.09, 0.9};
    case Section::WingRight: return {{wing * 0.56, spec.wheels[0].axle.y * 0.1, 0.0}, {f(wing * 0.40), 0.12f, f(spec.meanChord * 0.48)}, manta ? 0.10 : 0.09, 0.9};
    case Section::Tail: return manta ? SectionShape{{0, 0.7, 7.4}, {3.0f, 0.6f, 1.7f}, 0.09, 0.45} : SectionShape{{0, 0.5, 5.0}, {1.6f, 0.6f, 1.2f}, 0.07, 0.45};
    case Section::Nose: return manta ? SectionShape{{0, 0.1, -3.4}, {0.6f, 0.65f, 1.2f}, 0.10, 0.0} : SectionShape{{0, 0.0, -1.7}, {0.5f, 0.5f, 0.85f}, 0.30, 0.0};
    case Section::Center: return manta ? SectionShape{{0, 0.15, 0.8}, {0.75f, 0.8f, 3.0f}, 0.30, 0.0} : SectionShape{{0, 0.1, 1.1}, {0.5f, 0.6f, 1.9f}, 0.30, 0.0};
    case Section::Propeller: return {spec.propeller[0], {1.5f, 1.5f, 0.16f}, 0.03, 0.35};
    case Section::PropellerRight: return {spec.propeller[1], {1.5f, 1.5f, 0.16f}, 0.03, 0.35};
    case Section::Canopy: return manta ? SectionShape{{0, 1.0, -1.6}, {0.45f, 0.3f, 1.1f}, 0.006, 0.6} : SectionShape{{0, 0.92, 0.45}, {0.36f, 0.28f, 0.85f}, 0.006, 0.6};
    case Section::CowlPanel: return {{0, 0.35, -1.7}, {0.5f, 0.3f, 0.6f}, 0.004, 0.85};
    case Section::EngineLeft: return {{-2.95, 0.0, -1.7}, {0.55f, 0.58f, 1.3f}, 0.11, 0.0};
    case Section::EngineRight: return {{2.95, 0.0, -1.7}, {0.55f, 0.58f, 1.3f}, 0.11, 0.0};
    default: return {{}, {0.15f, 0.02f, 0.2f}, 0.0005, 0.9};
    }
}

}  // namespace

Vec3d ConvergencePoint(const AircraftSpec& spec) { return {0.0, 0.0, -spec.convergence}; }

Vec3d MuzzleDirection(const AircraftSpec& spec, const Vec3d& muzzle) {
    const Vec3d line = ConvergencePoint(spec) - muzzle;
    const double time = Length(line) / (kMuzzleSpeed * (1.0 - 0.5 * kRoundDrag * spec.convergence));
    return Normalize(line + Vec3d{0, 0.5 * kGravity * time * time, 0});
}

Vec3d RocketDirection(const AircraftSpec& spec, const Vec3d& rail) {
    return Normalize(Normalize(ConvergencePoint(spec) - rail) * (kRocketBoostSpeed / kRocketBoostTime) + Vec3d{0, kGravity, 0});
}

bool SolveLead(const Vec3d& shooter, const Vec3d& shooterVelocity, const Vec3d& target, const Vec3d& targetVelocity, Vec3d& direction,
               double& flightTime) {
    const Vec3d offset = target - shooter, relative = targetVelocity - shooterVelocity;
    double t = Length(offset) / kMuzzleSpeed;
    Vec3d aim = offset;
    for (int i = 0; i < 8; ++i) {
        aim = offset + relative * t + Vec3d{0, 0.5 * kGravity * t * t, 0};
        const double range = Length(aim);
        // Average speed drops slightly with distance because of drag.
        t = range / (kMuzzleSpeed * std::max(1.0 - 0.5 * kRoundDrag * range, 0.5));
    }
    direction = Normalize(aim);
    flightTime = t;
    return t < kRoundLifetime;
}

bool IntersectVolumes(const Aircraft& aircraft, const Vec3d& a, const Vec3d& b, VolumeHit& hit, double inflate) {
    bool found = false;
    for (const HitVolume& volume : aircraft.spec->volumes) {
        if (aircraft.flight.health.Lost(volume.part)) continue;
        const Vec3d p = volume.orientation.InverseRotate(a - volume.center), d = volume.orientation.InverseRotate(b - a);
        const double origin[3] = {p.x, p.y, p.z}, delta[3] = {d.x, d.y, d.z};
        const double half[3] = {volume.half.x + inflate, volume.half.y + inflate, volume.half.z + inflate};
        double enter = 0.0, leave = 1.0;
        Vec3d normal{0, 1, 0};
        bool miss = false;
        for (int i = 0; i < 3 && !miss; ++i) {
            if (std::abs(delta[i]) < 1e-12) {
                miss = std::abs(origin[i]) > half[i];
                continue;
            }
            double t0 = (-half[i] - origin[i]) / delta[i], t1 = (half[i] - origin[i]) / delta[i], sign = -1.0;
            if (t0 > t1) {
                std::swap(t0, t1);
                sign = 1.0;
            }
            if (t0 > enter) {
                enter = t0;
                normal = {i == 0 ? sign : 0.0, i == 1 ? sign : 0.0, i == 2 ? sign : 0.0};
            }
            leave = std::min(leave, t1);
            miss = enter > leave;
        }
        if (miss || enter > hit.t) continue;
        hit = {enter, &volume, volume.orientation.Rotate(normal)};
        found = true;
    }
    return found;
}

void Combat::Reset(uint32_t seed) {
    rounds_ = {};
    rockets_ = {};
    debris_ = {};
    stats_ = {};
    shotCounter_ = {};
    nextRound_ = 0;
    events.clear();
    random.Seed(seed, 7);
}

int Combat::LiveRounds() const {
    int n = 0;
    for (const Round& r : rounds_) n += r.alive ? 1 : 0;
    return n;
}
int Combat::LiveRounds(int owner) const {
    int n = 0;
    for (const Round& r : rounds_) n += r.alive && r.owner == owner ? 1 : 0;
    return n;
}
int Combat::LiveRockets() const {
    int n = 0;
    for (const Rocket& r : rockets_) n += r.alive ? 1 : 0;
    return n;
}
int Combat::LiveDebris() const {
    int n = 0;
    for (const Debris& d : debris_) n += d.alive ? 1 : 0;
    return n;
}

void Combat::StepGuns(Aircraft& aircraft) {
    const AircraftSpec& spec = *aircraft.spec;
    for (size_t i = 0; i < aircraft.guns.size(); ++i) {
        GunState& gun = aircraft.guns[i];
        if (gun.cooldown > 0) --gun.cooldown;
        const Part mount = spec.guns[i].x < 0.0 ? Part::WingLeft : Part::WingRight;
        if (!aircraft.trigger || !aircraft.Alive()) {
            // The inner and outer guns fire out of phase.
            if (gun.cooldown == 0) gun.cooldown = i >= 2 ? kGunIntervalTicks / 2 : 0;
            if (i >= 2 && gun.cooldown < kGunIntervalTicks / 2) gun.cooldown = kGunIntervalTicks / 2;
            continue;
        }
        if (gun.cooldown > 0 || gun.rounds <= 0 || aircraft.flight.health.Lost(mount)) continue;
        gun.cooldown = kGunIntervalTicks;
        --gun.rounds;
        Round& round = rounds_[static_cast<size_t>(nextRound_)];
        nextRound_ = (nextRound_ + 1) % kMaxRounds;
        const Vec3d muzzle = spec.guns[i];
        Vec3d direction = MuzzleDirection(spec, muzzle);
        direction = Normalize(direction + Vec3d{random.Gaussian() * kRoundDispersion, random.Gaussian() * kRoundDispersion, 0.0});
        const Quatd& q = aircraft.flight.pose.orientation;
        round.position = round.previous = aircraft.flight.pose.ToWorld(muzzle);
        round.velocity = aircraft.PointVelocity(muzzle) + q.Rotate(direction) * kMuzzleSpeed;
        round.age = 0.0f;
        round.owner = static_cast<int8_t>(aircraft.id);
        int& shots = shotCounter_[static_cast<size_t>(aircraft.id)];
        round.tracer = shots++ % kTracerInterval == 0;
        round.alive = true;
        ++Stats(aircraft.id).roundsFired;
        events.push_back({EventType::Muzzle, round.position, aircraft.PointVelocity(muzzle), Vec3(q.Rotate(direction)), 1.0f, aircraft.id, -1, mount, Vec3(muzzle)});
        if (random.Chance(0.35f)) {
            const Vec3d port = muzzle + Vec3d{0, -0.18, 1.15};
            events.push_back({EventType::Casing, aircraft.flight.pose.ToWorld(port), aircraft.PointVelocity(port) + q.Rotate({random.Range(-0.8, 0.8), -3.2, 1.6}),
                              {0, -1, 0}, 1.0f, aircraft.id, -1, mount, Vec3(port)});
        }
    }
}

bool Combat::LaunchRocket(Aircraft& aircraft) {
    if (aircraft.rocketCooldown > 0 || !aircraft.Alive()) return false;
    const AircraftSpec& spec = *aircraft.spec;
    for (size_t i = 0; i < spec.rocketRails.size(); ++i) {
        const Part mount = spec.rocketRails[i].x < 0.0 ? Part::WingLeft : Part::WingRight;
        if (!aircraft.rocketOnRail[i] || aircraft.flight.health.Lost(mount)) continue;
        for (Rocket& rocket : rockets_) {
            if (rocket.alive) continue;
            aircraft.rocketOnRail[i] = false;
            aircraft.rocketCooldown = kRocketIntervalTicks;
            const Vec3d rail = spec.rocketRails[i];
            const Quatd& q = aircraft.flight.pose.orientation;
            rocket.position = rocket.previous = aircraft.flight.pose.ToWorld(rail + Vec3d{0, 0, -0.35});
            rocket.velocity = aircraft.PointVelocity(rail);
            rocket.orientation = q;
            rocket.thrustDirection = q.Rotate(RocketDirection(spec, rail));
            rocket.age = 0.0f;
            rocket.owner = static_cast<int8_t>(aircraft.id);
            rocket.alive = true;
            ++Stats(aircraft.id).rocketsFired;
            events.push_back({EventType::RocketLaunch, rocket.position, rocket.velocity, Vec3(q.Forward()), 1.0f, aircraft.id, -1, mount, Vec3(rail)});
            return true;
        }
        return false;
    }
    return false;
}

void Combat::AddMark(Aircraft& aircraft, const Vec3d& local, const Vec3d& normal, float radius, MarkKind kind, Part part) {
    aircraft.marks[static_cast<size_t>(aircraft.markCount % kMaxMarks)] = {Vec3(local), Vec3(normal), radius, kind, part};
    ++aircraft.markCount;
}

void Combat::MarkDestroyed(Aircraft& aircraft, int attacker) {
    if (aircraft.counted) return;
    aircraft.counted = true;
    events.push_back({EventType::Destroyed, aircraft.Position(), aircraft.Velocity(), {0, 1, 0}, 1.0f, aircraft.id, attacker});
}

void Combat::DamagePart(Aircraft& aircraft, Part part, double points, const Vec3d& at, int attacker) {
    if (aircraft.life == LifeState::Inactive || !aircraft.bodyIntact || points <= 0.0) return;
    double& integrity = aircraft.integrity[Index(part)];
    if (aircraft.flight.health.Lost(part)) return;
    const double before = integrity;
    integrity = std::max(0.0, integrity - points);
    stats_[static_cast<size_t>(aircraft.id)].damageTaken += before - integrity;
    aircraft.flight.health.integrity[Index(part)] = aircraft.Fraction(part);
    if (attacker >= 0) aircraft.lastHitBy = attacker;
    aircraft.hitFlash = 0.0;
    if (integrity > 0.0 || before <= 0.0) return;

    const Vec3d local = aircraft.flight.pose.ToLocal(at);
    switch (part) {
    case Part::Fuselage:
        MarkDestroyed(aircraft, attacker);
        aircraft.life = LifeState::Down;
        events.push_back({EventType::Explosion, aircraft.Position(), aircraft.Velocity(), {0, 1, 0}, aircraft.spec->type == AircraftType::Manta ? 1.7f : 1.2f, aircraft.id, attacker});
        BreakUp(aircraft, 1.0);
        break;
    case Part::WingLeft:
    case Part::WingRight:
    case Part::Tail:
        SpawnShards(aircraft, local, 14, 9.0, 0.34f);
        DetachSection(aircraft, part);
        MarkDestroyed(aircraft, attacker);
        if (aircraft.life == LifeState::Flying) aircraft.life = LifeState::Falling;
        break;
    default:
        events.push_back({EventType::EngineOut, at, aircraft.Velocity(), {0, 1, 0}, 1.0f, aircraft.id, attacker, part, Vec3(local)});
        SpawnShards(aircraft, local, 5, 6.0, 0.22f);
        break;
    }
}

Debris& Combat::AllocateDebris(bool major) {
    Debris* oldest = nullptr;
    for (Debris& d : debris_) {
        if (!d.alive) return d;
        const bool shard = d.section == Section::Shard;
        if (!shard && !major) continue;
        // Recycle the oldest fragment and keep recognizable sections as long as possible.
        const double score = d.age + (shard ? 1000.0 : 0.0) + (d.settled ? 500.0 : 0.0);
        const double best = oldest ? oldest->age + (oldest->section == Section::Shard ? 1000.0 : 0.0) + (oldest->settled ? 500.0 : 0.0) : -1.0;
        if (score > best) oldest = &d;
    }
    return oldest ? *oldest : debris_[0];
}

void Combat::SpawnSection(const Aircraft& aircraft, Section section, double impulse) {
    const SectionShape shape = ShapeOf(*aircraft.spec, section);
    const Quatd& q = aircraft.flight.pose.orientation;
    Debris& d = AllocateDebris(true);
    d = {};
    d.alive = true;
    d.section = section;
    d.source = aircraft.id;
    d.pivot = shape.center;
    d.pose = d.previousPose = {aircraft.flight.pose.ToWorld(shape.center), q};
    // Velocity of the attachment point plus a bounded push away from the center.
    const Vec3d outward = Normalize(shape.center + Vec3d(random.Direction()) * 0.4, Vec3d{0, 1, 0});
    d.velocity = aircraft.PointVelocity(shape.center) + q.Rotate(outward) * (impulse * random.Range(0.7, 1.3));
    d.omega = aircraft.flight.omega + Vec3d(random.Direction()) * (impulse * random.Range(0.12, 0.34));
    d.half = shape.half;
    d.mass = aircraft.spec->mass * shape.massFraction;
    d.flatness = shape.flatness;
    d.life = 75.0;
    d.heat = section == Section::Nose || section == Section::EngineLeft || section == Section::EngineRight || section == Section::Center ? 1.0
             : (aircraft.life == LifeState::Down ? 0.45 : 0.25);
    d.seed = random.Next();
}

void Combat::DetachSection(Aircraft& aircraft, Part part) {
    const Section section = part == Part::WingLeft ? Section::WingLeft : (part == Part::WingRight ? Section::WingRight : Section::Tail);
    if (aircraft.flight.health.Lost(part)) return;
    SpawnSection(aircraft, section, 5.0);
    // The nacelle leaves with its wing.
    if (aircraft.spec->engines == 2 && part != Part::Tail) {
        const Part engine = part == Part::WingLeft ? Part::EngineLeft : Part::EngineRight;
        if (!aircraft.flight.health.Lost(engine)) {
            SpawnSection(aircraft, part == Part::WingLeft ? Section::EngineLeft : Section::EngineRight, 4.0);
            SpawnSection(aircraft, part == Part::WingLeft ? Section::Propeller : Section::PropellerRight, 7.0);
            aircraft.flight.health.detached[Index(engine)] = true;
        }
    }
    aircraft.flight.health.detached[Index(part)] = true;
    const Vec3d root = ShapeOf(*aircraft.spec, section).center * (part == Part::Tail ? 0.78 : 0.42);
    events.push_back({EventType::SectionLost, aircraft.flight.pose.ToWorld(root), aircraft.PointVelocity(root), {0, 1, 0}, 1.0f, aircraft.id, -1, part, Vec3(root)});
}

void Combat::BreakUp(Aircraft& aircraft, double violence) {
    if (!aircraft.bodyIntact) return;
    const AirframeHealth& health = aircraft.flight.health;
    const double push = 6.0 + 7.0 * violence;
    const bool twin = aircraft.spec->engines == 2;
    SpawnSection(aircraft, Section::Center, push * 0.4);
    SpawnSection(aircraft, Section::Nose, push * 0.8);
    if (!health.Lost(Part::WingLeft)) SpawnSection(aircraft, Section::WingLeft, push);
    if (!health.Lost(Part::WingRight)) SpawnSection(aircraft, Section::WingRight, push);
    if (!health.Lost(Part::Tail)) SpawnSection(aircraft, Section::Tail, push);
    if (twin) {
        if (!health.Lost(Part::EngineLeft)) SpawnSection(aircraft, Section::EngineLeft, push);
        if (!health.Lost(Part::EngineRight)) SpawnSection(aircraft, Section::EngineRight, push);
    } else {
        SpawnSection(aircraft, Section::Propeller, push * 1.2);
        SpawnSection(aircraft, Section::CowlPanel, push * 1.5);
        SpawnSection(aircraft, Section::Canopy, push * 1.3);
    }
    SpawnShards(aircraft, {0, 0.1, 0.4}, static_cast<int>(34 + 22 * violence), 12.0 + 12.0 * violence, 0.36f);
    aircraft.bodyIntact = false;
    aircraft.life = LifeState::Down;
    for (bool& lost : aircraft.flight.health.detached) lost = true;
    events.push_back({EventType::Breakup, aircraft.Position(), aircraft.Velocity(), {0, 1, 0}, static_cast<float>(violence), aircraft.id});
}

void Combat::SpawnShards(const Aircraft& aircraft, const Vec3d& local, int count, double speed, float size) {
    const Vec3d origin = aircraft.flight.pose.ToWorld(local), base = aircraft.PointVelocity(local);
    for (int i = 0; i < count; ++i) {
        Debris& d = AllocateDebris(false);
        if (d.alive && d.section != Section::Shard) return;
        d = {};
        d.alive = true;
        d.section = Section::Shard;
        d.source = aircraft.id;
        const Vec3d direction(random.Direction());
        d.pose = d.previousPose = {origin + direction * random.Range(0.1, 0.7), Quatd::AxisAngle(Vec3d(random.Direction()), random.Range(0.0, 6.0))};
        d.velocity = base + direction * (speed * random.Range(0.25, 1.0));
        d.omega = Vec3d(random.Direction()) * random.Range(4.0, 22.0);
        const float s = size * random.Range(0.35f, 1.0f);
        d.half = {s * random.Range(0.5f, 1.0f), 0.012f + 0.02f * random.Unit(), s * random.Range(0.3f, 0.9f)};
        d.mass = 0.6 + 18.0 * static_cast<double>(d.half.x * d.half.z);
        d.flatness = 0.9;
        d.life = random.Range(7.0, 16.0);
        d.heat = random.Chance(0.3f) ? 0.8 : 0.0;
        d.seed = random.Next();
    }
}

void Combat::Explode(const World& world, std::span<Aircraft> aircraft, const Vec3d& center, int owner, int directTarget, EventType type) {
    events.push_back({type, center, {}, {0, 1, 0}, 1.0f, directTarget, owner});
    for (Aircraft& target : aircraft) {
        if (!target.Present()) continue;
        if (Distance(target.Position(), center) > kBlastRadius + target.spec->boundingRadius) continue;
        const Vec3d local = target.flight.pose.ToLocal(center);
        std::array<double, kPartCount> nearest;
        nearest.fill(1e9);
        for (const HitVolume& volume : target.spec->volumes) {
            if (target.flight.health.Lost(volume.part)) continue;
            nearest[Index(volume.part)] = std::min(nearest[Index(volume.part)], DistanceToVolume(volume, local));
        }
        for (size_t i = 0; i < nearest.size(); ++i) {
            if (nearest[i] >= kBlastRadius || !target.bodyIntact) continue;
            double t = 0.0;
            const Vec3d toward = target.Position() + (center - target.Position()) * 0.02;
            if (target.id != directTarget && world.terrain.IntersectSegment(center + Vec3d{0, 0.6, 0}, toward, t)) continue;
            const double points = kBlastDamage * (1.0 - Smooth01(nearest[i] / kBlastRadius));
            if (points > 6.0) {
                const Vec3d mark = target.spec->volumes.front().part == static_cast<Part>(i) ? local * 0.3 : local * 0.5;
                AddMark(target, mark, Normalize(local, Vec3d{0, 1, 0}), 0.85f, MarkKind::Scorch, static_cast<Part>(i));
            }
            DamagePart(target, static_cast<Part>(i), points, center, owner);
        }
        if (target.bodyIntact) {
            // The pressure wave also shoves the airframe.
            const double range = std::max(Length(local), 1.5);
            const Vec3d push = Normalize(target.Position() - center) * (9000.0 / range / target.spec->mass * 3.0);
            target.flight.velocity += push;
        }
    }
}

void Combat::StepRound(const World& world, std::span<Aircraft> aircraft, Round& r) {
    r.previous = r.position;
    const double speed = Length(r.velocity);
    r.velocity += (Vec3d{0, -kGravity, 0} - r.velocity * (kRoundDrag * speed)) * kTick;
    const Vec3d next = r.position + r.velocity * kTick;
    r.age += static_cast<float>(kTick);
    if (r.age > kRoundLifetime) {
        r.alive = false;
        return;
    }

    // Moving aircraft are tested in their own frame at the beginning and the end of the tick.
    double best = 1.0;
    Aircraft* struck = nullptr;
    VolumeHit hit;
    Vec3d localHit;
    for (Aircraft& target : aircraft) {
        if (!target.Present() || target.id == r.owner) continue;
        const Vec3d offset = target.Position() - r.position;
        const double reach = target.spec->boundingRadius + (speed + Length(target.Velocity())) * kTick;
        if (LengthSq(offset) > reach * reach) continue;
        const Vec3d a = target.previousPose.ToLocal(r.position), b = target.flight.pose.ToLocal(next);
        VolumeHit candidate;
        candidate.t = best;
        if (IntersectVolumes(target, a, b, candidate)) {
            best = candidate.t;
            hit = candidate;
            struck = &target;
            localHit = Lerp(a, b, candidate.t);
        }
    }
    double t = 0.0;
    if (world.terrain.IntersectSegment(r.position, next, t) && t < best) {
        const Vec3d at = Lerp(r.position, next, t);
        const bool water = world.terrain.IsWater(at.x, at.z);
        events.push_back({water ? EventType::RoundWater : EventType::RoundGround, at, r.velocity, Vec3(water ? Vec3d{0, 1, 0} : world.terrain.Normal(at.x, at.z)), 1.0f, -1, r.owner});
        r.alive = false;
        return;
    }
    Vec3d normal;
    if (world.scenery.IntersectSegment(r.position, next, t, &normal) && t < best) {
        events.push_back({EventType::RoundStructure, Lerp(r.position, next, t), r.velocity, Vec3(normal), 1.0f, -1, r.owner});
        r.alive = false;
        return;
    }
    if (struck) {
        r.alive = false;
        const Vec3d at = struck->flight.pose.ToWorld(localHit);
        ++Stats(r.owner).roundsHit;
        if (hit.volume->surface != Surface::None) struck->surfaceDamage[static_cast<size_t>(hit.volume->surface)] += 1.0;
        AddMark(*struck, localHit, hit.normal, random.Range(0.035f, 0.055f), MarkKind::BulletHole, hit.volume->part);
        if (random.Chance(0.4f)) AddMark(*struck, localHit + Vec3d(random.Direction()) * 0.12, hit.normal, random.Range(0.10f, 0.2f), MarkKind::Chip, hit.volume->part);
        events.push_back({EventType::RoundHit, at, struck->PointVelocity(localHit), Vec3(struck->flight.pose.orientation.Rotate(hit.normal)), 1.0f, struck->id, r.owner,
                          hit.volume->part, Vec3(localHit)});
        if (random.Chance(0.22f)) SpawnShards(*struck, localHit, 1, 5.0, 0.3f);
        DamagePart(*struck, hit.volume->part, kRoundDamage, at, r.owner);
        return;
    }
    r.position = next;
}

void Combat::StepRocket(const World& world, std::span<Aircraft> aircraft, Rocket& r) {
    r.previous = r.position;
    r.age += static_cast<float>(kTick);
    if (r.age > kRocketLifetime) {
        r.alive = false;
        return;
    }
    const Vec3d air = r.velocity - geo::kWind;
    const double speed = Length(air);
    Vec3d acceleration{0, -kGravity, 0};
    if (r.age < kRocketBoostTime) acceleration += r.thrustDirection * (kRocketBoostSpeed / kRocketBoostTime);
    else acceleration -= air * (0.00042 * speed);
    r.velocity += acceleration * kTick;
    r.orientation = LookRotation(Normalize(r.velocity), r.orientation.Up());
    const Vec3d next = r.position + r.velocity * kTick;

    double best = 1.0;
    Aircraft* struck = nullptr;
    VolumeHit hit;
    for (Aircraft& target : aircraft) {
        if (!target.Present()) continue;
        if (target.id == r.owner && r.age < kRocketSafeTime) continue;
        const double reach = target.spec->boundingRadius + (speed + Length(target.Velocity())) * kTick + 1.0;
        if (LengthSq(target.Position() - r.position) > reach * reach) continue;
        VolumeHit candidate;
        candidate.t = best;
        if (IntersectVolumes(target, target.previousPose.ToLocal(r.position), target.flight.pose.ToLocal(next), candidate, 0.07)) {
            best = candidate.t;
            hit = candidate;
            struck = &target;
        }
    }
    double t = 0.0;
    EventType type = EventType::Explosion;
    bool impact = struck != nullptr;
    if (world.terrain.IntersectSegment(r.position, next, t) && t < best) {
        best = t;
        struck = nullptr;
        impact = true;
        const Vec3d at = Lerp(r.position, next, t);
        type = world.terrain.IsWater(at.x, at.z) ? EventType::WaterExplosion : EventType::GroundExplosion;
    }
    if (world.scenery.IntersectSegment(r.position, next, t) && t < best) {
        best = t;
        struck = nullptr;
        impact = true;
        type = EventType::GroundExplosion;
    }
    if (!impact) {
        r.position = next;
        return;
    }
    r.alive = false;
    const Vec3d at = Lerp(r.position, next, best);
    r.position = at;
    if (struck) {
        ++Stats(r.owner).rocketsHit;
        DamagePart(*struck, hit.volume->part, kRocketDirectDamage, at, r.owner);
    }
    Explode(world, aircraft, at, r.owner, struck ? struck->id : -1, type);
}

void Combat::StepProjectiles(const World& world, std::span<Aircraft> aircraft) {
    for (Round& round : rounds_) {
        if (round.alive) StepRound(world, aircraft, round);
    }
    for (Rocket& rocket : rockets_) {
        if (rocket.alive) StepRocket(world, aircraft, rocket);
    }
    for (Aircraft& a : aircraft) {
        if (a.rocketCooldown > 0) --a.rocketCooldown;
    }
}

void Combat::StepDebris(const World& world) {
    for (Debris& d : debris_) {
        if (!d.alive) continue;
        d.previousPose = d.pose;
        d.age += kTick;
        if (d.age > d.life) {
            d.alive = false;
            continue;
        }
        d.heat = std::max(0.0, d.heat - kTick * (d.section == Section::Shard ? 0.5 : 0.035));
        if (d.settled) continue;

        const Vec3d air = d.inWater ? d.velocity : d.velocity - geo::kWind;
        const double speed = Length(air);
        const double density = d.inWater ? 1000.0 : AirDensity(d.pose.position.y);
        const Vec3d half(d.half);
        const Quatd& q = d.pose.orientation;
        const Vec3d local = q.InverseRotate(air);
        // Broad faces catch far more air than edges, so plates flutter while blocks fall straight.
        const Vec3d area{4.0 * half.y * half.z, 4.0 * half.x * half.z, 4.0 * half.x * half.y};
        Vec3d force{-local.x * std::abs(local.x) * area.x * 0.55, -local.y * std::abs(local.y) * area.y * (0.75 + 0.5 * d.flatness), -local.z * std::abs(local.z) * area.z * 0.4};
        force *= 0.5 * density * (d.inWater ? 0.06 : 1.0);
        const double limit = d.mass * std::max(speed, 0.1) / kTick * 0.4;
        force = ClampLength(force, limit);
        const Vec3d inertia = Vec3d{half.y * half.y + half.z * half.z, half.x * half.x + half.z * half.z, half.x * half.x + half.y * half.y} * (d.mass / 3.0) + Vec3d{0.02, 0.02, 0.02};
        const double lever = d.flatness * 0.22;
        const Vec3d pressure{std::sin(static_cast<double>(d.seed & 1023)) * half.x * lever, 0.0, -half.z * lever * (local.z > 0.0 ? -1.0 : 1.0)};
        Vec3d torque = Cross(pressure, force);
        torque -= d.omega * (0.5 * density * (area.y + area.x + area.z) * Square(half.x + half.z) * (0.25 * speed + 0.4) * (d.inWater ? 0.05 : 0.35));
        d.velocity += q.Rotate(force) / d.mass * kTick + Vec3d{0, d.inWater ? -kGravity * 0.28 : -kGravity, 0} * kTick;
        const Vec3d spin{torque.x / inertia.x, torque.y / inertia.y, torque.z / inertia.z};
        d.omega = ClampLength(d.omega + ClampLength(spin * kTick, 3.0), 30.0);
        if (d.inWater) d.velocity *= 1.0 - 1.6 * kTick;
        d.pose.position += d.velocity * kTick;
        d.pose.orientation = (q * Quatd::FromRotationVector(d.omega * kTick)).Normalized();

        const double ground = world.terrain.Height(d.pose.position.x, d.pose.position.z);
        const double reach = d.section == Section::Shard ? 0.05 : std::min(half.y + 0.25 * std::max(half.x, half.z) * std::abs(q.Up().x + q.Up().z), 1.2);
        if (d.inWater) {
            if (d.pose.position.y < -7.0) d.alive = false;
            continue;
        }
        const bool major = d.section != Section::Shard;
        if (ground <= 0.0 && d.pose.position.y <= 0.0) {
            events.push_back({EventType::DebrisWater, {d.pose.position.x, 0.0, d.pose.position.z}, d.velocity, {0, 1, 0}, major ? static_cast<float>(Clamp(std::sqrt(d.mass) / 14.0, 0.5, 2.2)) : 0.16f, d.source});
            d.inWater = true;
            d.heat = 0.0;
            d.velocity *= 0.12;
            d.omega *= 0.25;
            d.life = std::min(d.life, d.age + (major ? 9.0 : 3.0));
        } else if (ground > 0.0 && d.pose.position.y - reach <= ground) {
            const Vec3d normal = world.terrain.Normal(d.pose.position.x, d.pose.position.z);
            const double closing = -Dot(d.velocity, normal);
            d.pose.position.y = ground + reach;
            if (closing > 0.0) {
                if (closing > 3.0 && major) events.push_back({EventType::DebrisGround, {d.pose.position.x, ground, d.pose.position.z}, d.velocity, Vec3(normal), static_cast<float>(Clamp(closing / 14.0, 0.3, 1.6)), d.source});
                const Vec3d tangent = d.velocity + normal * closing;
                d.velocity = tangent * (major ? 0.62 : 0.5) + normal * (closing * 0.22);
                d.omega = d.omega * 0.6 + Cross(normal, tangent) * (0.10 / std::max(static_cast<double>(d.half.x), 0.2));
                d.omega = ClampLength(d.omega, 16.0);
            }
            if (Length(d.velocity) < 1.1) {
                d.settled = true;
                d.velocity = {};
                d.omega = {};
                if (!major) d.life = std::min(d.life, d.age + 6.0);
            }
        }
    }
}

}  // namespace bw
