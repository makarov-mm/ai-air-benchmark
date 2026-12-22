// Guns, rockets, hit detection, damage, structural failure and debris. Everything here is an isolated fixture:
// aircraft are placed directly and move in straight lines while the real weapon and damage code runs.
#include <algorithm>
#include <memory>

#include "sim/simulation.h"
#include "test_support.h"

namespace bw {
namespace {

/// Firing range high above open water.
class FiringRange {
public:
    explicit FiringRange(const World& world) : simulation(std::make_unique<Simulation>(world)) {
        for (Aircraft& a : simulation->AllAircraft()) a.life = LifeState::Inactive;
    }

    Aircraft& Place(int id, AircraftType type, const Vec3d& position, double heading, double speed) {
        simulation->Spawn(id, type, MakeAirborne(SpecOf(type), position, heading, speed));
        Aircraft& a = simulation->AllAircraft()[static_cast<size_t>(id)];
        a.flight.pose.orientation = QuatFromHeadingPitchBank(heading, 0.0, 0.0);
        a.previousPose = a.flight.pose;
        return a;
    }
    void Step() {
        simulation->StepStaged([](Aircraft& a) { a.flight.pose.position += a.flight.velocity * kTick; });
        for (const SimEvent& e : Guns().events) log.push_back(e);
        Guns().events.clear();
    }
    void Run(double seconds) {
        for (int i = 0; i < static_cast<int>(seconds * kTicksPerSecond + 0.5); ++i) Step();
    }
    int Events(EventType type, int aircraft = -2) const {
        return static_cast<int>(std::count_if(log.begin(), log.end(), [&](const SimEvent& e) { return e.type == type && (aircraft == -2 || e.aircraft == aircraft); }));
    }
    Combat& Guns() { return simulation->Weapons(); }

    std::unique_ptr<Simulation> simulation;
    std::vector<SimEvent> log;
};

const Vec3d kRangeOrigin = FromEna(11000.0, -5000.0, 1200.0);

void TestGuns(TestReport& r, const World& world) {
    r.Section("Guns");
    {
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, kRangeOrigin, 0.0, 100.0);
        shooter.trigger = true;
        range.Run(1.0);
        int tracers = 0, live = 0;
        for (const Round& round : range.Guns().Rounds()) {
            live += round.alive ? 1 : 0;
            tracers += round.alive && round.tracer ? 1 : 0;
        }
        const int first = range.Guns().Stats(kPlayer).roundsFired;
        r.Check("Four guns fire 12 rounds per second each", std::abs(first - 48) <= 4, std::format("{} rounds in the first second", first));
        r.Check("Every fifth round is a tracer", std::abs(tracers - live / 5) <= 1, std::format("{} of {}", tracers, live));
        range.Run(39.0);
        r.Check("Ammunition ends after 400 rounds per gun", range.Guns().Stats(kPlayer).roundsFired == 1600 && shooter.RoundsLeft() == 0, std::format("{} rounds fired", range.Guns().Stats(kPlayer).roundsFired));
    }
    {
        // Rounds are observed in the frame that keeps moving with the launch velocity of the aircraft.
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, kRangeOrigin, 0.0, 100.0);
        shooter.trigger = true;
        Vec2d sum, square;
        int crossed = 0;
        double speed = 0.0;
        for (int i = 0; i < 4 * kTicksPerSecond; ++i) {
            const Vec3d before = shooter.Position();
            range.Step();
            for (const Round& round : range.Guns().Rounds()) {
                if (!round.alive) continue;
                if (round.age < 1.5f * static_cast<float>(kTick)) speed = std::max(speed, Length(round.velocity - shooter.Velocity()));
                const double z0 = before.z - round.previous.z, z1 = shooter.Position().z - round.position.z;
                if (z0 < 300.0 && z1 >= 300.0) {
                    const double t = (300.0 - z0) / (z1 - z0);
                    const Vec3d p = Lerp(round.previous, round.position, t) - Lerp(before, shooter.Position(), t);
                    sum += {p.x, p.y};
                    square += {p.x * p.x, p.y * p.y};
                    ++crossed;
                }
            }
        }
        const Vec2d mean = sum / static_cast<double>(crossed);
        const double spread = std::sqrt((square.x + square.y) / crossed - mean.x * mean.x - mean.y * mean.y);
        r.Check("Guns converge 300 m ahead", crossed > 100 && std::abs(mean.x) < 0.25 && std::abs(mean.y) < 0.35, std::format("mean offset {:.2f} m right, {:.2f} m up", mean.x, mean.y));
        r.Measure("Dispersion at 300 m", spread, 0.2, 1.4, "m");
        r.Measure("Initial speed relative to the aircraft", speed, 805, 830, "m/s");
    }
}

