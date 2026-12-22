#include "sim/simulation.h"

#include <bit>

#include "world/world.h"

namespace bw {
namespace {

constexpr AircraftType kFleet[kAircraftCount] = {AircraftType::Kestrel, AircraftType::Viper, AircraftType::Viper, AircraftType::Manta, AircraftType::Viper};
constexpr double kChannelSpeed = 320.0 / 3.6;
constexpr double kStrikeSpeed = 285.0 / 3.6;

}  // namespace

Simulation::Simulation(const World& world) : world_(world) { Reset(); }

void Simulation::Spawn(int id, AircraftType type, const FlightState& state) {
    Aircraft& a = aircraft_[static_cast<size_t>(id)];
    a = Aircraft{};
    a.spec = &SpecOf(type);
    a.id = id;
    a.life = LifeState::Flying;
    a.bodyIntact = true;
    a.flight = state;
    a.previousPose = state.pose;
    a.integrity = a.spec->integrity;
    for (size_t i = 0; i < a.integrity.size(); ++i) a.flight.health.integrity[i] = a.integrity[i] > 0.0 ? 1.0 : 0.0;
    a.guns.assign(a.spec->guns.size(), GunState{a.spec->roundsPerGun, 0});
    for (size_t i = 0; i < a.rocketOnRail.size(); ++i) a.rocketOnRail[i] = i < a.spec->rocketRails.size();
    a.controls.gearDown = state.gear > 0.5;
    a.controls.throttle = state.throttle;
    a.hitFlash = 100.0;
    impactCooldown_[static_cast<size_t>(id)] = 0.0;
}

void Simulation::Reset() {
    tick_ = 0;
    selected_ = -1;
    smokeTimer_ = 0.0;
    combat_.Reset(kWorldSeed);
    mission_.Reset();
    controls_.Reset();
    coordination_ = {};
    impactCooldown_ = {};
    for (int i = 0; i < kAircraftCount; ++i) {
        aircraft_[static_cast<size_t>(i)] = Aircraft{};
        aircraft_[static_cast<size_t>(i)].spec = &SpecOf(kFleet[i]);
        aircraft_[static_cast<size_t>(i)].id = i;
    }
    pilots_[1].Reset(AiRole::Leader, 1, kWorldSeed);
    pilots_[2].Reset(AiRole::Wingman, 2, kWorldSeed);
    pilots_[3].Reset(AiRole::Strike, 3, kWorldSeed);
    pilots_[4].Reset(AiRole::Escort, 4, kWorldSeed);
    Spawn(kPlayer, AircraftType::Kestrel, MakeParked(SpecOf(AircraftType::Kestrel), FromEna(0.0, geo::kPlayerStartNorth, geo::kRunwayAltitude), 0.0));
}

void Simulation::SpawnChannelFlight() {
    const AircraftSpec& viper = SpecOf(AircraftType::Viper);
    Spawn(1, AircraftType::Viper, MakeAirborne(viper, FromEna(-320.0, 4700.0, 720.0), Radians(180.0), kChannelSpeed));
    Spawn(2, AircraftType::Viper, MakeAirborne(viper, FromEna(260.0, 4950.0, 860.0), Radians(180.0), kChannelSpeed));
    const Vec3d p = Player().Position();
    selected_ = Distance(aircraft_[1].Position(), p) <= Distance(aircraft_[2].Position(), p) ? 1 : 2;
}

std::array<Vec3d, 2> Simulation::StrikeSpawnPositions(const Vec3d& player) {
    std::array<Vec3d, 2> positions{FromEna(1900.0, 9600.0, 1150.0), FromEna(2180.0, 9850.0, 1280.0)};
    const Vec3d inbound = Normalize(Vec3d{geo::kHarborCenter.x - positions[0].x, 0.0, geo::kHarborCenter.z - positions[0].z});
    const auto separation = [&](double shift) {
        return std::min(Distance(positions[0] + inbound * shift, player), Distance(positions[1] + inbound * shift, player));
    };
    const auto inside = [&](double shift) {
        for (const Vec3d& p : positions) {
            const Vec3d q = p + inbound * shift;
            if (std::sqrt(Square(q.x - geo::kPatrolCenterEastNorth.x) + Square(-q.z - geo::kPatrolCenterEastNorth.y)) > geo::kPatrolRadius - 1200.0) return false;
        }
        return true;
    };
    if (separation(0.0) >= 2000.0) return positions;
    // Move along the inbound route in whichever direction opens the distance first.
    for (double shift = 50.0; shift < 6000.0; shift += 50.0) {
        for (const double candidate : {-shift, shift}) {
            if (separation(candidate) >= 2000.0 && inside(candidate)) {
                for (Vec3d& p : positions) p += inbound * candidate;
                return positions;
            }
        }
    }
    return positions;
}

void Simulation::SpawnStrikeFlight() {
    const std::array<Vec3d, 2> at = StrikeSpawnPositions(Player().Position());
    const double heading = HeadingOf(Vec3d{geo::kHarborCenter.x - at[0].x, 0.0, geo::kHarborCenter.z - at[0].z});
    Spawn(3, AircraftType::Manta, MakeAirborne(SpecOf(AircraftType::Manta), at[0], heading, kStrikeSpeed));
    Spawn(4, AircraftType::Viper, MakeAirborne(SpecOf(AircraftType::Viper), at[1], heading, kStrikeSpeed));
    selected_ = 3;
}

void Simulation::SelectNextTarget() {
    for (int step = 1; step <= kAircraftCount; ++step) {
        const int id = (std::max(selected_, 0) + step) % kAircraftCount;
        if (id != kPlayer && aircraft_[static_cast<size_t>(id)].Alive()) {
            selected_ = id;
            return;
        }
    }
    selected_ = -1;
}

void Simulation::UpdateSelection() {
    if (selected_ >= 0 && aircraft_[static_cast<size_t>(selected_)].Alive()) return;
    selected_ = -1;
    double best = 1e30;
    for (const Aircraft& a : aircraft_) {
        if (a.id == kPlayer || !a.Alive()) continue;
        const double distance = Distance(a.Position(), Player().Position());
        if (distance < best) {
            best = distance;
            selected_ = a.id;
        }
    }
}

void Simulation::CrashInto(Aircraft& a, bool water, const Vec3d& at, const Vec3d& normal) {
    if (!a.bodyIntact) return;
    const float scale = a.spec->type == AircraftType::Manta ? 1.7f : 1.0f;
    const Vec3d velocity = a.Velocity();
    combat_.events.push_back({water ? EventType::WreckWater : EventType::WreckGround, at, velocity, Vec3(normal), scale, a.id, a.lastHitBy});
    combat_.MarkDestroyed(a, a.lastHitBy);
    // The impact removes most of the closing speed. Pieces keep part of the forward motion.
    const double closing = -Dot(velocity, normal);
    a.flight.velocity = (velocity + normal * std::max(closing, 0.0)) * (water ? 0.42 : 0.55) + normal * std::min(std::max(closing, 0.0) * 0.16, 9.0);
    a.flight.pose.position.y = std::max(a.flight.pose.position.y, world_.terrain.SurfaceHeight(a.Position().x, a.Position().z) + 0.8);
    combat_.BreakUp(a, water ? 0.45 : 0.75);
    a.life = LifeState::Down;
    if (a.id == kPlayer) mission_.Fail(water ? FailureReason::CrashedIntoSea : FailureReason::CrashedIntoTerrain);
}

void Simulation::ResolveScenery(Aircraft& a) {
    if (!a.bodyIntact || a.flight.heightAboveGround > 95.0) return;
    const double speed = Length(a.Velocity());
    for (const ContactPoint& point : a.spec->contacts) {
        if (a.flight.health.Lost(point.part)) continue;
        const Vec3d from = a.previousPose.ToWorld(point.position), to = a.flight.pose.ToWorld(point.position);
        double t = 0.0;
        Vec3d normal;
        if (world_.scenery.IntersectSegment(from, to, t, &normal) || world_.scenery.IntersectSegment(a.previousPose.position, from, t, &normal)) {
            const Vec3d at = Lerp(from, to, Saturate(t));
            if (speed > 14.0) {
                CrashInto(a, false, at, normal);
                return;
            }
            // Slow contact: push back and scuff the airframe.
            const double closing = -Dot(a.flight.velocity, normal);
            if (closing > 0.0) a.flight.velocity += normal * (closing * 1.2);
            a.flight.pose.position += normal * 0.02;
            if (impactCooldown_[static_cast<size_t>(a.id)] <= 0.0) {
                impactCooldown_[static_cast<size_t>(a.id)] = 0.5;
                combat_.DamagePart(a, point.part, 4.0 + closing * 4.0, at, -1);
            }
            return;
        }
        if (speed > 8.0 && impactCooldown_[static_cast<size_t>(a.id)] <= 0.0 && world_.scenery.TouchesTree(to, 0.3)) {
            impactCooldown_[static_cast<size_t>(a.id)] = 0.12;
            combat_.events.push_back({EventType::TreeStrike, to, a.Velocity(), {0, 1, 0}, 1.0f, a.id});
            const bool wing = point.part == Part::WingLeft || point.part == Part::WingRight;
            combat_.DamagePart(a, point.part, (wing ? 1.1 : 1.5) * speed, to, -1);
            if (!a.bodyIntact) return;
            a.flight.velocity *= 0.93;
            if (!wing && speed > 45.0) {
                CrashInto(a, false, to, Normalize(a.Velocity() * -1.0));
                return;
            }
        }
    }
}

void Simulation::ResolveContacts(Aircraft& a) {
    double& cooldown = impactCooldown_[static_cast<size_t>(a.id)];
    cooldown = std::max(0.0, cooldown - kTick);
    ResolveScenery(a);
    if (!a.bodyIntact) return;
    FlightState& s = a.flight;

    // A brutal touchdown folds the landing gear.
    for (int i = 0; i < 2; ++i) {
        if (s.wheel[static_cast<size_t>(i)].contact && s.wheel[static_cast<size_t>(i)].load > a.spec->mass * kGravity * 6.2) {
            s.gear = 0.0;
            a.controls.gearDown = false;
            combat_.DamagePart(a, Part::Fuselage, 22.0, s.pose.position, -1);
            break;
        }
    }
    const BodyContact c = s.contact;
    if (!c.active) return;
    const Vec3d at = c.position;
    if (c.water) {
        if (a.life == LifeState::Falling || c.normalSpeed > 4.5 || c.slideSpeed > 22.0) {
            CrashInto(a, true, {at.x, 0.0, at.z}, c.normal);
        } else {
            combat_.events.push_back({EventType::WreckWater, {at.x, 0.0, at.z}, s.velocity, {0, 1, 0}, 0.4f, a.id, a.lastHitBy});
            CrashInto(a, true, {at.x, 0.0, at.z}, c.normal);
        }
        return;
    }
    const bool violent = c.normalSpeed > 10.5 || (c.normalSpeed > 5.5 && c.slideSpeed > 58.0);
    if (violent || (a.life == LifeState::Falling && (c.normalSpeed > 3.0 || c.slideSpeed > 15.0))) {
        CrashInto(a, false, at, c.normal);
        return;
    }
    // One impact counts once. Sliding wears the airframe down slowly.
    if (cooldown <= 0.0 && c.normalSpeed > 1.2) {
        cooldown = 0.35;
        combat_.DamagePart(a, c.part, Square(c.normalSpeed - 1.0) * 1.6, at, -1);
    }
    if (!a.bodyIntact) return;
    if (c.slideSpeed > 1.0) combat_.DamagePart(a, c.part, c.slideSpeed * 0.10 * kTick, at, -1);
    if (!a.bodyIntact) return;
    const bool nose = c.part == Part::EngineLeft || c.part == Part::EngineRight;
    if ((nose || s.gear < 0.9) && s.engine[0].rpm > 300.0 && a.integrity[Index(Part::EngineLeft)] > 0.0) {
        combat_.DamagePart(a, nose ? c.part : Part::EngineLeft, 1000.0, at, -1);  // Propeller strike
    }
    if (c.slideSpeed > 4.0 && tick_ % 6 == 0) combat_.events.push_back({EventType::Scrape, at, s.velocity, Vec3(c.normal), static_cast<float>(Saturate(c.slideSpeed / 45.0)), a.id});
}

void Simulation::ResolveAirCollisions() {
    for (size_t i = 0; i < aircraft_.size(); ++i) {
        for (size_t j = i + 1; j < aircraft_.size(); ++j) {
            Aircraft &a = aircraft_[i], &b = aircraft_[j];
            if (!a.Present() || !b.Present()) continue;
            const double reach = a.spec->boundingRadius + b.spec->boundingRadius + Length(a.Velocity() - b.Velocity()) * kTick;
            if (LengthSq(a.Position() - b.Position()) > reach * reach) continue;
            for (int pass = 0; pass < 2; ++pass) {
                Aircraft& moving = pass == 0 ? a : b;
                Aircraft& target = pass == 0 ? b : a;
                for (const HitVolume& volume : moving.spec->volumes) {
                    if (moving.flight.health.Lost(volume.part) || !moving.bodyIntact || !target.bodyIntact) continue;
                    const Vec3d from = target.previousPose.ToLocal(moving.previousPose.ToWorld(volume.center));
                    const Vec3d to = target.flight.pose.ToLocal(moving.flight.pose.ToWorld(volume.center));
                    VolumeHit hit;
                    if (!IntersectVolumes(target, from, to, hit, std::min(volume.half.x, volume.half.y) + 0.15)) continue;
                    const Vec3d at = target.flight.pose.ToWorld(Lerp(from, to, hit.t));
                    const Part struck = hit.volume->part, striking = volume.part;
                    const Vec3d relative = moving.Velocity() - target.Velocity();
                    const double speed = Length(relative);
                    const double points = 25.0 + speed * 2.6;
                    combat_.SpawnShards(target, target.flight.pose.ToLocal(at), 12, 10.0, 0.35f);
                    combat_.DamagePart(target, struck, points, at, moving.id);
                    combat_.DamagePart(moving, striking, points, at, target.id);
                    const Vec3d push = Normalize(moving.Position() - target.Position()) * 3.0;
                    moving.flight.velocity += push;
                    target.flight.velocity -= push;
                    pass = 2;
                    break;
                }
            }
        }
    }
}

void Simulation::StepFires(Aircraft& a) {
    // A badly hit engine burns itself out.
    for (int i = 0; i < a.spec->engines; ++i) {
        const Part part = i == 0 ? Part::EngineLeft : Part::EngineRight;
        const double fraction = a.Fraction(part);
        if (fraction > 0.0 && fraction < 0.25 && a.life == LifeState::Flying && !a.flight.onGround) {
            const double elapsed = a.hitFlash;
            combat_.DamagePart(a, part, 0.45 * kTick, a.flight.pose.ToWorld(a.spec->propeller[static_cast<size_t>(i)]), a.lastHitBy);
            a.hitFlash = elapsed;
        }
    }
}

void Simulation::Move(Aircraft& a) {
    FlightControls controls = a.controls;
    if (a.life == LifeState::Falling) {
        a.fallTime += kTick;
        controls.throttle = 0.25;
        controls.pitch = 0.25 * std::sin(a.fallTime * 1.3);
        controls.roll = 0.0;
        controls.yaw = 0.0;
        controls.brakes = false;
    }
    StepFlight(*a.spec, a.flight, controls, world_.terrain, Time());
    ResolveContacts(a);
    if (a.bodyIntact) StepFires(a);
}

void Simulation::StepWeapons() {
    for (Aircraft& a : aircraft_) {
        if (a.Present()) combat_.StepGuns(a);
    }
    combat_.StepProjectiles(world_, aircraft_);
    combat_.StepDebris(world_);
}

void Simulation::StepStaged(const std::function<void(Aircraft&)>& place) {
    ++tick_;
    for (Aircraft& a : aircraft_) {
        a.previousPose = a.flight.pose;
        a.hitFlash += kTick;
        if (!a.Present()) continue;
        if (a.life == LifeState::Flying) place(a);
        else Move(a);
    }
    StepWeapons();
}

void Simulation::Step(const PilotKeys& keys) {
    ++tick_;
    const double time = Time();
    for (Aircraft& a : aircraft_) {
        a.previousPose = a.flight.pose;
        a.hitFlash += kTick;
    }

    if (keys.Has(Key::Start)) mission_.Start();
    if (keys.Has(Key::NextTarget)) SelectNextTarget();

    // Player controls
    Aircraft& player = Player();
    if (player.Alive()) {
        PilotKeys active = keys;
        if (mission_.Phase() == MissionPhase::Ready) {
            active = {};
            active.Set(Key::Brakes);  // Automatic parking brake
        } else if (mission_.Phase() == MissionPhase::Complete) {
            active = {};
            active.Set(Key::ThrottleDown);
            active.Set(Key::Brakes);
        }
        player.controls = controls_.Update(active, *player.spec, player.flight);
        player.trigger = active.Has(Key::Fire) && !player.flight.mainWheelsOnGround;
        if (active.Has(Key::FireRocket) && !player.flight.mainWheelsOnGround) combat_.LaunchRocket(player);
    } else {
        player.trigger = false;
    }

    // Opponents
    for (int id = 1; id < kAircraftCount; ++id) {
        Aircraft& a = aircraft_[static_cast<size_t>(id)];
        if (!a.Alive()) {
            a.trigger = false;
            FlightCoordination& group = coordination_[id <= 2 ? 0 : 1];
            if (group.attacker == id) group.attacker = -1;
            continue;
        }
        int leader = id <= 2 ? 1 : 3;
        if (!aircraft_[static_cast<size_t>(leader)].Alive()) leader = id;
        const AiContext context{world_, aircraft_, coordination_[id <= 2 ? 0 : 1], time, tick_, leader, mission_.Airborne() && !player.flight.onGround};
        a.controls = pilots_[static_cast<size_t>(id)].Update(context, a);
    }

    // Motion
    for (Aircraft& a : aircraft_) {
        if (a.Present()) Move(a);
    }
    ResolveAirCollisions();
    StepWeapons();

    // Tire smoke from hard touchdowns and locked wheels
    smokeTimer_ -= kTick;
    if (smokeTimer_ <= 0.0 && player.bodyIntact) {
        for (size_t i = 0; i < 2; ++i) {
            const WheelState& wheel = player.flight.wheel[i];
            if (!wheel.contact || wheel.slip < 9.0) continue;
            smokeTimer_ = 0.025;
            const Vec3d local = player.spec->wheels[i].axle - Vec3d{0, player.spec->wheels[i].radius, 0};
            combat_.events.push_back({EventType::TireSmoke, player.flight.pose.ToWorld(local), player.PointVelocity(local), {0, 1, 0}, static_cast<float>(Saturate(wheel.slip / 40.0)), kPlayer});
        }
    }

    if (player.life != LifeState::Flying && mission_.Running()) mission_.Fail(FailureReason::AircraftDestroyed);
    const MissionCommands commands = mission_.Update(aircraft_, combat_);
    if (commands.spawnChannelFlight) SpawnChannelFlight();
    if (commands.spawnStrikeFlight) SpawnStrikeFlight();
    UpdateSelection();
}

uint64_t Simulation::Digest() const {
    uint64_t hash = 1469598103934665603ull;
    const auto mix = [&](double v) {
        hash ^= std::bit_cast<uint64_t>(v);
        hash *= 1099511628211ull;
    };
    for (const Aircraft& a : aircraft_) {
        mix(static_cast<double>(static_cast<int>(a.life)));
        if (a.life == LifeState::Inactive) continue;
        const FlightState& s = a.flight;
        for (const double v : {s.pose.position.x, s.pose.position.y, s.pose.position.z, s.velocity.x, s.velocity.y, s.velocity.z, s.pose.orientation.x,
                               s.pose.orientation.y, s.pose.orientation.z, s.pose.orientation.w}) {
            mix(v);
        }
        for (const double v : a.integrity) mix(v);
        mix(a.RoundsLeft());
        mix(a.RocketsLeft());
    }
    mix(mission_.Score());
    mix(static_cast<double>(static_cast<int>(mission_.Phase())));
    return hash;
}

}  // namespace bw
