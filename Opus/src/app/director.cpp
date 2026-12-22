#include "app/director.h"

#include <algorithm>

#include "world/world.h"

namespace bw {
namespace {

// Scene boundaries in seconds
constexpr double kCoastStart = 10.0, kCloudStart = 30.0, kStrikeStart = 38.0;
constexpr double kLiftoff = 9.15;

/// Real take-off controls for the opening scene. The aircraft is flown by the ordinary flight model.
FlightControls DepartureControls(const FlightState& s) {
    FlightControls c;
    c.throttle = 1.0;
    c.gearDown = true;
    c.flaps = FlapSetting::Takeoff;
    const double wanted = s.airspeed < KmhToMs(75) ? Radians(9.0) : (s.airspeed < KmhToMs(150) ? Radians(0.5) : Radians(7.5));
    c.pitch = Clamp((wanted - s.Pitch()) * 5.0 - s.omega.x * 2.2, -0.9, 0.9);
    if (s.airspeed < KmhToMs(75)) c.pitch = 0.35;
    const double course = WrapAngle(-s.pose.position.x * 0.012 - s.Heading());
    c.yaw = Clamp(course * 5.0 + s.omega.y * 2.5, -1.0, 1.0);
    c.roll = Clamp(-s.Bank() * 3.0 + s.omega.z * 0.6, -1.0, 1.0);
    return c;
}

double Blend(double time, double from, double to) { return SmoothStep(from, to, time); }

/// Thrust direction with which a rocket meets a point that moves along a known path. The flight is integrated like in
/// Combat::StepRocket and the direction is corrected by the remaining miss.
Vec3d AimRocket(const Vec3d& launch, const Vec3d& launchVelocity, const FlightPath& path, const Vec3d& offset, double now) {
    Vec3d direction = Normalize(path.Position(now + 1.3) + offset - launch - launchVelocity * 1.3);
    for (int pass = 0; pass < 8; ++pass) {
        Vec3d p = launch, v = launchVelocity, miss;
        double nearest = 1e9;
        for (double t = kTick; t < 4.0; t += kTick) {
            Vec3d acceleration{0, -kGravity, 0};
            if (t < kRocketBoostTime) {
                acceleration += direction * (kRocketBoostSpeed / kRocketBoostTime);
            } else {
                const Vec3d air = v - geo::kWind;
                acceleration -= air * (0.00042 * Length(air));
            }
            v += acceleration * kTick;
            p += v * kTick;
            const Vec3d gap = path.Position(now + t) + offset - p;
            const double distance = Length(gap);
            if (distance > nearest) break;
            nearest = distance;
            miss = gap;
        }
        direction = Normalize(direction + miss / std::max(Distance(p, launch), 1.0));
    }
    return direction;
}

}  // namespace

FlightPath::FlightPath(std::initializer_list<Waypoint> points) {
    for (const Waypoint& p : points) {
        times_.push_back(p.time);
        points_.push_back(FromEna(p.east, p.north, p.altitude));
    }
    // Second derivatives of a natural cubic spline from a tridiagonal system
    const size_t n = points_.size();
    curvature_.assign(n, {});
    if (n < 3) return;
    std::vector<double> diagonal(n, 0.0);
    std::vector<Vec3d> right(n);
    for (size_t i = 1; i + 1 < n; ++i) {
        const double h0 = times_[i] - times_[i - 1], h1 = times_[i + 1] - times_[i];
        diagonal[i] = 2.0 * (h0 + h1);
        right[i] = ((points_[i + 1] - points_[i]) / h1 - (points_[i] - points_[i - 1]) / h0) * 6.0;
        if (i > 1) {
            const double factor = h0 / diagonal[i - 1];
            diagonal[i] -= factor * h0;
            right[i] -= right[i - 1] * factor;
        }
    }
    for (size_t i = n - 2; i >= 1; --i) curvature_[i] = (right[i] - curvature_[i + 1] * (times_[i + 1] - times_[i])) / diagonal[i];
}

Vec3d FlightPath::Evaluate(double time, int derivative) const {
    const size_t n = times_.size();
    size_t i = 0;
    while (i + 2 < n && time > times_[i + 1]) ++i;
    const double h = times_[i + 1] - times_[i];
    const Vec3d &p0 = points_[i], &p1 = points_[i + 1], &m0 = curvature_[i], &m1 = curvature_[i + 1];
    if (time < times_.front() || time > times_.back()) {
        // Straight continuation beyond the ends
        const bool before = time < times_.front();
        const double end = before ? times_.front() : times_.back();
        const Vec3d slope = Evaluate(end, 1);
        return derivative == 0 ? (before ? points_.front() : points_.back()) + slope * (time - end) : (derivative == 1 ? slope : Vec3d{});
    }
    const double b = (time - times_[i]) / h, a = 1.0 - b;
    if (derivative == 0) return p0 * a + p1 * b + (m0 * (a * a * a - a) + m1 * (b * b * b - b)) * (h * h / 6.0);
    if (derivative == 1) return (p1 - p0) / h + (m1 * (3.0 * b * b - 1.0) - m0 * (3.0 * a * a - 1.0)) * (h / 6.0);
    return m0 * a + m1 * b;
}

Director::Director(Simulation& simulation, Presentation& presentation) : simulation_(simulation), presentation_(presentation) {
    others_.resize(kAircraftCount);
}

Director::Scene Director::SceneAt(uint32_t tick) {
    const double time = tick * kTick + 1e-6;
    return time < kCoastStart ? Scene::Departure : (time < kCloudStart ? Scene::Coast : (time < kStrikeStart ? Scene::Cloud : Scene::Strike));
}

double Director::TakeoffLead() {
    // The opening shows the last seconds of a normal ground roll. Its length is measured once with the real flight model.
    if (leadIn_ < 0.0) {
        const AircraftSpec& spec = SpecOf(AircraftType::Kestrel);
        FlightState s = simulation_.Player().flight;
        double t = 0.0;
        for (; t < 40.0; t += kTick) {
            StepFlight(spec, s, DepartureControls(s), simulation_.Environment().terrain, t);
            if (!s.onGround) break;
        }
        leadIn_ = std::max(t - kLiftoff, 0.0);
    }
    return leadIn_;
}

void Director::Appear(int id, AircraftType type, const FlightPath& path, double time) {
    simulation_.Spawn(id, type, MakeAirborne(SpecOf(type), path.Position(time), HeadingOf(path.Velocity(time)), Length(path.Velocity(time))));
    others_[static_cast<size_t>(id)] = path;
    Aircraft& a = simulation_.AllAircraft()[static_cast<size_t>(id)];
    Follow(a, path, time);
    a.previousPose = a.flight.pose;
    a.flight.omega = {};
}

void Director::Begin(Scene scene) {
    scene_ = scene;
    simulation_.Reset();
    presentation_.Reset();
    simulation_.MissionState().Start();
    Aircraft& player = simulation_.Player();
    double preRoll = 0.0;
    switch (scene) {
    case Scene::Departure: {
        const double lead = TakeoffLead();
        for (double t = 0.0; t < lead; t += kTick) StepFlight(*player.spec, player.flight, DepartureControls(player.flight), simulation_.Environment().terrain, t);
        player.previousPose = player.flight.pose;
        break;
    }
    case Scene::Coast:
        player_ = {{10.0, 152, 1545, 50}, {12.0, 300, 1562, 43}, {14.0, 449, 1580, 39}, {16.0, 600, 1598, 39}, {17.5, 712, 1624, 42}, {19.0, 806, 1692, 53}, {20.0, 850, 1764, 66}, {21.0, 876, 1847, 84},
                   {22.0, 890, 1935, 106}, {23.0, 886, 2022, 128}, {24.0, 849, 2102, 146}, {25.0, 789, 2168, 157}, {26.0, 722, 2231, 166}, {27.0, 653, 2294, 175}, {28.5, 547, 2391, 190}, {31.0, 364, 2547, 222}};
        simulation_.Spawn(kPlayer, AircraftType::Kestrel, MakeAirborne(*player.spec, player_.Position(kCoastStart), HeadingOf(player_.Velocity(kCoastStart)), 66.0));
        player.flight.gear = 1.0;
        player.flight.flap = FlapTravel(FlapSetting::Takeoff);
        Follow(player, player_, kCoastStart);
        Appear(1, AircraftType::Viper, {{10.0, 1820, 1460, 235}, {15.0, 1424, 1630, 205}, {19.0, 1130, 1851, 172}, {22.0, 920, 2045, 150}, {25.0, 712, 2239, 150}, {26.4, 615, 2331, 153}, {27.6, 543, 2431, 178}, {29.0, 489, 2563, 228}, {31.0, 447, 2763, 312}}, kCoastStart);
        Appear(2, AircraftType::Viper, {{10.0, 1950, 1480, 262}, {15.0, 1550, 1620, 236}, {19.0, 1222, 1820, 205}, {22.0, 1000, 2005, 188}, {24.0, 862, 2142, 196}, {26.0, 760, 2318, 232}, {28.0, 705, 2515, 290}, {31.0, 684, 2825, 390}}, kCoastStart);
        break;
    case Scene::Cloud:
        player_ = {{26.0, 1857, 5003, 1172}, {28.0, 1683, 5084, 1176}, {30.0, 1510, 5166, 1180}, {32.0, 1339, 5254, 1184}, {34.0, 1163, 5334, 1188}, {36.0, 982, 5396, 1192}, {38.0, 806, 5475, 1197}, {40.0, 630, 5552, 1202}};
        simulation_.Spawn(kPlayer, AircraftType::Kestrel, MakeAirborne(*player.spec, player_.Position(26.0), HeadingOf(player_.Velocity(26.0)), 95.0));
        preRoll = 3.4;
        Follow(player, player_, kCloudStart - preRoll);
        Appear(1, AircraftType::Viper, {{26.0, 1770, 5044, 1176}, {28.0, 1597, 5125, 1181}, {30.0, 1424, 5209, 1185}, {32.0, 1249, 5287, 1189}, {34.0, 1076, 5374, 1194}, {36.0, 894, 5436, 1200}, {38.0, 719, 5515, 1207}, {40.0, 543, 5592, 1214}}, kCloudStart - preRoll);
        simulation_.Weapons().DamagePart(simulation_.AllAircraft()[1], Part::EngineLeft, 39.5, simulation_.AllAircraft()[1].Position(), kPlayer);
        simulation_.Weapons().DamagePart(simulation_.AllAircraft()[1], Part::WingRight, 24.0, simulation_.AllAircraft()[1].Position(), kPlayer);
        break;
    case Scene::Strike:
        player_ = {{38.0, 304, 3606, 240}, {40.0, 156, 3498, 238}, {42.0, 8, 3388, 236}, {44.0, -130, 3286, 232}, {46.0, -252, 3190, 224}, {47.0, -306, 3144, 218}, {48.0, -358, 3098, 211}, {49.0, -401, 3050, 205}, {50.0, -443, 3002, 198},
                   {51.0, -486, 2953, 190}, {52.0, -528, 2904, 179}, {53.0, -570, 2853, 164}, {54.0, -611, 2801, 146}, {55.0, -654, 2750, 127}, {56.0, -710, 2706, 112}, {57.0, -783, 2676, 106}, {58.0, -867, 2664, 110}, {59.0, -953, 2672, 119}, {60.0, -1033, 2702, 130}, {62.0, -1170, 2800, 156}};
        simulation_.Spawn(kPlayer, AircraftType::Kestrel, MakeAirborne(*player.spec, player_.Position(kStrikeStart), HeadingOf(player_.Velocity(kStrikeStart)), 95.0));
        Follow(player, player_, kStrikeStart);
        Appear(3, AircraftType::Manta, {{38.0, 40, 3408, 250}, {40.0, -88, 3318, 249}, {42.0, -216, 3226, 247}, {44.0, -340, 3136, 240}, {46.0, -458, 3046, 226}, {48.0, -568, 2952, 205}, {50.0, -672, 2854, 178}}, kStrikeStart);
        Appear(4, AircraftType::Viper, {{38.0, 30, 3469, 272}, {40.0, -98, 3379, 271}, {42.0, -226, 3287, 270}, {44.0, -350, 3197, 264}, {46.0, -470, 3109, 252}, {48.0, -588, 3022, 240}, {50.0, -718, 2950, 232}, {52.0, -850, 2902, 215}, {54.0, -970, 2866, 198}, {56.0, -1082, 2830, 186}, {58.0, -1182, 2786, 180}, {60.0, -1274, 2732, 180}, {62.0, -1360, 2668, 186}}, kStrikeStart);
        break;
    case Scene::None: break;
    }
    player.previousPose = player.flight.pose;
    simulation_.Weapons().events.clear();
    // Trails need a past, so the seconds before the cut are simulated without being drawn.
    if (preRoll > 0.0) {
        const uint32_t first = tick_;
        tick_ = first - static_cast<uint32_t>(preRoll * kTicksPerSecond);
        while (tick_ < first) {
            presentation_.Advance(kTick);
            Advance();
            presentation_.Trace(simulation_, kTick);
        }
    }
}

void Director::Follow(Aircraft& a, const FlightPath& path, double time) {
    const AircraftSpec& spec = *a.spec;
    FlightState& s = a.flight;
    const Vec3d velocity = path.Velocity(time), air = velocity - geo::kWind, forward = Normalize(air);
    const Vec3d load = path.Acceleration(time) + Vec3d{0, kGravity, 0};
    const Vec3d lift = load - forward * Dot(load, forward);
    s.airspeed = Length(air);
    s.dynamicPressure = 0.5 * AirDensity(s.pose.position.y) * Square(s.airspeed);
    s.alpha = AngleForLift(spec, s, spec.mass * Length(lift));
    // A little extra weight on the vertical keeps the wings calm where the path pushes over.
    const Vec3d up = Normalize(lift + Vec3d{0, 0.3 * kGravity, 0} - forward * (0.3 * kGravity * forward.y), Vec3d{0, 1, 0}), right = Normalize(Cross(forward, up));
    s.pose.position = path.Position(time);
    s.pose.orientation = (Quatd::AxisAngle(right, s.alpha) * LookRotation(forward, up)).Normalized();
    s.velocity = velocity;
    s.indicatedAirspeed = s.airspeed * std::sqrt(AirDensity(s.pose.position.y) / AirDensity(0.0));
    s.groundSpeed = std::sqrt(Square(velocity.x) + Square(velocity.z));
    s.loadFactor = Dot(load, s.pose.orientation.Up()) / kGravity;
    s.heightAboveGround = s.pose.position.y - simulation_.Environment().terrain.SurfaceHeight(s.pose.position.x, s.pose.position.z);
    s.onGround = s.mainWheelsOnGround = false;
    for (WheelState& wheel : s.wheel) {
        wheel.contact = false;
        wheel.compression = std::max(wheel.compression - 0.4 * kTick, 0.0);
        wheel.spin += wheel.spinRate * kTick;
        wheel.spinRate *= 1.0 - 0.8 * kTick;
    }

}

void Director::SetSurfaces(Aircraft& a) {
    // Surfaces and engines move like their real counterparts would on this path.
    const AircraftSpec& spec = *a.spec;
    FlightState& s = a.flight;
    const auto approach = [](double& value, double goal, double rate) { value += (goal - value) * (1.0 - std::exp(-rate * kTick)); };
    // A pilot with one dead engine holds rudder and aileron against the asymmetric thrust.
    const bool crippled = spec.engines == 2 && a.Fraction(Part::EngineLeft) <= 0.0;
    approach(s.aileron, Clamp(-s.omega.z / 1.6 + (crippled ? 0.45 : 0.0), -1.0, 1.0), 9.0);
    approach(s.elevator, Clamp((s.loadFactor - 1.0) * 0.16, -1.0, 1.0), 7.0);
    approach(s.rudder, crippled ? 0.8 : Clamp(-s.omega.y * 0.5, -0.5, 0.5), 7.0);
    for (int e = 0; e < spec.engines; ++e) {
        EngineState& engine = s.engine[static_cast<size_t>(e)];
        const double health = a.Fraction(e == 0 ? Part::EngineLeft : Part::EngineRight);
        engine.health = health;
        const double rpm = spec.maxRpm * (health <= 0.0 ? 0.18 : 0.93);
        approach(engine.rpm, rpm, health <= 0.0 ? 0.7 : 2.0);
        engine.propAngle = std::fmod(engine.propAngle + engine.rpm * 2.0 * kPi / 60.0 * kTick, 2.0 * kPi);
        engine.power = health <= 0.0 ? 0.0 : spec.maxPower * 0.9;
    }
}

void Director::AimAt(Aircraft& a, const Vec3d& direction, double weight) {
    if (weight <= 0.0) return;
    Quatd& q = a.flight.pose.orientation;
    const Quatd aimed = LookRotation(direction, q.Up());
    q = Slerp(q, aimed, Saturate(weight)).Normalized();
}

void Director::PlaceAircraft(Aircraft& a) {
    const double time = Time();
    if (a.id == kPlayer && scene_ == Scene::Departure) {
        a.controls = DepartureControls(a.flight);
        StepFlight(*a.spec, a.flight, a.controls, simulation_.Environment().terrain, time);
        return;
    }
    const FlightPath& path = a.id == kPlayer ? player_ : others_[static_cast<size_t>(a.id)];
    FlightState& s = a.flight;
    const Quatd previous = s.pose.orientation;
    Follow(a, path, time);
    if (a.id == kPlayer && scene_ == Scene::Coast) {
        // Gear and flaps travel with the speed of the real actuators.
        s.gear = Saturate(1.0 - (time - 10.5) / a.spec->gearTime);
        s.flap = FlapTravel(FlapSetting::Takeoff) * (1.0 - Blend(time, 14.0, 15.5));
        const Aircraft& target = simulation_.AllAircraft()[1];
        if (time > 23.6 && target.Alive()) {
            // The burst walks along the right wing of the leading fighter from the tip toward the root.
            const double along = Lerp(3.5, 2.0, Blend(time, 24.4, 26.2));
            const Vec3d point = target.flight.pose.ToWorld({along, 0.0, 0.1});
            Vec3d direction;
            double flight{};
            if (SolveLead(s.pose.position, s.velocity, point, target.Velocity(), direction, flight)) AimAt(a, direction, Blend(time, 23.6, 24.3) * (1.0 - Blend(time, 26.4, 27.4)));
        }
        a.trigger = time >= 24.35 && time < 26.25;
    }
    if (a.id == kPlayer && scene_ == Scene::Strike) {
        const Aircraft& target = simulation_.AllAircraft()[3];
        const double weight = std::max(Blend(time, 39.4, 40.2) * (1.0 - Blend(time, 40.6, 41.8)), Blend(time, 45.9, 46.7) * (1.0 - Blend(time, 47.1, 48.0)));
        if (weight > 0.0 && target.Present()) {
            const bool first = time < 44.0;
            // The left engine is hit from below first, the root of the same wing later.
            const Vec3d local = first ? Vec3d{-2.95, -0.42, -0.40} : Vec3d{-2.05, -0.14, 1.70};
            size_t rail = 0;
            while (rail + 1 < a.spec->rocketRails.size() && !a.rocketOnRail[rail]) ++rail;
            const Vec3d mount = a.spec->rocketRails[rail] + Vec3d{0, 0, -0.35};
            const Vec3d direction = AimRocket(s.pose.ToWorld(mount), a.PointVelocity(mount), others_[3], target.flight.pose.orientation.Rotate(local), time);
            // Rails are slightly inclined, so the airframe is turned until the thrust line matches the solution.
            const Vec3d inclined = RocketDirection(*a.spec, a.spec->rocketRails[rail]);
            Quatd& q = s.pose.orientation;
            const Vec3d thrust = q.Rotate(inclined), axis = Cross(thrust, direction);
            const double sine = Length(axis);
            if (sine > 1e-9) q = (Quatd::AxisAngle(axis / sine, std::atan2(sine, Dot(thrust, direction)) * weight) * q).Normalized();
        }
    }
    if (a.id == 3 && time > 41.0 && a.Fraction(Part::EngineLeft) <= 0.0) {
        // One dead engine: the nose swings toward it, the wing drops and the pilot keeps correcting.
        const double since = a.hitFlash;
        const double swing = Blend(since, 0.0, 0.9);
        const double yaw = Radians(7.0) * swing + Radians(3.0) * std::sin(since * 2.1) * std::exp(-since * 0.12) * swing;
        const double roll = Radians(17.0) * swing + Radians(11.0) * std::sin(since * 1.55 + 0.6) * std::exp(-since * 0.22) * swing;
        s.pose.orientation = (s.pose.orientation * Quatd::AxisAngle({0, 1, 0}, yaw) * Quatd::AxisAngle({0, 0, 1}, roll)).Normalized();
    }
    s.omega = ClampLength((previous.Conjugate() * s.pose.orientation).ToRotationVector() * static_cast<double>(kTicksPerSecond), 4.0);
    SetSurfaces(a);
}

void Director::Advance() {
    ++tick_;
    if (scene_ == Scene::Strike && (At(40.4) || At(46.85))) {
        simulation_.Player().rocketCooldown = 0;
        simulation_.Weapons().LaunchRocket(simulation_.Player());
    }
    // Fragments of the breaking strike aircraft damage the engine of its escort.
    if (scene_ == Scene::Strike && At(48.3)) simulation_.Weapons().DamagePart(simulation_.AllAircraft()[4], Part::EngineLeft, 39.0, simulation_.AllAircraft()[4].Position(), kPlayer);
    simulation_.StepStaged([this](Aircraft& a) { PlaceAircraft(a); });
}

void Director::Step() {
    const Scene scene = SceneAt(tick_);
    if (scene != scene_) Begin(scene);
    Advance();
}

void Director::Seek(uint32_t tick) {
    const Scene scene = SceneAt(tick);
    const double start = scene == Scene::Departure ? 0.0 : (scene == Scene::Coast ? kCoastStart : (scene == Scene::Cloud ? kCloudStart : kStrikeStart));
    tick_ = static_cast<uint32_t>(start * kTicksPerSecond + 0.5);
    Begin(scene);
    while (tick_ < tick) {
        presentation_.Advance(kTick);
        Step();
        presentation_.Trace(simulation_, kTick);
    }
}

}  // namespace bw