void TestHits(TestReport& r, const World& world) {
    r.Section("Hit detection");
    {
        // A target crosses at high speed. The shooter aims at its right wing with the same lead solution as the display.
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, kRangeOrigin, 0.0, 110.0);
        Aircraft& target = range.Place(1, AircraftType::Viper, kRangeOrigin + Vec3d{-60.0, 0.0, -240.0}, Radians(90.0), 170.0);
        const Vec3d wing = target.flight.pose.ToWorld({3.2, -0.15, 0.1});
        Vec3d direction;
        double time = 0.0;
        const bool solved = SolveLead(shooter.Position(), shooter.Velocity(), wing, target.Velocity(), direction, time);
        shooter.flight.pose.orientation = LookRotation(direction, Vec3d{0, 1, 0});
        shooter.previousPose = shooter.flight.pose;
        shooter.trigger = true;
        range.Step();
        shooter.trigger = false;
        range.Run(0.6);
        const int hits = range.Events(EventType::RoundHit, 1);
        double damage = 0.0;
        for (size_t p = 0; p < kPartCount; ++p) damage += target.spec->integrity[p] - target.integrity[p];
        bool onWing = false;
        for (const SimEvent& e : range.log) onWing |= e.type == EventType::RoundHit && e.part == Part::WingRight;
        r.Check("Rounds hit a wing that crosses at 612 km/h", solved && hits > 0 && onWing, std::format("{} hits, flight time {:.2f} s", hits, time));
        r.Check("Each hit costs 8 points on the struck component only", std::abs(damage - 8.0 * hits) < 1e-9, std::format("{:.0f} points", damage));
        r.Check("Hits leave marks in aircraft coordinates", target.markCount >= hits && Length(target.marks[0].position) < 7.0f);
    }
    {
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, kRangeOrigin, 0.0, 110.0);
        Aircraft& target = range.Place(1, AircraftType::Viper, kRangeOrigin + Vec3d{0.0, 3.4, -200.0}, 0.0, 110.0);
        shooter.trigger = true;
        range.Run(0.8);
        r.Check("Rounds that pass 3 m below miss", range.Events(EventType::RoundHit) == 0 && target.Fraction(Part::Fuselage) == 1.0);
        VolumeHit hit;
        const auto probe = [&](double x, double z) {
            hit = {};
            return IntersectVolumes(target, {x, 4.0, z}, {x, -4.0, z}, hit);
        };
        r.Check("Empty space between wing and tail, ahead of the wing and beyond the tips is not solid", !probe(2.6, 2.9) && !probe(-2.4, -2.2) && !probe(5.9, 0.1) && !probe(0.0, -4.2));
        const bool wing = probe(3.0, 0.1) && hit.volume->part == Part::WingRight, engine = probe(0.0, -1.7) && hit.volume->part == Part::EngineLeft;
        const bool fuselage = probe(0.0, 1.4) && hit.volume->part == Part::Fuselage, tail = probe(0.0, 4.6) && hit.volume->part == Part::Tail;
        r.Check("Wing, engine, fuselage and tail are separate volumes", wing && engine && fuselage && tail);
    }
    {
        // The ridge of North Island stands between shooter and target.
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, FromEna(400.0, 6300.0, 130.0), Radians(90.0), 100.0);
        Aircraft& target = range.Place(1, AircraftType::Viper, FromEna(2600.0, 6300.0, 130.0), Radians(90.0), 100.0);
        const double ground = world.terrain.Height(400.0, -6300.0);
        shooter.flight.pose.position.y = std::max(130.0, ground + 25.0);
        shooter.trigger = true;
        range.Run(2.4);
        r.Check("Terrain stops rounds", range.Events(EventType::RoundGround) > 20 && target.Fraction(Part::Fuselage) == 1.0, std::format("{} ground impacts", range.Events(EventType::RoundGround)));
        range.log.clear();
    }
    {
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, FromEna(11000.0, -5000.0, 60.0), 0.0, 100.0);
        shooter.flight.pose.orientation = QuatFromHeadingPitchBank(0.0, Radians(-12.0), 0.0);
        shooter.trigger = true;
        range.Run(0.8);
        bool surface = range.Events(EventType::RoundWater) > 0;
        for (const SimEvent& e : range.log) surface &= e.type != EventType::RoundWater || std::abs(e.position.y) < 0.05;
        r.Check("Misses over the sea splash at the water surface", surface, std::format("{} splashes", range.Events(EventType::RoundWater)));
    }
}

