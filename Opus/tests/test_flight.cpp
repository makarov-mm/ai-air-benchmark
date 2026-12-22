// Flight model, ground handling and the Kestrel tuning targets. All measurements use StepFlight, the same function as the game.
#include "sim/autopilot.h"
#include "sim/pilot_input.h"
#include "sim/simulation.h"
#include "test_pilot.h"
#include "test_support.h"

namespace bw {
namespace {

constexpr double kOpenSeaEast = 11600.0, kOpenSeaNorth = -6000.0;

/// Clean measurement flight over open water.
FlightState AboveSea(AircraftType type, double altitude, double kmh) { return MakeAirborne(SpecOf(type), FromEna(kOpenSeaEast, kOpenSeaNorth, altitude), 0.0, KmhToMs(kmh)); }

double AirEnergy(const FlightState& s) { return 0.5 * LengthSq(s.velocity - geo::kWind) + kGravity * s.pose.position.y; }

void TestIdle(TestReport& r, const World& world) {
    r.Section("Ground handling");
    const AircraftSpec& spec = SpecOf(AircraftType::Kestrel);
    FlightState s = MakeParked(spec, FromEna(0.0, geo::kPlayerStartNorth, geo::kRunwayAltitude), 0.0);
    const Vec3d start = s.pose.position;
    const double pitch = s.Pitch();
    PlayerControls controls;
    PilotKeys keys;
    keys.Set(Key::Brakes);
    for (int i = 0; i < 60 * kTicksPerSecond; ++i) StepFlight(spec, s, controls.Update(keys, spec, s), world.terrain, i * kTick);
    r.Check("Parked aircraft stays put for 60 s with the engine idling", Distance(s.pose.position, start) < 0.05 && std::abs(s.Pitch() - pitch) < 0.01 && s.IsFinite(), std::format("moved {:.1f} mm", Distance(s.pose.position, start) * 1000.0));
    r.Check("All three wheels carry load", s.wheel[0].contact && s.wheel[1].contact && s.wheel[2].contact && s.engine[0].rpm > 500.0, std::format("engine at {:.0f} rpm", s.engine[0].rpm));

    // Braking from 100 km/h with the tail on the ground
    s = MakeParked(spec, FromEna(0.0, geo::kPlayerStartNorth, geo::kRunwayAltitude), 0.0);
    s.velocity = {0.0, 0.0, -KmhToMs(100)};
    for (auto& wheel : s.wheel) wheel.spinRate = KmhToMs(100) / 0.36;
    FlightControls stop;
    stop.brakes = true;
    stop.pitch = 0.6;
    const double from = s.pose.position.z;
    double time = 0.0, deepest = 1.0;
    while (s.groundSpeed > 0.5 || time < 0.5) {
        StepFlight(spec, s, stop, world.terrain, time);
        time += kTick;
        deepest = std::min(deepest, s.pose.orientation.Up().y);
        if (time > 60.0) break;
    }
    r.Measure("Braking distance from 100 km/h", from - s.pose.position.z, 40, 320, "m");
    r.Check("Aircraft neither noses over nor leaves the runway while braking", deepest > 0.93 && std::abs(s.pose.position.x) < 3.0 && !s.contact.active, std::format("{:.1f} s, {:.2f} m off the centerline", time, s.pose.position.x));
}

void TestTakeoff(TestReport& r, const World& world) {
    // The scripted pilot only presses keys. Physics, controls and mission are those of the game.
    static_cast<void>(world);
    Simulation simulation(world);
    TestPilotOptions options;
    options.fight = false;
    TestPilot pilot(options);
    double released = -1.0, roll = -1.0, liftSpeed = 0.0, rotation = 0.0, tail = 0.0, from = 0.0, gearTime = -1.0, gearStart = -1.0;
    bool finite = true, unhurt = true;
    while (simulation.Time() < 60.0) {
        const PilotKeys keys = pilot.Update(simulation);
        simulation.Step(keys);
        simulation.Weapons().events.clear();
        const FlightState& s = simulation.Player().flight;
        const double time = simulation.Time();
        finite = finite && s.IsFinite();
        unhurt = unhurt && simulation.Player().Fraction(Part::Fuselage) >= 1.0;
        if (released < 0.0 && simulation.MissionState().Running()) {
            released = time;
            from = s.pose.position.z;
        }
        if (released < 0.0) continue;
        if (tail == 0.0 && !s.wheel[2].contact && time - released > 1.0) tail = MsToKmh(s.indicatedAirspeed);
        if (rotation == 0.0 && keys.Has(Key::PitchUp) && s.onGround) rotation = MsToKmh(s.indicatedAirspeed);
        if (roll < 0.0 && !s.mainWheelsOnGround && time - released > 4.0) {
            roll = from - s.pose.position.z;
            liftSpeed = MsToKmh(s.indicatedAirspeed);
            r.Note(std::format("wheels leave the ground {:.1f} s after brake release", time - released));
        }
        if (gearStart < 0.0 && !simulation.Controls().GearDown()) gearStart = time;
        if (gearTime < 0.0 && s.gear <= 0.0) gearTime = time - gearStart;
    }
    r.Measure("Ground roll, TAKEOFF flaps, full throttle, 3 m/s headwind", roll, 350, 650, "m", TestKind::Gameplay);
    r.Measure("Tail lifts off", tail, 40, 140, "km/h indicated", TestKind::Gameplay);
    r.Measure("Rotation speed used by the scripted pilot", rotation, 150, 178, "km/h indicated", TestKind::Gameplay);
    r.Measure("Lift-off speed", liftSpeed, 150, 190, "km/h indicated", TestKind::Gameplay);
    r.Measure("Landing gear travel time", gearTime, 2.7, 3.4, "s", TestKind::Gameplay);
    const FlightState& s = simulation.Player().flight;
    r.Check("Aircraft climbs away intact", finite && unhurt && s.pose.position.y > 150.0 && !s.onGround, std::format("{:.0f} m and {:.0f} km/h after 60 s", s.pose.position.y, MsToKmh(s.airspeed)), TestKind::Gameplay);
}

double MeasureStall(const World& world, AircraftType type, FlapSetting flaps, bool gear) {
    // Slow deceleration in level flight until the aircraft can no longer hold its altitude.
    const AircraftSpec& spec = SpecOf(type);
    const double first = type == AircraftType::Manta ? 95.0 : 75.0;
    FlightState s = MakeAirborne(spec, FromEna(kOpenSeaEast, kOpenSeaNorth, 400), 0.0, first);
    s.flap = FlapTravel(flaps);
    s.gear = gear ? 1.0 : 0.0;
    Autopilot autopilot;
    double throttle = 0.5, slowest = 1e9, wanted = AngleForLift(spec, s, spec.mass * kGravity);
    s.pose.orientation = QuatFromHeadingPitchBank(0.0, wanted, 0.0);
    for (int i = 0; i < 260 * kTicksPerSecond; ++i) {
        const double time = i * kTick, effect = std::max(s.dynamicPressure * spec.wingArea * 4.7 / spec.mass, 1.0);
        throttle = Clamp(throttle + (first - time * 0.30 - s.airspeed) * 0.16 * kTick, 0.0, 0.85);
        const double error = Clamp((400.0 - s.pose.position.y) * 0.12, -1.5, 1.5) - s.velocity.y;
        wanted = Clamp(wanted + Clamp(error * 0.12, -0.15, 0.15) * kGravity / effect * kTick * 1.2, Radians(-3.0), Radians(26.0));
        FlightControls c;
        c.pitch = autopilot.HoldAlpha(s, wanted + error * 0.175 * kGravity / effect, 0.0);
        c.roll = Clamp(-2.0 * s.Bank() + 0.6 * s.omega.z, -1.0, 1.0);
        c.yaw = Clamp(3.0 * s.beta + 0.8 * s.omega.y, -1.0, 1.0);
        c.throttle = throttle;
        c.gearDown = gear;
        c.flaps = flaps;
        StepFlight(spec, s, c, world.terrain, time);
        if (time > 10.0 && s.velocity.y > -1.0) slowest = std::min(slowest, s.indicatedAirspeed);
        if (s.velocity.y < -5.0) break;
    }
    return MsToKmh(slowest);
}

double MeasureTopSpeed(const World& world, AircraftType type) {
    const AircraftSpec& spec = SpecOf(type);
    FlightState s = AboveSea(type, 60.0, type == AircraftType::Manta ? 324.0 : 432.0);
    Autopilot autopilot;
    for (int i = 0; i < 150 * kTicksPerSecond; ++i) {
        SteeringGoal goal;
        goal.fixedThrottle = 1.0;
        goal.direction = {0.0, Clamp((60.0 - s.pose.position.y) * 0.004 - s.velocity.y * 0.004, -0.1, 0.1), -1.0};
        StepFlight(spec, s, autopilot.Steer(spec, s, goal), world.terrain, i * kTick);
        if (s.pose.position.z < -9000.0) s.pose.position.z += 12000.0;     // Stay above open water
    }
    return MsToKmh(s.airspeed);
}

double MeasureClimb(const World& world, AircraftType type, double kmh) {
    const AircraftSpec& spec = SpecOf(type);
    FlightState s = AboveSea(type, 100.0, kmh);
    Autopilot autopilot;
    double slope = 0.1, altitude = 0.0;
    for (int i = 0; i < 45 * kTicksPerSecond; ++i) {
        const double error = s.airspeed - KmhToMs(kmh);
        slope = Clamp(slope + error * 0.02 * kTick, -0.1, 0.5);
        SteeringGoal goal;
        goal.fixedThrottle = 1.0;
        goal.direction = {0.0, std::sin(slope + error * 0.01), -std::cos(slope + error * 0.01)};
        StepFlight(spec, s, autopilot.Steer(spec, s, goal), world.terrain, i * kTick);
        if (i == 20 * kTicksPerSecond) altitude = s.pose.position.y;
    }
    return (s.pose.position.y - altitude) / 25.0;
}

double MeasureRoll(const World& world, AircraftType type, double kmh) {
    const AircraftSpec& spec = SpecOf(type);
    FlightState s = AboveSea(type, 800.0, kmh);
    FlightControls c;
    c.roll = 1.0;
    c.throttle = 0.9;
    c.gearDown = false;
    c.flaps = FlapSetting::Up;
    double sum = 0.0;
    for (int i = 0; i < 2 * kTicksPerSecond; ++i) {
        StepFlight(spec, s, c, world.terrain, i * kTick);
        if (i >= kTicksPerSecond / 2) sum -= s.omega.z;
    }
    return Degrees(sum / (1.5 * kTicksPerSecond));
}

void TestTuning(TestReport& r, const World& world) {
    r.Section("Kestrel K-1 tuning targets at sea level");
    r.Measure("Clean stall speed at 1 g", MeasureStall(world, AircraftType::Kestrel, FlapSetting::Up, false), 135, 155, "km/h indicated");
    r.Measure("Stall speed with LANDING flaps", MeasureStall(world, AircraftType::Kestrel, FlapSetting::Landing, true), 110, 130, "km/h indicated");
    const double top = MeasureTopSpeed(world, AircraftType::Kestrel), roll = MeasureRoll(world, AircraftType::Kestrel, 350.0);
    r.Measure("Maximum level speed, clean", top, 510, 570, "km/h true");
    r.Measure("Sustained climb at 280 km/h", MeasureClimb(world, AircraftType::Kestrel, 280.0), 14, 20, "m/s");
    r.Measure("Full aileron roll rate at 350 km/h", roll, 90, 130, "deg/s");

    r.Section("Opponent performance relative to the Kestrel");
    const double viperTop = MeasureTopSpeed(world, AircraftType::Viper), viperRoll = MeasureRoll(world, AircraftType::Viper, 350.0);
    r.Check("Viper V-3 rolls slightly faster", viperRoll > roll && viperRoll < roll * 1.35, std::format("{:.1f} against {:.1f} deg/s", viperRoll, roll));
    r.Check("Viper V-3 is slightly slower", viperTop < top && viperTop > top * 0.90, std::format("{:.1f} against {:.1f} km/h", viperTop, top));
    r.Measure("Manta M-2 maximum level speed", MeasureTopSpeed(world, AircraftType::Manta), 340, 380, "km/h true");
    r.Check("Manta M-2 rolls much slower", MeasureRoll(world, AircraftType::Manta, 300.0) < roll * 0.6, std::format("{:.1f} deg/s", MeasureRoll(world, AircraftType::Manta, 300.0)));
}

void TestManeuvers(TestReport& r, const World& world) {
    r.Section("Maneuvers with keyboard controls");
    const AircraftSpec& spec = SpecOf(AircraftType::Kestrel);
    const auto fly = [&](FlightState& s, PlayerControls& controls, Key key, bool held, double time) {
        PilotKeys keys;
        if (held) keys.Set(key);
        if (controls.Throttle() < 0.99) keys.Set(Key::ThrottleUp);
        StepFlight(spec, s, controls.Update(keys, spec, s), world.terrain, time);
    };

    // Full roll to the right
    FlightState s = AboveSea(AircraftType::Kestrel, 900.0, 350.0);
    PlayerControls controls;
    PilotKeys gearUp;
    gearUp.Set(Key::ToggleGear);
    gearUp.Set(Key::CycleFlaps);
    StepFlight(spec, s, controls.Update(gearUp, spec, s), world.terrain, 0.0);
    double angle = 0.0, time = 0.0;
    while (angle < 2.0 * kPi - 0.55 && time < 10.0) {
        fly(s, controls, Key::RollRight, true, time);
        angle -= s.omega.z * kTick;
        time += kTick;
    }
    for (double t = 0.0; t < 1.5; t += kTick) fly(s, controls, Key::RollRight, false, time + t);
    r.Check("Full roll ends near level flight", std::abs(s.Bank()) < Radians(35.0) && s.pose.position.y > 700.0, std::format("{:.1f} s, bank {:.0f} deg afterwards, altitude {:.0f} m", time, Degrees(s.Bank()), s.pose.position.y));

    // Loop: hold the stick back from a fast entry
    s = AboveSea(AircraftType::Kestrel, 900.0, 470.0);
    controls.Reset();
    StepFlight(spec, s, controls.Update(gearUp, spec, s), world.terrain, 0.0);
    double pitched = 0.0, highest = 0.0, peak = 0.0;
    bool finite = true, inverted = false;
    for (time = 0.0; time < 30.0 && pitched < 2.0 * kPi; time += kTick) {
        fly(s, controls, Key::PitchUp, true, time);
        pitched += s.omega.x * kTick;
        highest = std::max(highest, s.pose.position.y);
        peak = std::max(peak, s.loadFactor);
        inverted = inverted || s.pose.orientation.Up().y < -0.9;
        finite = finite && s.IsFinite();
    }
    r.Check("Loop from 470 km/h without touching the roll keys", finite && inverted && pitched >= 2.0 * kPi && std::abs(s.Bank()) < Radians(20.0),
            std::format("{:.1f} s, {:.0f} m gained at the top, {:.1f} g peak, bank {:.0f} deg at the end", time, highest - 900.0, peak, Degrees(s.Bank())));

    // Hard turn bleeds speed, dive builds it
    s = AboveSea(AircraftType::Kestrel, 1200.0, 420.0);
    Autopilot autopilot;
    for (int i = 0; i < 12 * kTicksPerSecond; ++i) {
        SteeringGoal goal;
        goal.fixedThrottle = 1.0;
        goal.maxLoad = 5.0;
        goal.direction = s.pose.orientation.Forward() * 0.2 + Normalize(Vec3d{-s.velocity.z, 0.0, s.velocity.x});
        goal.direction.y = Clamp((1200.0 - s.pose.position.y) * 0.004, -0.2, 0.2);
        goal.direction = Normalize(goal.direction);
        StepFlight(spec, s, autopilot.Steer(spec, s, goal), world.terrain, i * kTick);
    }
    r.Check("A hard level turn costs speed at full power", MsToKmh(s.airspeed) < 385.0, std::format("420 to {:.0f} km/h in 12 s", MsToKmh(s.airspeed)));
    s = AboveSea(AircraftType::Kestrel, 2500.0, 300.0);
    s.pose.orientation = QuatFromHeadingPitchBank(0.0, Radians(-35.0), 0.0);
    s.velocity = s.pose.orientation.Forward() * KmhToMs(300);
    FlightControls idle;
    idle.gearDown = false;
    idle.flaps = FlapSetting::Up;
    for (int i = 0; i < 8 * kTicksPerSecond; ++i) StepFlight(spec, s, idle, world.terrain, i * kTick);
    r.Check("A dive with idle power builds speed", MsToKmh(s.airspeed) > 400.0, std::format("300 to {:.0f} km/h in 8 s", MsToKmh(s.airspeed)));

    // Stall and recovery with keys: throttle closed and stick back, then stick released and full power
    s = AboveSea(AircraftType::Kestrel, 1500.0, 220.0);
    controls.Reset();
    StepFlight(spec, s, controls.Update(gearUp, spec, s), world.terrain, 0.0);
    double deepest = 0.0, stalledAt = 0.0, steepest = 0.0, slowest = 1e9;
    for (time = 0.0; time < 20.0 && stalledAt == 0.0; time += kTick) {
        PilotKeys keys;
        keys.Set(Key::PitchUp);
        StepFlight(spec, s, controls.Update(keys, spec, s), world.terrain, time);
        deepest = std::max(deepest, s.separation);
        steepest = std::max(steepest, s.Pitch());
        slowest = std::min(slowest, s.indicatedAirspeed);
        if (deepest > 0.2 && s.Pitch() < Radians(-20.0)) stalledAt = s.pose.position.y;
    }
    r.Check("With idle power and the stick held back the wing stalls and the nose drops", stalledAt > 0.0,
            std::format("nose from {:+.0f} to {:+.0f} deg, {:.0f} km/h at the slowest, {:.0f} percent of the flow separated", Degrees(steepest), Degrees(s.Pitch()), MsToKmh(slowest), deepest * 100.0));
    double recovered = -1.0;
    for (double t = 0.0; t < 25.0; t += kTick) {
        PilotKeys keys;
        keys.Set(Key::ThrottleUp);
        if (t < 1.2) keys.Set(Key::PitchDown);
        if (s.airspeed > KmhToMs(215) && s.velocity.y < -1.0 && s.alpha < Radians(9.0)) keys.Set(Key::PitchUp);
        if (s.Bank() > Radians(8.0)) keys.Set(Key::RollLeft);
        if (s.Bank() < Radians(-8.0)) keys.Set(Key::RollRight);
        StepFlight(spec, s, controls.Update(keys, spec, s), world.terrain, time + t);
        if (recovered < 0.0 && t > 2.0 && s.separation < 0.05 && s.velocity.y > -2.0 && s.airspeed > KmhToMs(180)) recovered = t;
    }
    r.Check("Recovery after lowering the nose and adding power", recovered > 0.0 && s.IsFinite(), std::format("{:.1f} s, {:.0f} m of altitude", recovered, stalledAt - s.pose.position.y));
}

void TestEnergy(TestReport& r, const World& world) {
    r.Section("Energy and numerical stability");
    // Without thrust the energy relative to the air mass can only decrease.
    const AircraftSpec& spec = SpecOf(AircraftType::Kestrel);
    FlightState s = AboveSea(AircraftType::Kestrel, 2200.0, 300.0);
    s.health.integrity[Index(Part::EngineLeft)] = 0.0;
    Random random(kWorldSeed, 701);
    FlightControls c;
    c.gearDown = false;
    c.flaps = FlapSetting::Up;
    double gain = 0.0, energy = AirEnergy(s);
    Autopilot autopilot;
    double y0 = 0.0, z0 = 0.0;
    for (int i = 0; i < 40 * kTicksPerSecond; ++i) {
        // Steady glide at 235 km/h
        FlightControls glide = c;
        glide.pitch = autopilot.HoldAlpha(s, Clamp(Radians(3.5) + (s.airspeed - KmhToMs(235)) * 0.012, Radians(-3.0), Radians(11.0)), 0.0);
        glide.roll = Clamp(-2.0 * s.Bank() + 0.6 * s.omega.z, -1.0, 1.0);
        glide.yaw = Clamp(3.0 * s.beta + 0.8 * s.omega.y, -1.0, 1.0);
        StepFlight(spec, s, glide, world.terrain, i * kTick);
        gain = std::max(gain, AirEnergy(s) - energy);
        energy = AirEnergy(s);
        if (i == 15 * kTicksPerSecond) {
            y0 = s.pose.position.y;
            z0 = s.pose.position.z;
        }
    }
    r.Measure("Glide ratio with a dead engine at 235 km/h", (z0 - s.pose.position.z) / (y0 - s.pose.position.y), 5, 16, ": 1");
    bool finite = true;
    for (int i = 0; i < 60 * kTicksPerSecond && s.pose.position.y > 60.0; ++i) {
        if (i % 40 == 0) {
            c.pitch = random.Range(-1.0, 1.0);
            c.roll = random.Range(-1.0, 1.0);
            c.yaw = random.Range(-1.0, 1.0);
        }
        StepFlight(spec, s, c, world.terrain, i * kTick);
        finite = finite && s.IsFinite();
        gain = std::max(gain, AirEnergy(s) - energy);
        energy = AirEnergy(s);
    }
    r.Check("No energy gain without thrust, also in random maneuvers", finite && gain < 0.6, std::format("largest gain per tick {:.3f} J/kg", gain));

    // Violent random inputs from many starting points
    int broken = 0;
    double fastest = 0.0;
    for (int run = 0; run < 24; ++run) {
        const AircraftType type = static_cast<AircraftType>(run % 3);
        FlightState f = MakeAirborne(SpecOf(type), FromEna(kOpenSeaEast, kOpenSeaNorth, 1500.0), random.Range(-3.0, 3.0), random.Range(1.0, 190.0));
        f.pose.orientation = Quatd::FromRotationVector(Vec3d(random.Direction()) * random.Range(0.0, 3.0));
        f.omega = Vec3d(random.Direction()) * random.Range(0.0, 5.0);
        for (int i = 0; i < 25 * kTicksPerSecond; ++i) {
            if (i % 30 == 0) c = {random.Range(-1.0, 1.0), random.Range(-1.0, 1.0), random.Range(-1.0, 1.0), random.Range(0.0, 1.0), false, random.Chance(0.5f), static_cast<FlapSetting>(random.Next() % 3)};
            StepFlight(SpecOf(type), f, c, world.terrain, i * kTick);
            fastest = std::max(fastest, Length(f.velocity));
            if (!f.IsFinite() || Length(f.velocity) > 420.0 || Length(f.omega) > 40.0) {
                ++broken;
                break;
            }
        }
    }
    r.Check("24 tumbling flights with random input stay finite and bounded", broken == 0, std::format("fastest {:.0f} m/s", fastest));
    FlightState still = AboveSea(AircraftType::Kestrel, 800.0, 200.0);
    still.velocity = geo::kWind;
    for (int i = 0; i < 4 * kTicksPerSecond; ++i) StepFlight(spec, still, {}, world.terrain, i * kTick);
    r.Check("Zero airspeed is handled", still.IsFinite() && still.velocity.y < -20.0);
}

void TestSystems(TestReport& r, const World& world) {
    r.Section("Landing gear, flaps and asymmetric thrust");
    const AircraftSpec& spec = SpecOf(AircraftType::Kestrel);
    FlightState s = MakeParked(spec, FromEna(0.0, 0.0, geo::kRunwayAltitude), 0.0);
    FlightControls c;
    c.gearDown = false;
    c.brakes = true;
    for (int i = 0; i < 4 * kTicksPerSecond; ++i) StepFlight(spec, s, c, world.terrain, i * kTick);
    r.Check("Gear does not retract under weight on wheels", s.gear >= 1.0 && s.pose.position.y > 19.0);

    s = AboveSea(AircraftType::Kestrel, 500.0, 260.0);
    c = {};
    c.throttle = 0.7;
    c.flaps = FlapSetting::Up;
    c.gearDown = true;
    double half = 0.0, full = 0.0;
    for (int i = 0; i < 5 * kTicksPerSecond; ++i) {
        StepFlight(spec, s, c, world.terrain, i * kTick);
        if (half == 0.0 && s.gear > 0.5) half = i * kTick;
        if (full == 0.0 && s.gear >= 1.0) full = i * kTick;
    }
    r.Check("Gear passes intermediate positions while extending", half > 1.0 && half < full && full > 2.7 && full < 3.4, std::format("half way after {:.1f} s, locked after {:.1f} s", half, full));

    PlayerControls controls;
    PilotKeys flap;
    flap.Set(Key::CycleFlaps);
    const FlapSetting first = controls.Flaps();
    controls.Update(flap, spec, s);
    const FlapSetting second = controls.Flaps();
    controls.Update(flap, spec, s);
    const FlapSetting third = controls.Flaps();
    controls.Update(flap, spec, s);
    r.Check("One key press cycles the flaps TAKEOFF, UP, LANDING, TAKEOFF", first == FlapSetting::Takeoff && second == FlapSetting::Up && third == FlapSetting::Landing && controls.Flaps() == FlapSetting::Takeoff);
    PilotKeys power;
    power.Set(Key::ThrottleUp);
    controls.Reset();
    for (int i = 0; i < kTicksPerSecond; ++i) controls.Update(power, spec, s);
    const double throttle = controls.Throttle();
    for (int i = 0; i < kTicksPerSecond; ++i) controls.Update({}, spec, s);
    r.Check("Throttle moves 35 points per second and keeps its setting", std::abs(throttle - 0.35) < 0.005 && controls.Throttle() == throttle, std::format("{:.1f} percent after one second", throttle * 100.0));
    PilotKeys pull;
    pull.Set(Key::PitchUp);
    controls.Reset();
    const double jump = controls.Update(pull, spec, s).pitch;
    for (int i = 0; i < kTicksPerSecond; ++i) controls.Update(pull, spec, s);
    const double held = controls.StickPitch();
    for (int i = 0; i < kTicksPerSecond; ++i) controls.Update({}, spec, s);
    r.Check("Keys move the stick smoothly and it returns to neutral", jump < 0.2 && held > 0.95 && std::abs(controls.StickPitch()) < 0.05);

    // Extra drag of gear and flaps at the same speed and power
    const auto slowdown = [&](bool gear, FlapSetting flaps) {
        FlightState f = AboveSea(AircraftType::Kestrel, 500.0, 230.0);
        f.gear = gear ? 1.0 : 0.0;
        f.flap = FlapTravel(flaps);
        Autopilot autopilot;
        for (int i = 0; i < 6 * kTicksPerSecond; ++i) {
            SteeringGoal goal;
            goal.fixedThrottle = 0.4;
            FlightControls k = autopilot.Steer(spec, f, goal);
            k.gearDown = gear;
            k.flaps = flaps;
            StepFlight(spec, f, k, world.terrain, i * kTick);
        }
        return MsToKmh(f.airspeed);
    };
    const double clean = slowdown(false, FlapSetting::Up), wheels = slowdown(true, FlapSetting::Up), both = slowdown(true, FlapSetting::Landing);
    r.Check("Gear and flaps add drag", wheels < clean - 3.0 && both < wheels - 5.0, std::format("{:.0f}, {:.0f} and {:.0f} km/h after 6 s", clean, wheels, both));

    // Manta with one dead engine
    const AircraftSpec& manta = SpecOf(AircraftType::Manta);
    FlightState twin = AboveSea(AircraftType::Manta, 800.0, 300.0);
    c = {};
    c.throttle = 1.0;
    c.gearDown = false;
    c.flaps = FlapSetting::Up;
    twin.health.integrity[Index(Part::EngineLeft)] = 0.0;
    for (int i = 0; i < 3 * kTicksPerSecond; ++i) StepFlight(manta, twin, c, world.terrain, i * kTick);
    r.Check("A dead left engine yaws the Manta to the left", twin.engine[0].thrust <= 0.0 && twin.engine[1].thrust > 3000.0 && twin.beta > Radians(1.0) && WrapAngle(twin.Heading()) < Radians(-1.0),
            std::format("sideslip {:.1f} deg, heading change {:.1f} deg", Degrees(twin.beta), Degrees(WrapAngle(twin.Heading()))));
    Autopilot autopilot;
    for (int i = 0; i < 40 * kTicksPerSecond; ++i) {
        SteeringGoal goal;
        goal.fixedThrottle = 1.0;
        goal.direction = Normalize(Vec3d{0.0, Clamp((800.0 - twin.pose.position.y) * 0.002, -0.05, 0.05), -1.0});
        StepFlight(manta, twin, autopilot.Steer(manta, twin, goal), world.terrain, i * kTick);
    }
    r.Check("It keeps flying on the other engine with less speed", twin.pose.position.y > 600.0 && MsToKmh(twin.airspeed) < 330.0 && MsToKmh(twin.airspeed) > 190.0, std::format("{:.0f} km/h at {:.0f} m", MsToKmh(twin.airspeed), twin.pose.position.y));

    r.Check("Air density decreases with altitude", std::abs(AirDensity(0.0) - 1.225) < 0.01 && AirDensity(3000.0) < 0.92 && AirDensity(3000.0) > 0.88, std::format("{:.3f} kg/m3 at 3,000 m", AirDensity(3000.0)));
}

}  // namespace

void TestFlight(TestReport& report, const World& world) {
    TestIdle(report, world);
    TestTakeoff(report, world);
    TestTuning(report, world);
    TestManeuvers(report, world);
    TestEnergy(report, world);
    TestSystems(report, world);
}

}  // namespace bw
