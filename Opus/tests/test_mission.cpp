// Mission script, opponents' sight, boundaries, landing rules, failure, retry and the best score file.
#include <cstdio>
#include <memory>

#include "sim/best_score.h"
#include "sim/simulation.h"
#include "test_pilot.h"
#include "test_support.h"

namespace bw {
namespace {

PilotKeys Press(Key key) {
    PilotKeys keys;
    keys.Set(key);
    return keys;
}

/// Mission in progress with the player already in the air. Only used by fixtures.
std::unique_ptr<Simulation> Airborne(const World& world, const Vec3d& position, double heading = 0.0, double speed = 100.0) {
    auto s = std::make_unique<Simulation>(world);
    s->Step(Press(Key::Start));
    s->Player().flight = MakeAirborne(SpecOf(AircraftType::Kestrel), position, heading, speed);
    s->Player().previousPose = s->Player().flight.pose;
    s->Step({});
    return s;
}

/// Keeps the player at one place while the rest of the world continues.
void Hold(Simulation& s, const Vec3d& position, double heading, double seconds) {
    for (int i = 0; i < static_cast<int>(seconds * kTicksPerSecond); ++i) {
        s.Player().flight = MakeAirborne(SpecOf(AircraftType::Kestrel), position, heading, 100.0);
        s.Step({});
        s.Weapons().events.clear();
    }
}

void Destroy(Simulation& s, int id) { s.Weapons().DamagePart(s.AllAircraft()[static_cast<size_t>(id)], Part::Fuselage, 1000.0, s.AllAircraft()[static_cast<size_t>(id)].Position(), kPlayer); }

int Active(const Simulation& s) {
    int count = 0;
    for (const Aircraft& a : s.AllAircraft()) count += a.id != kPlayer && a.life != LifeState::Inactive ? 1 : 0;
    return count;
}

void TestStart(TestReport& r, const World& world) {
    r.Section("Start, waves and target selection");
    Simulation s(world);
    const Vec3d start = s.Player().Position();
    for (int i = 0; i < 5 * kTicksPerSecond; ++i) s.Step(Press(Key::ThrottleUp));
    r.Check("READY keeps the aircraft parked and the clock stopped", s.MissionState().Phase() == MissionPhase::Ready && s.MissionState().Time() == 0.0 && Distance(start, s.Player().Position()) < 0.02 && s.Controls().Throttle() == 0.0);
    r.Check("Start position is (0, -690) on the runway with TAKEOFF flaps", std::abs(start.x) < 1e-9 && std::abs(start.z - 690.0) < 1e-9 && s.Controls().Flaps() == FlapSetting::Takeoff && Active(s) == 0);
    s.Step(Press(Key::Start));
    s.Step({});
    r.Check("Enter releases the brake and starts the clock", s.MissionState().Phase() == MissionPhase::TakeOff && s.MissionState().Time() > 0.0);

    auto m = Airborne(world, FromEna(0.0, 940.0, 300.0));
    int early = 0;
    double crossed = 0.0;
    while (crossed == 0.0 && m->Time() < 5.0) {
        m->Step({});
        if (Active(*m) > 0) crossed = -m->Player().Position().z;
        else early = Active(*m);
    }
    const Aircraft &lead = m->AllAircraft()[1], &wing = m->AllAircraft()[2];
    r.Check("Two fighters appear when the player first crosses north 1,000 m", early == 0 && crossed >= 1000.0 && crossed < 1002.0 && Active(*m) == 2, std::format("at north {:.1f} m", crossed));
    r.Check("Their positions, course and speed follow the script", Distance(lead.Position(), FromEna(-320, 4700, 720)) < 2.0 && Distance(wing.Position(), FromEna(260, 4950, 860)) < 2.0 &&
                std::abs(std::abs(WrapAngle(lead.flight.Heading())) - kPi) < 0.02 && std::abs(MsToKmh(lead.flight.airspeed) - 320.0) < 12.0,
            std::format("{:.0f} km/h", MsToKmh(lead.flight.airspeed)));
    r.Check("The closer fighter is selected", m->SelectedTarget() == 1);
    m->Step(Press(Key::NextTarget));
    const int second = m->SelectedTarget();
    m->Step(Press(Key::NextTarget));
    r.Check("TAB cycles through living opponents", second == 2 && m->SelectedTarget() == 1);
    Destroy(*m, 1);
    m->Step({});
    const bool switched = m->SelectedTarget() == 2;
    m->Step(Press(Key::NextTarget));
    r.Check("A destroyed fighter leaves the target list at once", switched && m->SelectedTarget() == 2 && m->MissionState().Score() == 1000);
    for (int i = 0; i < 12 * kTicksPerSecond; ++i) m->Step({});
    r.Check("Further damage to a wreck does not score again", m->MissionState().Score() == 1000 && m->MissionState().Destroyed() == 1);
    Destroy(*m, 2);
    m->Step({});
    m->Step({});
    const Aircraft &manta = m->AllAircraft()[3], &escort = m->AllAircraft()[4];
    r.Check("The strike formation follows after both fighters", m->MissionState().Phase() == MissionPhase::Intercept && manta.Alive() && escort.Alive() && manta.spec->type == AircraftType::Manta && Active(*m) == 4);
    r.Check("It starts at its nominal position when the player is far away", Distance(manta.Position(), FromEna(1900, 9600, 1150)) < 3.0 && Distance(escort.Position(), FromEna(2180, 9850, 1280)) < 3.0);
    Destroy(*m, 3);
    Destroy(*m, 4);
    m->Step({});
    m->Step({});
    r.Check("The return phase begins after all four opponents", m->MissionState().Phase() == MissionPhase::ReturnToBase && m->MissionState().Score() == 5000 && m->MissionState().Marker().active &&
                Distance(m->MissionState().Marker().position, FromEna(0, -3300, 178)) < 0.01, std::format("score {}", m->MissionState().Score()));

    // Formation spawn with the player close to the nominal positions
    double nearest = 1e9, farthest = 0.0, lowest = 1e9;
    Random random(kWorldSeed, 710);
    for (int i = 0; i < 400; ++i) {
        const Vec3d player = FromEna(1900.0 + random.Range(-2500.0, 2500.0), 9600.0 + random.Range(-2500.0, 2500.0), random.Range(100.0, 3500.0));
        const auto at = Simulation::StrikeSpawnPositions(player);
        for (const Vec3d& p : at) {
            nearest = std::min(nearest, Distance(p, player));
            farthest = std::max(farthest, std::hypot(p.x, -p.z - 3500.0));
            lowest = std::min(lowest, p.y - world.terrain.SurfaceHeight(p.x, p.z));
        }
    }
    r.Check("The formation never appears within 2 km of the player", nearest >= 2000.0 && farthest < 12000.0 && lowest > 200.0, std::format("nearest {:.0f} m, {:.0f} m from the patrol center, {:.0f} m above ground", nearest, farthest, lowest));
}

void TestSight(TestReport& r, const World& world) {
    r.Section("Opponents and clouds");
    // The densest place of the bank west of the channel
    Vec3d inside = FromEna(-2300, 4500, 1000);
    double density = 0.0;
    for (double east = -3000.0; east < -1700.0; east += 60.0) {
        for (double north = 3800.0; north < 5400.0; north += 60.0) {
            const double d = world.clouds.Density(FromEna(east, north, 1050.0), 10.0) * world.clouds.Density(FromEna(east + 200.0, north, 1050.0), 10.0);
            if (d > density) {
                density = d;
                inside = FromEna(east, north, 1050.0);
            }
        }
    }
    auto s = Airborne(world, FromEna(-600.0, 3000.0, 1050.0));
    s->Step({});
    const auto pin = [&](const Vec3d& at, double seconds) {
        // Both aircraft are held in place, only the pilot thinks.
        for (int i = 0; i < static_cast<int>(seconds * kTicksPerSecond); ++i) {
            const Vec3d eye = FromEna(inside.x + 1500.0, -inside.z, 1050.0);
            s->AllAircraft()[1].flight = MakeAirborne(SpecOf(AircraftType::Viper), eye, HeadingOf(at - eye), 90.0);
            s->Player().flight = MakeAirborne(SpecOf(AircraftType::Kestrel), at, 0.0, 90.0);
            s->Step({});
            s->Weapons().events.clear();
        }
    };
    if (Active(*s) == 0) s->SpawnChannelFlight();
    const Vec3d open = FromEna(inside.x + 1500.0, -inside.z - 900.0, 1050.0);
    pin(open, 1.5);
    const bool before = s->Pilot(1).SeesTarget();
    pin(inside, 2.0);
    const bool lost = !s->Pilot(1).SeesTarget();
    pin(open, 2.0);
    r.Check("A fighter sees the player in clear air", before);
    r.Check("It loses sight when the player hides in a cloud", lost, std::format("cloud density {:.2f}", std::sqrt(density)));
    r.Check("It finds the player again after he leaves the cloud", s->Pilot(1).SeesTarget());
}

void TestBoundary(TestReport& r, const World& world) {
    r.Section("Patrol area");
    auto s = Airborne(world, FromEna(10800.0, 3500.0, 900.0));
    r.Check("No warning inside the area", !s->MissionState().NearBoundary() && !s->MissionState().OutsideArea());
    Hold(*s, FromEna(11100.0, 3500.0, 900.0), 0.0, 0.1);
    r.Check("Warning 1 km before the lateral boundary", s->MissionState().NearBoundary() && !s->MissionState().OutsideArea());
    Hold(*s, FromEna(12100.0, 3500.0, 900.0), 0.0, 5.0);
    const double countdown = s->MissionState().BoundaryCountdown();
    r.Check("A 20-second countdown runs outside", s->MissionState().OutsideArea() && std::abs(countdown - 15.0) < 0.1, std::format("{:.1f} s left after 5 s", countdown));
    Hold(*s, FromEna(11800.0, 3500.0, 900.0), 0.0, 0.1);
    r.Check("Returning cancels the countdown", !s->MissionState().OutsideArea() && s->MissionState().BoundaryCountdown() == Mission::kBoundaryGrace && s->MissionState().Running());
    Hold(*s, FromEna(0.0, 3500.0, 3750.0), 0.0, 0.1);
    const bool warned = s->MissionState().NearBoundary();
    Hold(*s, FromEna(0.0, 3500.0, 4050.0), 0.0, 0.1);
    r.Check("The ceiling warns at 3,700 m and ends at 4,000 m", warned && s->MissionState().OutsideArea());
    Hold(*s, FromEna(12100.0, 3500.0, 900.0), 0.0, 21.0);
    r.Check("Staying outside for 20 s fails the mission", s->MissionState().Phase() == MissionPhase::Failed && s->MissionState().Failure() == FailureReason::LeftPatrolArea, FailureText(s->MissionState().Failure()));
}

/// Return phase with all opponents gone and the player in the air near the runway.
std::unique_ptr<Simulation> Returning(const World& world) {
    auto s = Airborne(world, FromEna(0.0, 1100.0, 300.0));
    s->Step({});
    Destroy(*s, 1);
    Destroy(*s, 2);
    s->Step({});
    s->Step({});
    Destroy(*s, 3);
    Destroy(*s, 4);
    s->Step({});
    s->Step({});
    return s;
}

/// Puts the player on the wheels with a forward speed.
void Roll(Simulation& s, double east, double north, double speed) {
    FlightState f = MakeParked(SpecOf(AircraftType::Kestrel), FromEna(east, north, geo::kRunwayAltitude), 0.0);
    f.velocity = {0.0, 0.0, -speed};
    for (auto& wheel : f.wheel) wheel.spinRate = speed / 0.36;
    s.Player().flight = f;
    s.Player().previousPose = f.pose;
}

void TestLanding(TestReport& r, const World& world) {
    r.Section("Landing rules");
    {
        auto s = Returning(world);
        const bool returning = s->MissionState().Phase() == MissionPhase::ReturnToBase;
        Roll(*s, 1.0, -300.0, 20.0);
        double slow = -1.0;
        while (s->Time() < 60.0 && !s->MissionState().Finished()) {
            s->Step(Press(Key::Brakes));
            if (slow < 0.0 && s->Player().flight.groundSpeed < Mission::kStopSpeed) slow = s->MissionState().Time();
        }
        r.Check("Standing on the runway for 3 s completes the mission", returning && s->MissionState().Phase() == MissionPhase::Complete && std::abs(s->MissionState().Time() - slow - 3.0) < 0.05,
                std::format("{:.2f} s below 25 km/h", s->MissionState().Time() - slow));
        r.Check("Landing scores 1,000 points, a soft centered touchdown 500 more", s->MissionState().Score() == 6500 && s->MissionState().Result().landingScore == 1500, std::format("total {}", s->MissionState().Score()));
        r.Check("Accuracy without shots is zero", s->MissionState().Result().roundsFired == 0 && s->MissionState().Result().Accuracy() == 0.0);
    }
    {
        auto s = Returning(world);
        Roll(*s, 12.0, -300.0, 20.0);
        while (s->Time() < 60.0 && !s->MissionState().Finished()) s->Step(Press(Key::Brakes));
        r.Check("A landing 12 m off the centerline earns no precision bonus", s->MissionState().Phase() == MissionPhase::Complete && s->MissionState().Score() == 6000);
    }
    {
        auto s = Returning(world);
        Roll(*s, 70.0, -100.0, 12.0);
        for (int i = 0; i < 25 * kTicksPerSecond; ++i) s->Step(Press(Key::Brakes));
        r.Check("A stop beside the runway does not count", s->MissionState().Phase() == MissionPhase::ReturnToBase && s->Player().flight.groundSpeed < 1.0 && s->Player().Alive(), std::format("{:.0f} m east of the centerline", s->Player().Position().x));
    }
    {
        // Real approach from 60 m with ordinary flight physics and a steep, fast touchdown
        auto s = Returning(world);
        FlightState f = MakeAirborne(SpecOf(AircraftType::Kestrel), FromEna(0.0, -700.0, 24.0), 0.0, KmhToMs(170));
        f.gear = 1.0;
        f.flap = 1.0;
        f.velocity.y = -6.5;
        f.throttle = 0.0;
        s->Player().flight = f;
        s->Player().controls.gearDown = true;
        bool smoke = false;
        double highest = 0.0;
        bool touched = false;
        for (int i = 0; i < 6 * kTicksPerSecond && s->Player().Alive(); ++i) {
            s->Step({});
            for (const SimEvent& e : s->Weapons().events) smoke |= e.type == EventType::TireSmoke;
            s->Weapons().events.clear();
            touched |= s->Player().flight.mainWheelsOnGround;
            if (touched) highest = std::max(highest, s->Player().flight.heightAboveGround);
        }
        r.Check("A hard touchdown bounces and smokes", touched && smoke && highest > 2.05, std::format("sink {:.1f} m/s, bounce to {:.1f} m", s->MissionState().TouchdownSink(), highest - 1.98));
        r.Check("It cannot earn the precision bonus", !s->MissionState().PrecisionLanding());
    }
}

void TestFailure(TestReport& r, const World& world, const std::string& directory) {
    r.Section("Failure, retry and records");
    {
        auto s = Airborne(world, FromEna(0.0, 1500.0, 600.0));
        for (GunState& gun : s->Player().guns) gun.rounds = 2;
        s->Player().rocketOnRail.fill(false);
        bool waited = true;
        double empty = -1.0;
        PilotKeys fire = Press(Key::Fire);
        for (int i = 0; i < 30 * kTicksPerSecond && !s->MissionState().Finished(); ++i) {
            const Vec3d at = FromEna(0.0, 1500.0, 600.0);
            s->Player().flight = MakeAirborne(SpecOf(AircraftType::Kestrel), at, 0.0, 100.0);
            s->Player().integrity = s->Player().spec->integrity;
            s->Step(fire);
            s->Weapons().events.clear();
            if (empty < 0.0 && s->Player().RoundsLeft() == 0) empty = s->Time();
            if (s->MissionState().Finished()) waited = s->Weapons().LiveRounds(kPlayer) == 0 && s->Time() - empty > 2.0;
        }
        r.Check("Empty weapons fail the mission after all projectiles are gone", s->MissionState().Failure() == FailureReason::OutOfAmmunition && waited, std::format("{:.1f} s after the last round", s->Time() - empty));
    }
    Simulation fresh(world);
    const uint64_t initial = fresh.Digest();
    auto s = Airborne(world, FromEna(0.0, 1200.0, 400.0));
    for (int i = 0; i < 300; ++i) s->Step(Press(Key::Fire));
    s->Weapons().DamagePart(s->Player(), Part::Fuselage, 1000.0, s->Player().Position(), 1);
    s->Step({});
    r.Check("Destruction of the player fails the mission", s->MissionState().Phase() == MissionPhase::Failed && s->MissionState().Failure() == FailureReason::AircraftDestroyed, FailureText(s->MissionState().Failure()));
    const double frozen = s->MissionState().Time();
    for (int i = 0; i < 3 * kTicksPerSecond; ++i) s->Step({});
    r.Check("The aftermath continues without mission time", s->MissionState().Time() == frozen && s->MissionState().SinceFinished() > 2.9);
    s->Reset();
    r.Check("Retry restores the exact initial state", s->Digest() == initial && s->Tick() == 0 && s->MissionState().Phase() == MissionPhase::Ready && s->Weapons().LiveDebris() == 0 && s->Weapons().LiveRounds() == 0 &&
                s->Player().RoundsLeft() == 1600 && s->Player().RocketsLeft() == 8);

    const std::string path = directory + "/breakwater_test_best_score.txt";
    std::remove(path.c_str());
    BestScore score;
    score.Load(path);
    const bool none = score.Value() == 0;
    const bool first = score.Submit(6000), lower = score.Submit(5000);
    BestScore again;
    again.Load(path);
    r.Check("Best score survives a restart of the program", none && first && !lower && again.Value() == 6000, std::format("{} points", again.Value()));
    std::remove(path.c_str());
}

}  // namespace

void TestMission(TestReport& report, const World& world, const std::string& temporaryDirectory) {
    TestStart(report, world);
    TestSight(report, world);
    TestBoundary(report, world);
    TestLanding(report, world);
    TestFailure(report, world, temporaryDirectory);
}

}  // namespace bw