void TestRockets(TestReport& r, const World& world) {
    r.Section("Rockets");
    {
        // Key presses through the normal simulation. The aircraft is lifted into the air for this fixture.
        Simulation s(world);
        PilotKeys start;
        start.Set(Key::Start);
        s.Step(start);
        s.Player().flight = MakeAirborne(SpecOf(AircraftType::Kestrel), FromEna(6000.0, 3500.0, 1500.0), 0.0, 110.0);
        PilotKeys press;
        press.Set(Key::FireRocket);
        std::vector<double> rails;
        const auto launch = [&] {
            const auto before = s.Player().rocketOnRail;
            s.Step(press);
            for (size_t i = 0; i < before.size(); ++i) {
                if (before[i] && !s.Player().rocketOnRail[i]) rails.push_back(s.Player().spec->rocketRails[i].x);
            }
        };
        const auto wait = [&](int ticks) {
            for (int i = 0; i < ticks; ++i) s.Step({});
        };
        launch();
        wait(60);
        r.Check("One key press fires one rocket", rails.size() == 1 && s.Weapons().Stats(kPlayer).rocketsFired == 1);
        launch();
        wait(10);
        launch();       // Within the minimum interval of 0.35 s
        r.Check("Second press within 0.35 s is ignored", rails.size() == 2);
        for (int i = 0; i < 9; ++i) {
            wait(kRocketIntervalTicks);
            launch();
        }
        bool alternating = rails.size() == 8, inward = rails.size() == 8;
        for (size_t i = 1; i < rails.size(); ++i) {
            alternating &= rails[i] * rails[i - 1] < 0.0;
            inward &= std::abs(rails[i]) <= std::abs(rails[i - 1]) + 1e-9;
        }
        r.Check("Eight rockets leave alternating wings from the outer rails inward", alternating && inward && s.Player().RocketsLeft() == 0, std::format("{} launched after 12 presses", rails.size()));
    }
    {
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, kRangeOrigin, 0.0, 100.0);
        range.Place(1, AircraftType::Viper, kRangeOrigin + Vec3d{160.0, 20.0, -500.0}, Radians(20.0), 90.0);
        const Vec3d launchVelocity = shooter.Velocity();
        range.Guns().LaunchRocket(shooter);
        const auto rocket = [&]() -> const Rocket& { return range.Guns().Rockets()[0]; };
        const Vec3d thrust = rocket().thrustDirection;
        range.Run(kRocketBoostTime);
        const double speed = Length(rocket().velocity - launchVelocity + Vec3d{0, kGravity * kRocketBoostTime, 0});
        r.Measure("Speed gained after 1.2 s of thrust", speed, 405, 430, "m/s");
        const Vec3d course = Normalize(rocket().velocity - launchVelocity + Vec3d{0, kGravity * kRocketBoostTime, 0});
        r.Check("Rockets do not steer toward a target", rocket().thrustDirection == thrust && Dot(course, thrust) > 0.99999);
        range.Run(kRocketLifetime - kRocketBoostTime - 0.1);
        const bool before = range.Guns().LiveRockets() == 1 || range.Events(EventType::WaterExplosion) == 1;
        range.Run(0.3);
        r.Check("Rockets expire after 8 s", before && range.Guns().LiveRockets() == 0);
    }
    {
        // Straight shot along the gunsight into the fuselage of a target that flies ahead
        FiringRange range(world);
        Aircraft& shooter = range.Place(kPlayer, AircraftType::Kestrel, kRangeOrigin, 0.0, 100.0);
        Aircraft& target = range.Place(3, AircraftType::Manta, kRangeOrigin + Vec3d{0.0, -0.1, -290.0}, 0.0, 100.0);
        target.flight.velocity = shooter.flight.velocity;
        range.Guns().LaunchRocket(shooter);
        range.Run(2.5);
        r.Check("A direct hit detonates once", range.Events(EventType::Explosion) == 1 && range.Guns().Stats(kPlayer).rocketsHit == 1);
        double most = 0.0;
        size_t struck = 0;
        for (size_t p = 0; p < kPartCount; ++p) {
            const double lost = target.spec->integrity[p] - target.integrity[p];
            if (lost > most) {
                most = lost;
                struck = p;
            }
        }
        const double available = target.spec->integrity[struck];
        r.Check("Direct damage of 110 and one blast of at most 45 per component", most >= std::min(110.0, available) && most <= 155.0,
                std::format("{} lost {:.0f} of {:.0f} points", PartName(static_cast<Part>(struck)), most, available));
    }
}

void TestBlast(TestReport& r, const World& world) {
    r.Section("Blast damage");
    const auto damageAt = [&](double distance) {
        FiringRange range(world);
        Aircraft& target = range.Place(1, AircraftType::Viper, kRangeOrigin, 0.0, 100.0);
        range.Guns().Explode(world, range.simulation->AllAircraft(), target.flight.pose.ToWorld({5.32 + distance, 0.10, 0.1}), kPlayer, -1, EventType::Explosion);
        return target.spec->integrity[Index(Part::WingRight)] - target.integrity[Index(Part::WingRight)];
    };
    const double near = damageAt(0.2), close = damageAt(4.0), middle = damageAt(8.0), far_ = damageAt(12.0), outside = damageAt(14.5);
    r.Check("Blast falls smoothly from 45 points to zero at 14 m", near > 42.0 && near <= 45.0 && near > close && close > middle && middle > far_ && far_ > 0.0 && outside == 0.0,
            std::format("{:.1f}, {:.1f}, {:.1f}, {:.1f} and {:.1f} at 0.2, 4, 8, 12 and 14.5 m", near, close, middle, far_, outside));

    // Two points on both slopes of a breakwater, separated by its crest
    const Terrain& terrain = world.terrain;
    const std::span<const Vec2> wall = geo::NorthBreakwater();
    const auto above = [&](Vec2 p, double clearance) {
        const Vec3d at = FromEna(p.x, p.y, 0.0);
        return Vec3d{at.x, terrain.SurfaceHeight(at.x, at.z) + clearance, at.z};
    };
    bool found = false;
    Vec3d foot, top;
    for (size_t i = 1; i + 1 < wall.size() && !found; ++i) {
        const Vec2 along = Normalize(wall[i + 1] - wall[i - 1]), across{-along.y, along.x};
        for (float reach = 4.0f; reach < 8.0f && !found; reach += 0.5f) {
            foot = above(wall[i] + across * reach, 0.2);
            top = above(wall[i] - across * reach, 0.6);
            double t = 0.0;
            found = terrain.IntersectSegment(foot + Vec3d{0, 0.6, 0}, top, t);
        }
    }
    const auto damageAcross = [&](const Vec3d& shift) {
        FiringRange range(world);
        // The wings point away from the wall so that only the terrain decides.
        const Vec3d apart = Normalize(Vec3d{top.x - foot.x, 0.0, top.z - foot.z});
        Aircraft& target = range.Place(1, AircraftType::Viper, top + shift, HeadingOf(apart), 1.0);
        range.Guns().Explode(world, range.simulation->AllAircraft(), foot + shift, kPlayer, -1, EventType::WaterExplosion);
        double sum = 0.0;
        for (size_t p = 0; p < kPartCount; ++p) sum += target.spec->integrity[p] - target.integrity[p];
        return sum;
    };
    const double shielded = damageAcross({}), exposed = damageAcross({0.0, 30.0, 0.0});
    r.Check("Explosions do not pass through terrain", found && shielded == 0.0 && exposed > 10.0,
            found ? std::format("{:.0f} points behind a breakwater {:.1f} m away, {:.0f} points in the open", shielded, Distance(foot, top), exposed) : "no suitable place was found");
}

void TestDamage(TestReport& r, const World& world) {
    r.Section("Component damage and structural failure");
    {
        FiringRange range(world);
        Aircraft& target = range.Place(1, AircraftType::Viper, kRangeOrigin, 0.0, 100.0);
        const std::array<double, kPartCount> viper{100, 55, 55, 45, 50, 0}, manta{170, 85, 85, 65, 65, 65};
        r.Check("Integrity values of fighters and the Manta", target.spec->integrity == viper && SpecOf(AircraftType::Manta).integrity == manta && SpecOf(AircraftType::Kestrel).integrity == viper);
        range.Guns().DamagePart(target, Part::WingLeft, 54.0, target.Position(), kPlayer);
        const bool before = target.Alive() && !target.flight.health.Lost(Part::WingLeft);
        range.Guns().DamagePart(target, Part::WingLeft, 2.0, target.Position(), kPlayer);
        range.Step();
        int wings = 0;
        for (const Debris& d : range.Guns().DebrisPieces()) wings += d.alive && d.section == Section::WingLeft ? 1 : 0;
        r.Check("A wing separates exactly when its integrity reaches zero", before && target.flight.health.Lost(Part::WingLeft) && wings == 1 && !target.Alive() && target.life == LifeState::Falling);
        VolumeHit hit;
        r.Check("No invisible collision wing remains", !IntersectVolumes(target, {-3.0, 4.0, 0.1}, {-3.0, -4.0, 0.1}, hit) && IntersectVolumes(target, {3.0, 4.0, 0.1}, {3.0, -4.0, 0.1}, hit));
        FlightState& s = target.flight;
        for (int i = 0; i < kTicksPerSecond / 2; ++i) StepFlight(*target.spec, s, {}, world.terrain, i * kTick);
        r.Check("The remaining wing rolls the wreck toward the lost side", s.omega.z > 1.0, std::format("{:.1f} rad/s to the left", s.omega.z));
        range.Guns().DamagePart(target, Part::Fuselage, 500.0, target.Position(), kPlayer);
        wings = 0;
        int major = 0, light = 0;
        for (const Debris& d : range.Guns().DebrisPieces()) {
            if (!d.alive) continue;
            wings += d.section == Section::WingLeft ? 1 : 0;
            (d.section == Section::Shard ? light : major) += 1;
        }
        r.Check("Breakup does not duplicate the wing that already separated", wings == 1 && !target.bodyIntact);
        r.Check("Breakup produces major pieces and several dozen fragments", major >= 4 && major <= 9 && light >= 24, std::format("{} major pieces, {} fragments", major, light));
        r.Check("Destruction is reported once", range.Events(EventType::Destroyed) + static_cast<int>(std::count_if(range.Guns().events.begin(), range.Guns().events.end(), [](const SimEvent& e) { return e.type == EventType::Destroyed; })) == 1);
    }
    {
        FiringRange range(world);
        Aircraft& a = range.Place(1, AircraftType::Viper, kRangeOrigin, 0.0, 100.0);
        a.flight.engine[0].rpm = 2500.0;
        const auto power = [&](double fraction) {
            double sum = 0.0;
            for (int i = 0; i < 600; ++i) sum += EnginePowerFactor(fraction, i * 0.05);
            return sum / 600.0;
        };
        r.Check("Engine power falls below 60 percent integrity", power(1.0) == 1.0 && power(0.65) == 1.0 && power(0.45) < 0.95 && power(0.2) < power(0.45) && power(0.0) == 0.0,
                std::format("{:.2f} at 45 percent, {:.2f} at 20 percent", power(0.45), power(0.2)));
        range.Guns().DamagePart(a, Part::EngineLeft, 60.0, a.Position(), kPlayer);
        for (int i = 0; i < 4 * kTicksPerSecond; ++i) StepFlight(*a.spec, a.flight, {0.0, 0.0, 0.0, 1.0, false, false, FlapSetting::Up}, world.terrain, i * kTick);
        r.Check("A dead engine produces no thrust but the aircraft still flies", a.Alive() && a.flight.engine[0].thrust <= 0.0 && a.flight.pose.position.y > 900.0 && a.flight.engine[0].rpm < 1600.0,
                std::format("windmilling at {:.0f} rpm, sinking {:.1f} m/s", a.flight.engine[0].rpm, -a.flight.velocity.y));
    }
    {
        // Tail loss removes pitch and yaw control
        FiringRange range(world);
        Aircraft& a = range.Place(1, AircraftType::Viper, kRangeOrigin, 0.0, 100.0);
        range.Guns().DamagePart(a, Part::Tail, 46.0, a.Position(), kPlayer);
        r.Check("Losing the tail is an irreversible failure", a.life == LifeState::Falling && a.flight.health.Lost(Part::Tail));
    }
    {
        // Two aircraft collide
        FiringRange range(world);
        Simulation s(world);
        s.Spawn(1, AircraftType::Viper, MakeAirborne(SpecOf(AircraftType::Viper), FromEna(5000, 3000, 900), 0.0, 100.0));
        s.Spawn(2, AircraftType::Viper, MakeAirborne(SpecOf(AircraftType::Viper), FromEna(5000, 3060, 900.4), Radians(180.0), 100.0));
        for (int i = 0; i < kTicksPerSecond; ++i) s.Step({});
        const auto worst = [&](int id) {
            const Aircraft& a = s.AllAircraft()[static_cast<size_t>(id)];
            double lost = 0.0;
            for (size_t p = 0; p < kPartCount; ++p) lost = std::max(lost, a.spec->integrity[p] - a.integrity[p]);
            return lost;
        };
        r.Check("Head-on aircraft damage each other instead of passing through", worst(1) > 40.0 && worst(2) > 40.0, std::format("{:.0f} and {:.0f} points", worst(1), worst(2)));
    }
}

void TestDebris(TestReport& r, const World& world) {
    r.Section("Debris");
    {
        FiringRange range(world);
        for (int round = 0; round < 3; ++round) {
            for (int id = 1; id < kAircraftCount; ++id) {
                Aircraft& a = range.Place(id, id == 3 ? AircraftType::Manta : AircraftType::Viper, FromEna(11000.0 + id * 40.0, -5000.0, 260.0), 0.0, 100.0);
                range.Guns().DamagePart(a, Part::Fuselage, 900.0, a.Position(), kPlayer);
            }
            range.Run(0.2);
        }
        const int most = range.Guns().LiveDebris();
        r.Check("Twelve breakups stay within the debris pool", most > 100 && most <= Combat::kMaxDebris, std::format("{} live pieces", most));
        // Energy of every piece in the air. Wind may add a little, so the budget allows for it.
        double worst = 0.0;
        std::array<double, Combat::kMaxDebris> energy{};
        const auto specific = [](const Debris& d) { return 0.5 * LengthSq(d.velocity - geo::kWind) + kGravity * d.pose.position.y; };
        for (size_t i = 0; i < energy.size(); ++i) energy[i] = specific(range.Guns().DebrisPieces()[i]);
        bool finite = true;
        for (int tick = 0; tick < 50 * kTicksPerSecond; ++tick) {
            range.Step();
            for (size_t i = 0; i < energy.size(); ++i) {
                const Debris& d = range.Guns().DebrisPieces()[i];
                if (!d.alive) continue;
                finite &= IsFinite(d.pose.position) && IsFinite(d.velocity) && d.pose.orientation.IsFinite();
                if (!d.inWater) worst = std::max(worst, specific(d) - energy[i]);
                energy[i] = specific(d);
            }
        }
        r.Check("Falling pieces never gain energy", finite && worst < 0.7, std::format("largest gain per tick {:.3f} J/kg", worst));
        r.Check("All debris is removed after a while", range.Guns().LiveDebris() == 0, std::format("{} pieces after 50 s", range.Guns().LiveDebris()));
        r.Check("Major pieces splash into the sea", range.Events(EventType::DebrisWater) > 10, std::format("{} splashes", range.Events(EventType::DebrisWater)));
    }
    {
        // Wreckage on land bounces with less energy than it had before.
        FiringRange range(world);
        Aircraft& a = range.Place(1, AircraftType::Viper, FromEna(-300.0, 200.0, 45.0), 0.0, 90.0);
        a.flight.velocity.y = -20.0;
        range.Guns().DamagePart(a, Part::Fuselage, 900.0, a.Position(), kPlayer);
        double worst = 0.0;
        std::array<double, Combat::kMaxDebris> energy{};
        const auto specific = [&](const Debris& d) { return 0.5 * LengthSq(d.velocity - geo::kWind) + kGravity * d.pose.position.y; };
        for (size_t i = 0; i < energy.size(); ++i) energy[i] = specific(range.Guns().DebrisPieces()[i]);
        double lowest = 1e9;
        for (int tick = 0; tick < 12 * kTicksPerSecond; ++tick) {
            range.Step();
            for (size_t i = 0; i < energy.size(); ++i) {
                const Debris& d = range.Guns().DebrisPieces()[i];
                if (!d.alive || d.section == Section::Shard) continue;
                worst = std::max(worst, specific(d) - energy[i]);
                energy[i] = specific(d);
                lowest = std::min(lowest, d.pose.position.y - world.terrain.Height(d.pose.position.x, d.pose.position.z));
            }
        }
        r.Check("Bouncing wreckage does not gain energy or sink into the ground", worst < 12.0 && lowest > -0.3, std::format("largest step {:.2f} J/kg, lowest point {:.2f} m", worst, lowest));
    }
}

void TestImpacts(TestReport& r, const World& world) {
    r.Section("Impacts at high speed");
    const auto dive = [&](const Vec3d& from, double speed) {
        Simulation s(world);
        PilotKeys start;
        start.Set(Key::Start);
        s.Step(start);
        FlightState f = MakeAirborne(SpecOf(AircraftType::Kestrel), from, 0.0, speed);
        f.pose.orientation = QuatFromHeadingPitchBank(0.0, Radians(-80.0), 0.0);
        f.velocity = f.pose.orientation.Forward() * speed;
        s.Player().flight = f;
        double lowest = 1e9;
        for (int i = 0; i < 8 * kTicksPerSecond && !s.MissionState().Finished(); ++i) {
            s.Step({});
            const Vec3d p = s.Player().Position();
            lowest = std::min(lowest, p.y - world.terrain.SurfaceHeight(p.x, p.z));
        }
        return std::pair{s.MissionState().Failure(), lowest};
    };
    const auto [land, landDepth] = dive(FromEna(-600.0, 6300.0, 900.0), 190.0);
    const auto [sea, seaDepth] = dive(FromEna(0.0, 3200.0, 900.0), 190.0);
    r.Check("A dive into the ground ends at the surface", land == FailureReason::CrashedIntoTerrain && landDepth > -1.7, std::format("deepest center position {:.2f} m", landDepth));
    r.Check("A dive into the sea ends at the surface", sea == FailureReason::CrashedIntoSea && seaDepth > -1.7, std::format("deepest center position {:.2f} m", seaDepth));

    // Belly landing with a gentle sink rate slides to a stop instead of exploding.
    Simulation s(world);
    PilotKeys start;
    start.Set(Key::Start);
    s.Step(start);
    FlightState f = MakeAirborne(SpecOf(AircraftType::Kestrel), FromEna(0.0, -600.0, geo::kRunwayAltitude + 1.6), 0.0, KmhToMs(150));
    f.flap = 1.0;
    f.throttle = 0.0;
    f.velocity.y = -1.0;
    s.Player().flight = f;
    PilotKeys gear;
    gear.Set(Key::ToggleGear);
    s.Step(gear);
    double slide = 0.0;
    bool intactWhenStopped = false;
    for (int i = 0; i < 40 * kTicksPerSecond && !s.MissionState().Finished(); ++i) {
        s.Step({});
        slide = -s.Player().Position().z + 600.0;
        intactWhenStopped = s.Player().bodyIntact;
    }
    r.Check("A gentle belly landing ends as a sliding wreck", intactWhenStopped && s.MissionState().Failure() == FailureReason::Wrecked, std::format("stopped after {:.0f} m, engine {:.0f} percent", slide, s.Player().Fraction(Part::EngineLeft) * 100.0));
}

}  // namespace

void TestWeapons(TestReport& report, const World& world) {
    TestGuns(report, world);
    TestHits(report, world);
    TestRockets(report, world);
    TestBlast(report, world);
    TestDamage(report, world);
    TestDebris(report, world);
    TestImpacts(report, world);
}

}  // namespace bw
