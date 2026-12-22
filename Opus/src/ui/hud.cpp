#include "ui/hud.h"

#include <algorithm>
#include <format>

#include "world/world.h"

namespace bw {
namespace {

constexpr Ink kWhite{0.965f, 0.940f, 0.880f, 1.0f};
constexpr Ink kMuted{0.965f, 0.940f, 0.880f, 0.62f};
constexpr Ink kAmber{1.000f, 0.735f, 0.270f, 1.0f};
constexpr Ink kGreen{0.500f, 0.930f, 0.580f, 1.0f};
constexpr Ink kRed{1.000f, 0.330f, 0.240f, 1.0f};
constexpr Ink kSteel{0.560f, 0.800f, 0.960f, 1.0f};
constexpr Ink kPanel{0.030f, 0.042f, 0.055f, 0.58f};
constexpr Ink kPanelEdge{0.965f, 0.940f, 0.880f, 0.16f};

Ink ToneColor(BannerTone tone) { return tone == BannerTone::Good ? kGreen : (tone == BannerTone::Alert ? kAmber : kWhite); }

Ink HealthColor(double fraction, bool lost) {
    if (lost || fraction <= 0.0) return {0.42f, 0.10f, 0.08f, 0.95f};
    if (fraction < 0.35) return kRed;
    if (fraction < 0.75) return kAmber;
    return {0.52f, 0.80f, 0.60f, 0.92f};
}

std::string Clock(double seconds) {
    const int total = static_cast<int>(seconds);
    return std::format("{:02}:{:02}", total / 60, total % 60);
}
std::string Kilometers(double meters) { return meters < 1000.0 ? std::format("{:.0f} M", std::floor(meters / 10.0) * 10.0) : std::format("{:.1f} KM", meters / 1000.0); }

const char* FlapName(FlapSetting setting) { return setting == FlapSetting::Up ? "UP" : (setting == FlapSetting::Takeoff ? "TAKEOFF" : "LANDING"); }

}  // namespace

bool Hud::Projection::Project(const Vec3d& world, Vec2& out) const {
    const Vec3 d(world - origin);
    const float depth = Dot(d, forward);
    if (depth < 0.5f) return false;
    out = {(Dot(d, right) / (depth * tanX) * 0.5f + 0.5f) * width, (0.5f - Dot(d, up) / (depth * tanY) * 0.5f) * height};
    return true;
}

void Hud::Label(float x, float y, std::string_view text, Align align) { canvas_.Text(x, y, T(11.5f), text, kMuted, align); }
void Hud::Box(float x, float y, float w, float h) { canvas_.Panel(x, y, w, h, U(7.0f), kPanel, kPanelEdge, 1.0f); }

void Hud::Tag(float x, float y, std::string_view text, Ink ink) {
    const float size = T(11.5f), wide = canvas_.TextWidth(text, size) + U(14);
    canvas_.Panel(x - wide * 0.5f, y - size - U(5), wide, size + U(10), U(4), kPanel.Fade(0.78f * ink.a));
    canvas_.Text(x, y, size, text, ink, Align::Center);
}

void Hud::Reset() {
    contacts_ = {};
    observeTimer_ = 0.0;
    hitMarker_ = 0.0;
    cues_.clear();
}

void Hud::Update(const Simulation& simulation, const std::vector<SimEvent>& events, double dt) {
    const Aircraft& player = simulation.Player();
    hitMarker_ = std::max(hitMarker_ - dt, 0.0);
    for (const SimEvent& e : events) {
        if (e.type != EventType::RoundHit) continue;
        if (e.other == kPlayer) hitMarker_ = 0.22;
        if (e.aircraft == kPlayer && e.other > 0) {
            const Vec3d from = simulation.AllAircraft()[static_cast<size_t>(e.other)].Position();
            if (cues_.size() < 4) cues_.push_back({from, 0.0});
            else cues_.front() = {from, 0.0};
        }
    }
    for (Cue& cue : cues_) cue.age += dt;
    std::erase_if(cues_, [](const Cue& c) { return c.age > 1.1; });

    for (Contact& c : contacts_) c.age += dt;
    observeTimer_ -= dt;
    if (observeTimer_ > 0.0) return;
    observeTimer_ = 0.1;
    // The display knows only what can be seen: terrain and dense cloud hide opponents.
    for (size_t id = 1; id < contacts_.size(); ++id) {
        const Aircraft& a = simulation.AllAircraft()[id];
        Contact& c = contacts_[id];
        if (!a.Alive()) {
            c = {};
            continue;
        }
        const Vec3d eye = player.Position() + Vec3d{0, 1.5, 0};
        c.visible = Distance(eye, a.Position()) < 9000.0 && simulation.Environment().terrain.LineOfSight(eye, a.Position()) &&
                    simulation.Environment().clouds.Transmittance(eye, a.Position(), simulation.Time()) > 0.22;
        if (c.visible || !c.known) {
            c.known = true;
            c.position = a.Position();
            c.age = 0.0;
        }
    }
}

const Canvas& Hud::Build(const HudInput& in, uint32_t width, uint32_t height) {
    const float w = static_cast<float>(width), h = static_cast<float>(height);
    canvas_.Begin(w, h);
    portrait_ = h > w * 1.05f;
    unit_ = portrait_ ? std::min(w / 1080.0f, h / 1500.0f) : std::min(w / 1920.0f, h / 1080.0f);
    // Small windows keep readable text as long as the panels fit side by side.
    unit_ = std::max(unit_, std::min(0.62f, w / 900.0f));
    const Quat q = in.camera->orientation;
    view_ = {in.camera->position, q.Right(), q.Up(), q.Forward(), std::tan(in.camera->verticalFov * 0.5f) * w / h, std::tan(in.camera->verticalFov * 0.5f), w, h};

    const Mission& mission = in.simulation->MissionState();
    const bool ready = mission.Phase() == MissionPhase::Ready;
    const bool finished = mission.Finished();
    const bool results = finished && (mission.Phase() == MissionPhase::Complete ? mission.SinceFinished() > 1.6 : mission.SinceFinished() > 3.2);
    const bool flying = !results;

    if (flying && !ready) {
        DrawWorldMarkers(in);
        DrawGunsight(in);
    }
    if (flying) {
        if (in.clean) {
            DrawCleanInstruments(in);
        } else {
            DrawFlightPanel(in);
            DrawWeaponPanel(in);
            if (!ready) {
                DrawObjective(in);
                DrawStatus(in);
                DrawHeadingTape(in);
                DrawRadar(in);
            }
        }
        DrawMessages(in);
    }
    if (ready && !in.paused) DrawReady(in);
    if (in.controls && !results) DrawControls(in);
    if (results) DrawResults(in);
    if (in.diagnostics) DrawDiagnostics(in);
    if (in.paused) DrawPause(in);
    if (in.replay && !in.clean && !in.controls) {
        const float size = T(11.5f), wide = canvas_.TextWidth("INPUT REPLAY", size) + U(24);
        Box(w - U(22) - wide, U(106), wide, U(26));
        canvas_.Text(w - U(34), U(123), size, "INPUT REPLAY", kSteel, Align::Right);
    }
    return canvas_;
}

void Hud::DrawObjective(const HudInput& in) {
    const Mission& mission = in.simulation->MissionState();
    const float x = U(22), y = U(22), w = U(portrait_ ? 470.0f : 430.0f);
    const float text = T(15.0f), wide = w - U(32);
    const bool two = canvas_.TextWidth(mission.Objective(), text) > wide;
    const float h = U(two ? 130.0f : 108.0f);
    Box(x, y, w, h);
    canvas_.Text(x + U(16), y + U(28), T(14.0f), "HARBOR PATROL", kAmber);
    canvas_.Paragraph(x + U(16), y + U(56), text, wide, U(22), mission.Objective(), kWhite);
    const float row = y + h - U(17);
    Label(x + U(16), row, "ENEMIES DESTROYED");
    const float start = x + U(16) + canvas_.TextWidth("ENEMIES DESTROYED", T(11.5f)) + U(16);
    for (int i = 0; i < Mission::kEnemyTotal; ++i) {
        const float px = start + static_cast<float>(i) * U(20);
        const bool done = i < mission.Destroyed();
        canvas_.Panel(px, row - U(12), U(13), U(13), U(2.5f), done ? kGreen : Ink{0, 0, 0, 0.0f}, done ? kGreen : kMuted, 1.2f);
    }
    canvas_.Text(start + U(92), row, T(13.0f), std::format("{} / {}", mission.Destroyed(), Mission::kEnemyTotal), kWhite);
    if (mission.Phase() == MissionPhase::ReturnToBase && !in.diagnostics) DrawLandingGuide(in, x, y + h + U(10), w);
}

void Hud::DrawLandingGuide(const HudInput& in, float x, float y, float w) {
    const FlightState& s = in.simulation->Player().flight;
    // Either landing direction is accepted, so the guide names the runway end that lies ahead.
    const bool north = s.pose.position.z > 0.0;
    const double range = std::hypot(s.pose.position.x, s.pose.position.z - (north ? geo::kRunwayHalfLength : -geo::kRunwayHalfLength));
    Box(x, y, w, U(72));
    canvas_.Text(x + U(16), y + U(28), T(13.0f), north ? "RUNWAY 36   HEADING 000" : "RUNWAY 18   HEADING 180", kWhite);
    canvas_.Text(x + w - U(16), y + U(28), T(13.0f), s.onGround ? "ON GROUND" : Kilometers(range), kGreen, Align::Right);
    const bool gear = s.gear >= 1.0, flaps = in.simulation->Controls().Flaps() == FlapSetting::Landing;
    const auto check = [&](float left, std::string_view text, bool done) {
        canvas_.Disk({left + U(5), y + U(49)}, U(4.5f), done ? kGreen : kAmber);
        canvas_.Text(left + U(17), y + U(54), T(12.0f), text, done ? kGreen : kAmber);
    };
    check(x + U(16), gear ? "GEAR DOWN" : "LOWER GEAR", gear);
    check(x + U(140), flaps ? "FLAPS LANDING" : "LOWER FLAPS", flaps);
    const double speed = MsToKmh(s.indicatedAirspeed);
    if (s.onGround) check(x + U(308), "STOP", false);
    else if (speed > 200.0) check(x + U(308), "SLOW DOWN", false);
    else if (speed < 135.0 && s.heightAboveGround > 6.0) check(x + U(308), "TOO SLOW", false);
    else check(x + U(308), "SPEED", true);
}

void Hud::DrawStatus(const HudInput& in) {
    const Mission& mission = in.simulation->MissionState();
    const float w = U(236), x = canvas_.Width() - U(22) - w, y = U(22);
    Box(x, y, w, U(76));
    Label(x + U(16), y + U(26), "TIME");
    canvas_.Text(x + U(16), y + U(58), T(22.0f), Clock(mission.Time()), kWhite);
    Label(x + w - U(16), y + U(26), "SCORE", Align::Right);
    canvas_.Text(x + w - U(16), y + U(58), T(22.0f), std::format("{}", mission.Score()), kAmber, Align::Right);
}

void Hud::DrawHeadingTape(const HudInput& in) {
    const FlightState& s = in.simulation->Player().flight;
    const float full = U(portrait_ ? 600.0f : 520.0f);
    // The tape shows a smaller sector in narrow windows and gives way to the objective.
    const float w = portrait_ ? full : std::min(full, canvas_.Width() - U(930));
    if (w < U(150)) return;
    const float x = canvas_.Width() * 0.5f - w * 0.5f, y = portrait_ ? U(168) : U(22), h = U(40), center = x + w * 0.5f;
    Box(x, y, w, h);
    const double heading = Degrees(s.Heading());
    const float scale = full / 84.0f;       // Pixels per degree
    const double sector = w / scale * 0.5 - 1.0;
    for (int tick = static_cast<int>(std::ceil((heading - sector) / 5.0)) * 5; tick <= heading + sector; tick += 5) {
        const float px = center + static_cast<float>(tick - heading) * scale;
        const float fade = 1.0f - SmoothStep(static_cast<float>(sector) - 11.0f, static_cast<float>(sector), std::abs(static_cast<float>(tick - heading)));
        const int value = ((tick % 360) + 360) % 360;
        const bool major = value % 30 == 0;
        canvas_.Line({px, y + h - U(3)}, {px, y + h - U(major ? 12.0f : 7.0f)}, U(1.4f), kWhite.Fade(fade * (major ? 0.9f : 0.45f)));
        if (major) {
            const std::string text = value == 0 ? "N" : (value == 90 ? "E" : (value == 180 ? "S" : (value == 270 ? "W" : std::format("{:03}", value))));
            canvas_.Text(px, y + U(21), T(value % 90 == 0 ? 14.0f : 12.0f), text, (value % 90 == 0 ? kAmber : kWhite).Fade(fade), Align::Center);
        }
    }
    const auto bearing = [&](const Vec3d& target, Ink ink) {
        const Vec3d d = target - s.pose.position;
        const double delta = Clamp(Degrees(WrapAngle(HeadingOf(d) - s.Heading())), -sector, sector);
        const float px = center + static_cast<float>(delta) * scale;
        canvas_.Triangle({px, y + h + U(1)}, {px - U(6), y + h + U(10)}, {px + U(6), y + h + U(10)}, ink);
    };
    const NavigationMarker& marker = in.simulation->MissionState().Marker();
    if (marker.active) bearing(marker.position, kGreen);
    const int target = in.simulation->SelectedTarget();
    if (target > 0 && contacts_[static_cast<size_t>(target)].known) bearing(contacts_[static_cast<size_t>(target)].position, kAmber);
    canvas_.Line({center, y - U(2)}, {center, y + U(7)}, U(2.2f), kAmber);
}

void Hud::DrawFlightPanel(const HudInput& in) {
    const Aircraft& player = in.simulation->Player();
    const FlightState& s = player.flight;
    const float w = portrait_ ? (canvas_.Width() - U(66)) * 0.5f : U(404), h = U(166), x = U(22), y = canvas_.Height() - U(22) - h;
    Box(x, y, w, h);
    const float mid = x + w * 0.50f;
    const double ias = MsToKmh(s.indicatedAirspeed);
    Label(x + U(16), y + U(25), "AIRSPEED KM/H");
    canvas_.Text(x + U(16), y + U(66), T(31.0f), std::format("{:.0f}", ias), s.separation > 0.35 && !s.onGround ? kRed : kWhite);
    Label(mid, y + U(25), "ALTITUDE M");
    canvas_.Text(mid, y + U(66), T(31.0f), std::format("{:.0f}", std::max(s.pose.position.y - (s.onGround ? 1.98 : 0.0), 0.0)), kWhite);

    const float row = y + U(96), column = (w - U(32)) / 3.0f;
    const auto cell = [&](int i, std::string_view name, const std::string& value, Ink ink) {
        const float cx = x + U(16) + column * static_cast<float>(i);
        Label(cx, row, name);
        canvas_.Text(cx, row + U(23), T(15.0f), value, ink);
    };
    cell(0, "HEADING", std::format("{:03}", static_cast<int>(std::lround(Degrees(s.Heading()))) % 360), kWhite);
    // Values that round to zero carry no sign.
    const double climb = s.VerticalSpeed();
    cell(1, "CLIMB M/S", std::abs(climb) < 0.05 ? std::string("0.0") : std::format("{:+.1f}", climb), kWhite);
    const bool low = s.heightAboveGround < 450.0;
    cell(2, "ABOVE GROUND", low ? std::format("{:.0f} M", std::max(s.heightAboveGround - 1.98, 0.0)) : "- - -", low ? kWhite : kMuted);

    // Throttle bar and engine speed
    const float by = y + h - U(22), bx = x + U(16) + canvas_.TextWidth("THROTTLE", T(11.5f)) + U(12), bw = w * 0.30f;
    Label(x + U(16), by + U(5), "THROTTLE");
    canvas_.Panel(bx, by - U(5), bw, U(10), U(3), {0, 0, 0, 0.45f}, kPanelEdge, 1.0f);
    const auto throttle = static_cast<float>(in.simulation->Controls().Throttle());
    if (throttle > 0.01f) canvas_.Panel(bx, by - U(5), std::max(bw * throttle, U(5)), U(10), U(3), kAmber.Fade(0.92f));
    canvas_.Text(bx + bw + U(10), by + U(5), T(12.5f), std::format("{:.0f}%", throttle * 100.0f), kWhite);
    canvas_.Text(x + w - U(16), by + U(5), T(12.5f), std::format("{:.0f} RPM", std::round(s.engine[0].rpm / 10.0) * 10.0), kWhite, Align::Right);
}

void Hud::DrawWeaponPanel(const HudInput& in) {
    const Aircraft& player = in.simulation->Player();
    const FlightState& s = player.flight;
    const float w = portrait_ ? (canvas_.Width() - U(66)) * 0.5f : U(430), h = U(166), x = canvas_.Width() - U(22) - w, y = canvas_.Height() - U(22) - h;
    Box(x, y, w, h);
    const int rounds = player.RoundsLeft(), capacity = static_cast<int>(player.guns.size()) * player.spec->roundsPerGun;
    const float fraction = capacity > 0 ? static_cast<float>(rounds) / static_cast<float>(capacity) : 0.0f;
    const Ink ammo = fraction <= 0.0f ? kRed : (fraction < 0.2f ? kAmber : kWhite);
    Label(x + U(16), y + U(25), "GUN ROUNDS");
    canvas_.Text(x + U(16), y + U(66), T(31.0f), std::format("{}", rounds), ammo);

    // Eight rockets as they hang below the wings, outer rails first
    Label(x + U(136), y + U(25), "ROCKETS");
    for (size_t i = 0; i < 8; ++i) {
        const bool left = i % 2 == 0;
        const float slot = static_cast<float>(i / 2), offset = (left ? slot : 7.0f - slot) * U(14.5f) + (left ? 0.0f : U(9));
        const float px = x + U(141) + offset, top = y + U(38);
        const bool loaded = player.rocketOnRail[i];
        const Ink ink = loaded ? kWhite : kMuted.Fade(0.35f);
        if (loaded) {
            canvas_.Panel(px - U(2.6f), top + U(6), U(5.2f), U(19), U(2), ink);
            canvas_.Triangle({px, top}, {px - U(3.4f), top + U(8)}, {px + U(3.4f), top + U(8)}, kAmber);
            canvas_.Line({px - U(4.6f), top + U(27)}, {px + U(4.6f), top + U(27)}, U(1.6f), ink);
        } else {
            canvas_.Panel(px - U(2.6f), top + U(6), U(5.2f), U(19), U(2), {0, 0, 0, 0.3f}, ink, 1.0f);
        }
    }

    // Landing gear lamps
    const float row = y + U(96);
    const double gear = s.gear;
    const bool moving = gear > 0.0 && gear < 1.0;
    Label(x + U(16), row, "GEAR");
    const Ink lamp = moving ? kAmber.Fade(std::fmod(in.clock * 3.0, 1.0) < 0.6 ? 1.0f : 0.35f) : (gear >= 1.0 ? kGreen : kMuted.Fade(0.45f));
    for (int i = 0; i < 3; ++i) canvas_.Disk({x + U(23) + static_cast<float>(i) * U(15), row + U(17)}, U(5.0f), lamp);
    canvas_.Text(x + U(66), row + U(22), T(13.0f), moving ? "MOVING" : (gear >= 1.0 ? "DOWN" : "UP"), lamp);

    // Flap positions in the order of the selector with the requested one highlighted
    const FlapSetting wanted = in.simulation->Controls().Flaps();
    const bool flapsMoving = std::abs(s.flap - FlapTravel(wanted)) > 0.02;
    Label(x + U(16), row + U(47), "FLAPS");
    const float bar = x + U(66);
    canvas_.Panel(bar, row + U(37), U(74), U(10), U(3), {0, 0, 0, 0.45f}, kPanelEdge, 1.0f);
    const float position = static_cast<float>(s.flap);
    if (position > 0.02f) canvas_.Panel(bar, row + U(37), std::max(U(74) * position, U(5)), U(10), U(3), kSteel.Fade(0.85f));
    const float goal = bar + U(74) * static_cast<float>(FlapTravel(wanted));
    canvas_.Line({goal, row + U(34)}, {goal, row + U(50)}, U(2.0f), kAmber);
    canvas_.Text(bar + U(84), row + U(47), T(13.0f), FlapName(wanted), flapsMoving ? kAmber.Fade(std::fmod(in.clock * 3.0, 1.0) < 0.6 ? 1.0f : 0.5f) : kWhite);

    const float size = std::min(h - U(30), w * 0.32f);
    DrawDamageDiagram(player, x + w - U(18) - size, y + U(15), size);
}

void Hud::DrawDamageDiagram(const Aircraft& a, float x, float y, float size) {
    // Top view of the aircraft assembled from its separately damaged components
    const auto color = [&](Part part) { return HealthColor(a.Fraction(part), a.flight.health.Lost(part) || !a.bodyIntact); };
    const float cx = x + size * 0.5f, s = size / 100.0f;
    const auto p = [&](float px, float py) { return Vec2{cx + px * s, y + py * s}; };
    const auto quad = [&](Vec2 p0, Vec2 p1, Vec2 p2, Vec2 p3, Ink ink) {
        canvas_.Triangle(p0, p1, p2, ink);
        canvas_.Triangle(p0, p2, p3, ink);
    };
    quad(p(-7, 33), p(-7, 55), p(-48, 49), p(-49, 40), color(Part::WingLeft));
    quad(p(7, 33), p(7, 55), p(48, 49), p(49, 40), color(Part::WingRight));
    quad(p(-5.5f, 28), p(5.5f, 28), p(3.4f, 78), p(-3.4f, 78), color(Part::Fuselage));
    quad(p(-6, 9), p(6, 9), p(6, 26), p(-6, 26), color(Part::EngineLeft));
    canvas_.Triangle(p(0, 2), p(-3.6f, 8), p(3.6f, 8), color(Part::EngineLeft));
    quad(p(-2.4f, 80), p(-2.4f, 91), p(-17, 93), p(-17, 87), color(Part::Tail));
    quad(p(2.4f, 80), p(2.4f, 91), p(17, 93), p(17, 87), color(Part::Tail));
    canvas_.Line(p(0, 80), p(0, 97), 2.4f * s, color(Part::Tail));
}

void Hud::DrawRadar(const HudInput& in) {
    const Simulation& sim = *in.simulation;
    const FlightState& s = sim.Player().flight;
    const float r = U(portrait_ ? 92.0f : 84.0f);
    const Vec2 c{canvas_.Width() - U(22) - r - U(6), canvas_.Height() - U(22 + 166 + 14) - r - U(6)};
    canvas_.Disk(c, r + U(6), kPanel);
    canvas_.Circle(c, r + U(5), U(1.4f), kPanelEdge.Fade(2.2f));
    canvas_.Circle(c, r * 0.5f, U(1.0f), kMuted.Fade(0.30f));
    canvas_.Line({c.x, c.y - r}, {c.x, c.y + r}, U(0.9f), kMuted.Fade(0.16f));
    canvas_.Line({c.x - r, c.y}, {c.x + r, c.y}, U(0.9f), kMuted.Fade(0.16f));
    const double heading = s.Heading();
    const auto place = [&](const Vec3d& world, bool& inside) {
        const Vec3d d = world - s.pose.position;
        const double range = std::sqrt(d.x * d.x + d.z * d.z), angle = HeadingOf(d) - heading;
        inside = range <= kRadarRange;
        const float reach = static_cast<float>(std::min(range / kRadarRange, 1.0)) * (r - U(4));
        return Vec2{c.x + static_cast<float>(std::sin(angle)) * reach, c.y - static_cast<float>(std::cos(angle)) * reach};
    };
    bool inside{};
    // North mark
    const float north = static_cast<float>(-heading);
    canvas_.Text(c.x + std::sin(north) * (r - U(8)), c.y - std::cos(north) * (r - U(8)) + T(10.0f) * 0.5f, T(10.0f), "N", kMuted, Align::Center);
    // Runway in its real direction
    const Vec2 field = place({0, 0, 0}, inside);
    const Vec2 along{static_cast<float>(std::sin(-heading)) * U(8), static_cast<float>(-std::cos(-heading)) * U(8)};
    canvas_.Line(field - along, field + along, U(4.0f), kWhite.Fade(inside ? 0.95f : 0.55f));
    const NavigationMarker& marker = sim.MissionState().Marker();
    if (marker.active) {
        const Vec2 m = place(marker.position, inside);
        const float d = U(5.5f);
        canvas_.Polyline({{m.x, m.y - d}, {m.x + d, m.y}, {m.x, m.y + d}, {m.x - d, m.y}}, U(1.8f), kGreen.Fade(inside ? 1.0f : 0.6f), true);
    }
    for (int id = 1; id < kAircraftCount; ++id) {
        const Contact& contact = contacts_[static_cast<size_t>(id)];
        if (!contact.known || contact.age > 14.0) continue;
        const Vec2 p = place(contact.position, inside);
        const bool selected = sim.SelectedTarget() == id;
        const float fade = contact.visible ? 1.0f : static_cast<float>(1.0 - contact.age / 14.0) * 0.75f;
        if (selected) {
            const float d = U(6.5f);
            if (contact.visible) {
                canvas_.Triangle({p.x, p.y - d}, {p.x - d, p.y}, {p.x + d, p.y}, kAmber.Fade(fade));
                canvas_.Triangle({p.x, p.y + d}, {p.x - d, p.y}, {p.x + d, p.y}, kAmber.Fade(fade));
            } else {
                canvas_.Polyline({{p.x, p.y - d}, {p.x + d, p.y}, {p.x, p.y + d}, {p.x - d, p.y}}, U(1.5f), kAmber.Fade(fade), true);
            }
        } else if (contact.visible) {
            canvas_.Disk(p, U(4.2f), kRed);
        } else {
            canvas_.Circle(p, U(5.0f), U(1.4f), kRed.Fade(fade));
        }
    }
    // Own aircraft
    canvas_.Triangle({c.x, c.y - U(7)}, {c.x - U(5), c.y + U(5)}, {c.x + U(5), c.y + U(5)}, kSteel);
    canvas_.Text(c.x + r + U(2), c.y + r + U(6), T(11.0f), "6 KM", kWhite.Fade(0.72f), Align::Right);
}

void Hud::DrawCleanInstruments(const HudInput& in) {
    const Aircraft& player = in.simulation->Player();
    const FlightState& s = player.flight;
    const float margin = canvas_.Width() * (portrait_ ? 0.045f : 0.075f), y = canvas_.Height() * (portrait_ ? 0.765f : 0.745f), w = U(176), h = U(118);
    const auto block = [&](float x, std::string_view first, Ink firstInk, std::string_view firstName, std::string_view second, Ink secondInk, std::string_view secondName) {
        canvas_.Panel(x, y - U(36), w, h, U(7), kPanel.Fade(0.85f));
        canvas_.Text(x + U(14), y, T(23.0f), first, firstInk);
        canvas_.Text(x + w - U(12), y, T(11.0f), firstName, kWhite.Fade(0.72f), Align::Right);
        canvas_.Text(x + U(14), y + U(56), T(23.0f), second, secondInk);
        canvas_.Text(x + w - U(12), y + U(56), T(11.0f), secondName, kWhite.Fade(0.72f), Align::Right);
    };
    const int rounds = player.RoundsLeft(), rockets = player.RocketsLeft();
    block(margin, std::format("{:.0f}", MsToKmh(s.indicatedAirspeed)), kWhite, "KM/H", std::format("{:.0f}", std::max(s.pose.position.y - (s.onGround ? 1.98 : 0.0), 0.0)), kWhite, "ALT M");
    block(canvas_.Width() - margin - w, std::format("{}", rounds), rounds == 0 ? kRed : (rounds < 320 ? kAmber : kWhite), "ROUNDS", std::format("{}", rockets), rockets == 0 ? kMuted : kWhite, "ROCKETS");
}

std::string_view Hud::Warning(const HudInput& in, bool& urgent) const {
    const Mission& mission = in.simulation->MissionState();
    const Aircraft& player = in.simulation->Player();
    const FlightState& s = player.flight;
    urgent = true;
    if (!mission.Running() || !player.Alive() || !mission.Airborne()) return {};
    if (!s.onGround) {
        // Time until the flight path meets the surface ahead
        if (s.velocity.y < -6.0 && s.pose.position.y < 900.0) {
            const double surface = in.simulation->Environment().terrain.MaxHeightAlong(s.pose.position, s.pose.position + s.velocity * 4.0, 8);
            const double height = s.pose.position.y - surface, time = height / -s.velocity.y;
            const double pull = Square(s.airspeed) * (1.0 - std::cos(std::min(std::asin(Clamp(-s.velocity.y / std::max(s.airspeed, 1.0), 0.0, 1.0)), 1.4))) / (3.2 * kGravity);
            if (time < 4.2 || height < pull * 1.25 + 25.0) {
                const bool approach = s.gear > 0.9 && s.velocity.y > -9.0 && height < 160.0;
                if (!approach) return "PULL UP";
            }
        }
        if (s.separation > 0.32 || s.alpha > Radians(17.5)) return "STALL";
    }
    urgent = false;
    if (player.Fraction(Part::EngineLeft) < 0.6 && std::fmod(in.clock, 9.0) < 3.0) return player.Fraction(Part::EngineLeft) <= 0.0 ? "ENGINE FAILED" : "ENGINE DAMAGED";
    if (mission.Phase() == MissionPhase::ReturnToBase && !s.onGround && s.heightAboveGround < 130.0 && s.velocity.y < 0.5 && s.airspeed < KmhToMs(290) && s.gear < 1.0) {
        urgent = true;
        return "GEAR DOWN";
    }
    const int rounds = player.RoundsLeft();
    if (mission.Phase() != MissionPhase::ReturnToBase && rounds < 320 && std::fmod(in.clock, 12.0) < 3.0) return rounds == 0 ? "GUNS EMPTY" : "LOW AMMO";
    if (mission.Phase() == MissionPhase::ReturnToBase && std::fmod(in.clock, 14.0) < 3.0 && Length(s.pose.position) > 3500.0) return "RETURN TO BASE";
    return {};
}

void Hud::DrawMessages(const HudInput& in) {
    const Mission& mission = in.simulation->MissionState();
    const float cx = canvas_.Width() * 0.5f, top = portrait_ ? U(262) : U(in.clean ? 60.0f : 118.0f);
    const auto boxed = [&](float y, float size, std::string_view text, Ink ink, float alpha, bool strong) {
        const float w = canvas_.TextWidth(text, T(size)) + U(36), h = T(size) + U(20);
        canvas_.Panel(cx - w * 0.5f, y - h * 0.5f, w, h, U(6), strong ? Ink{0.52f, 0.045f, 0.03f, 0.80f * alpha} : kPanel.Fade(alpha), ink.Fade(0.60f * alpha), 1.4f);
        canvas_.Text(cx, y + T(size) * 0.5f, T(size), text, (strong ? kWhite : ink).Fade(alpha), Align::Center);
    };
    // One line for events, one below for the most urgent warning. Both stay clear of the gunsight.
    const Banner& banner = mission.CurrentBanner();
    if (!banner.text.empty() && banner.remaining > 0.0 && !in.clean) {
        const float alpha = static_cast<float>(Saturate(banner.remaining / 0.5));
        boxed(top, 23.0f, banner.text, ToneColor(banner.tone), alpha, false);
    }
    const float second = top + U(56);
    if (mission.OutsideArea() && mission.Running()) {
        const std::string text = std::format("RETURN TO PATROL AREA  {:.0f}", std::ceil(mission.BoundaryCountdown()));
        boxed(second, 25.0f, text, kRed, std::fmod(in.clock * 2.0, 1.0) < 0.7 ? 1.0f : 0.6f, true);
        // Arrow toward the middle of the area
        const FlightState& s = in.simulation->Player().flight;
        const Vec3d home = FromEna(geo::kPatrolCenterEastNorth.x, geo::kPatrolCenterEastNorth.y, 1200.0) - s.pose.position;
        const float angle = static_cast<float>(WrapAngle(HeadingOf(home) - s.Heading()));
        const Vec2 c{cx, second + U(58)}, d{std::sin(angle), -std::cos(angle)}, n{-d.y, d.x};
        canvas_.Line(c - d * U(20), c + d * U(12), U(5), kRed);
        canvas_.Triangle(c + d * U(28), c + d * U(8) + n * U(12), c + d * U(8) - n * U(12), kRed);
    } else {
        bool urgent{};
        const std::string_view warning = Warning(in, urgent);
        if (!warning.empty() && (urgent || !in.clean)) boxed(second, 25.0f, warning, urgent ? kRed : kAmber, !urgent || std::fmod(in.clock * 2.6, 1.0) < 0.65 ? 1.0f : 0.45f, urgent);
        else if (mission.NearBoundary() && mission.Running()) boxed(second, 19.0f, "PATROL AREA LIMIT AHEAD", kAmber, 1.0f, false);
        else if (mission.Failure() != FailureReason::None && mission.SinceFinished() > 0.4) boxed(second, 25.0f, FailureText(mission.Failure()), kRed, 1.0f, true);
    }
    if (!in.clean && !in.paused && !mission.Prompt().empty() && mission.Running()) {
        // Between the side panels or above them when the window is narrow, below the tail of the aircraft
        const bool between = !portrait_ && canvas_.Width() > U(1200);
        const float y = canvas_.Height() - (between ? U(48) : U(22 + 166 + 44));
        boxed(y, 19.0f, mission.Prompt(), kWhite, 1.0f, false);
    }
}

void Hud::DrawEdgeArrow(Vec2 direction, Ink ink, float size, std::string_view text) {
    const Vec2 c{canvas_.Width() * 0.5f, canvas_.Height() * 0.46f}, radius{canvas_.Width() * (portrait_ ? 0.40f : 0.34f), canvas_.Height() * (portrait_ ? 0.24f : 0.33f)};
    const Vec2 d = Normalize(direction), n{-d.y, d.x};
    const Vec2 p{c.x + d.x * radius.x, c.y + d.y * radius.y};
    const auto arrow = [&](float s, Ink color) { canvas_.Triangle(p + d * U(s), p - d * U(s * 0.55f) + n * U(s * 0.72f), p - d * U(s * 0.55f) - n * U(s * 0.72f), color); };
    arrow(size + 3.5f, kPanel.Fade(0.9f * ink.a));
    arrow(size, ink);
    if (!text.empty()) Tag(p.x - d.x * U(42), p.y - d.y * U(28) + T(11.5f) * 0.5f, text, ink);
}

void Hud::DrawWorldMarkers(const HudInput& in) {
    const Simulation& sim = *in.simulation;
    const auto offscreen = [&](const Vec3d& world) {
        const Vec3 d(world - view_.origin);
        Vec2 dir{Dot(d, view_.right), -Dot(d, view_.up)};
        // Targets behind the camera point to the shorter turn.
        if (Dot(d, view_.forward) < 0.0f) dir = {dir.x, std::abs(dir.y) + Length(d) * 0.35f};
        return Length(dir) > 1e-3f ? dir : Vec2{0, 1};
    };
    const auto onScreen = [&](Vec2 p, float margin) { return p.x > margin && p.y > margin && p.x < canvas_.Width() - margin && p.y < canvas_.Height() - margin; };

    if (!in.clean) {
        const NavigationMarker& marker = sim.MissionState().Marker();
        if (marker.active) {
            Vec2 p;
            const double range = Distance(marker.position, sim.Player().Position());
            if (view_.Project(marker.position, p) && onScreen(p, U(40))) {
                const float d = U(11);
                canvas_.Polyline({{p.x, p.y - d}, {p.x + d, p.y}, {p.x, p.y + d}, {p.x - d, p.y}}, U(1.8f), kGreen.Fade(0.9f), true);
                // Above the marker, so that the gunsight does not cover the text on a direct course.
                Tag(p.x, p.y - U(28), std::format("{} {}", marker.label, Kilometers(range)), kGreen);
            } else {
                DrawEdgeArrow(offscreen(marker.position), kGreen.Fade(0.85f), 11.0f, Kilometers(range));
            }
        }
    }
    for (int id = 1; id < kAircraftCount; ++id) {
        const Aircraft& a = sim.AllAircraft()[static_cast<size_t>(id)];
        const Contact& contact = contacts_[static_cast<size_t>(id)];
        if (!a.Alive() || !contact.visible) continue;       // Nothing is drawn through clouds or mountains.
        const Vec3d at = Interpolate(a.previousPose, a.flight.pose, in.alpha).position;
        const double range = Distance(at, sim.Player().Position());
        const bool selected = sim.SelectedTarget() == id;
        Vec2 p;
        const bool visible = view_.Project(at, p) && onScreen(p, U(24));
        if (visible) {
            const float half = std::max(static_cast<float>(a.spec->span * 0.60 / range / view_.tanY) * canvas_.Height() * 0.5f, U(selected ? 15.0f : 8.0f));
            if (half > canvas_.Height() * 0.3f) continue;
            if (selected) {
                const float corner = half * 0.42f;
                for (const float sx : {-1.0f, 1.0f}) {
                    for (const float sy : {-1.0f, 1.0f}) {
                        const Vec2 q{p.x + sx * half, p.y + sy * half * 0.8f};
                        canvas_.Polyline({{q.x - sx * corner, q.y}, q, {q.x, q.y - sy * corner}}, U(1.9f), kAmber);
                    }
                }
                if (!in.clean) Tag(p.x, p.y + half * 0.8f + U(23), std::format("{} {}", a.spec->displayName, Kilometers(range)), kAmber);
            } else if (!in.clean) {
                const float d = U(6), y = p.y - half - U(6);
                canvas_.Polyline({{p.x - d, y - d}, {p.x, y}, {p.x + d, y - d}}, U(1.8f), kRed.Fade(0.85f));
            }
        } else if (range < 4500.0) {
            DrawEdgeArrow(offscreen(at), selected ? kAmber : kRed.Fade(0.85f), selected ? 14.0f : 10.0f, selected && !in.clean ? Kilometers(range) : std::string{});
        }
    }
    // Direction of incoming fire: 12 o'clock is straight ahead.
    const FlightState& s = sim.Player().flight;
    for (const Cue& cue : cues_) {
        const Vec3d local = s.pose.ToLocal(cue.from);
        const float angle = std::atan2(static_cast<float>(local.x), static_cast<float>(-local.z)), fade = static_cast<float>(1.0 - cue.age / 1.1);
        canvas_.Arc({canvas_.Width() * 0.5f, canvas_.Height() * 0.46f}, canvas_.Height() * 0.21f, U(6), angle - 0.20f, angle + 0.20f, kRed.Fade(0.75f * fade));
    }
}

void Hud::DrawGunsight(const HudInput& in) {
    const Simulation& sim = *in.simulation;
    const Aircraft& player = sim.Player();
    if (!player.Alive() || in.rear) return;
    const Pose pose = Interpolate(player.previousPose, player.flight.pose, in.alpha);
    Vec2 p;
    if (!view_.Project(pose.ToWorld(ConvergencePoint(*player.spec)), p)) return;
    const Ink ink = kWhite.Fade(0.92f);
    const float r = U(19);
    canvas_.Circle(p, r, U(1.5f), ink);
    canvas_.Disk(p, U(2.1f), kAmber);
    for (int i = 0; i < 4; ++i) {
        const float a = kPiF * 0.5f * static_cast<float>(i);
        const Vec2 d{std::cos(a), std::sin(a)};
        if (i != 3) canvas_.Line(p + d * (r + U(2)), p + d * (r + U(11)), U(1.5f), ink);
    }
    if (hitMarker_ > 0.0) {
        for (int i = 0; i < 4; ++i) {
            const float a = kPiF * (0.25f + 0.5f * static_cast<float>(i));
            const Vec2 d{std::cos(a), std::sin(a)};
            canvas_.Line(p + d * U(7), p + d * U(14), U(2.2f), kRed);
        }
    }
    // Advisory lead point at the convergence distance, so aligning both circles aligns the guns.
    const int id = sim.SelectedTarget();
    if (id <= 0 || !contacts_[static_cast<size_t>(id)].visible) return;
    const Aircraft& target = sim.AllAircraft()[static_cast<size_t>(id)];
    const Vec3d at = Interpolate(target.previousPose, target.flight.pose, in.alpha).position;
    if (!target.Alive() || Distance(at, pose.position) > kLeadRange) return;
    Vec3d direction;
    double time{};
    if (!SolveLead(pose.position, player.Velocity(), at, target.Velocity(), direction, time)) return;
    Vec2 lead, body;
    if (!view_.Project(pose.position + direction * player.spec->convergence, lead)) return;
    const float d = U(9);
    canvas_.Polyline({{lead.x, lead.y - d}, {lead.x + d, lead.y}, {lead.x, lead.y + d}, {lead.x - d, lead.y}}, U(1.7f), kAmber.Fade(0.95f), true);
    canvas_.Disk(lead, U(1.5f), kAmber);
    if (view_.Project(at, body)) {
        const Vec2 delta = lead - body;
        const float length = Length(delta);
        if (length > U(30)) canvas_.Line(body + delta * (U(18) / length), lead - delta * (U(11) / length), U(1.0f), kAmber.Fade(0.40f));
    }
}

void Hud::DrawReady(const HudInput& in) {
    const float cx = canvas_.Width() * 0.5f, w = U(portrait_ ? 820.0f : 700.0f), h = U(248), y = canvas_.Height() * (portrait_ ? 0.14f : 0.085f);
    canvas_.Panel(cx - w * 0.5f, y, w, h, U(10), kPanel.Fade(1.12f), kPanelEdge, 1.0f);
    canvas_.Text(cx, y + U(74), T(43.0f), "BREAKWATER", kWhite, Align::Center);
    canvas_.Line({cx - U(150), y + U(92)}, {cx + U(150), y + U(92)}, U(1.4f), kAmber.Fade(0.8f));
    canvas_.Text(cx, y + U(120), T(17.0f), "HARBOR PATROL", kAmber, Align::Center);
    canvas_.Paragraph(cx, y + U(150), T(13.0f), w - U(90), U(20), in.simulation->MissionState().Objective(), kWhite.Fade(0.9f), Align::Center);
    const float pulse = 0.84f + 0.16f * static_cast<float>(std::sin(in.clock * 3.4));
    canvas_.Text(cx, y + h - U(46), T(17.0f), "PRESS ENTER TO START", kGreen.Fade(pulse), Align::Center);
    canvas_.Text(cx, y + h - U(17), T(11.5f), in.controls ? "H - HIDE CONTROLS" : "H - SHOW CONTROLS", kMuted, Align::Center);
}

void Hud::DrawControls(const HudInput& in) {
    struct Row { std::string_view key, action; };
    static constexpr Row kRows[] = {{"W / S", "THROTTLE UP / DOWN"},   {"UP / DOWN", "NOSE DOWN / NOSE UP"}, {"A / D", "ROLL LEFT / RIGHT"},      {"Q / E", "YAW LEFT / RIGHT"},
                                    {"B", "WHEEL BRAKES"},             {"G", "LANDING GEAR"},               {"F", "FLAPS TAKEOFF, UP, LANDING"}, {"SPACE", "FIRE GUNS"},
                                    {"R", "FIRE ONE ROCKET"},          {"TAB", "NEXT TARGET"},              {"C", "CHASE / COWLING VIEW"},       {"V", "HOLD TO LOOK BACK"},
                                    {"H", "CONTROLS"},                 {"F2 / F3", "CLEAN VIEW / DIAGNOSTICS"}, {"ESC", "PAUSE MENU"}};
    const float w = U(420), row = U(24.5f), h = row * static_cast<float>(std::size(kRows)) + U(56);
    const bool ready = in.simulation->MissionState().Phase() == MissionPhase::Ready;
    const float x = portrait_ ? (canvas_.Width() - w) * 0.5f : canvas_.Width() - U(22) - w, y = portrait_ ? canvas_.Height() * (ready ? 0.30f : 0.17f) : U(ready ? 60.0f : 118.0f);
    canvas_.Panel(x, y, w, h, U(8), kPanel.Fade(1.35f), kPanelEdge, 1.0f);
    canvas_.Text(x + U(18), y + U(31), T(14.0f), "CONTROLS", kAmber);
    float line = y + U(60);
    for (const Row& r : kRows) {
        canvas_.Text(x + U(18), line, T(12.0f), r.key, kWhite);
        canvas_.Text(x + U(132), line, T(12.0f), r.action, kMuted.Fade(1.35f));
        line += row;
    }
}

void Hud::DrawPause(const HudInput& in) {
    canvas_.Panel(0, 0, canvas_.Width(), canvas_.Height(), 0, {0.0f, 0.01f, 0.02f, 0.48f});
    const float w = U(420), h = U(292), x = (canvas_.Width() - w) * 0.5f, y = (canvas_.Height() - h) * 0.46f;
    canvas_.Panel(x, y, w, h, U(10), kPanel.Fade(1.5f), kPanelEdge, 1.0f);
    canvas_.Text(x + w * 0.5f, y + U(54), T(26.0f), "PAUSED", kWhite, Align::Center);
    static constexpr std::string_view kItems[kMenuItems] = {"RESUME", "RESTART MISSION", "EXIT"};
    for (int i = 0; i < kMenuItems; ++i) {
        const float row = y + U(112) + static_cast<float>(i) * U(46);
        const bool active = i == in.menuSelection;
        if (active) {
            canvas_.Panel(x + U(36), row - U(27), w - U(72), U(40), U(6), kAmber.Fade(0.20f), kAmber.Fade(0.8f), 1.4f);
            canvas_.Triangle({x + U(62), row - U(7)}, {x + U(52), row - U(14)}, {x + U(52), row}, kAmber);
        }
        canvas_.Text(x + w * 0.5f, row, T(17.0f), kItems[i], active ? kAmber : kWhite, Align::Center);
    }
    canvas_.Text(x + w * 0.5f, y + h - U(20), T(11.0f), "UP / DOWN - SELECT    ENTER - CONFIRM", kMuted, Align::Center);
}

void Hud::DrawResults(const HudInput& in) {
    const Mission& mission = in.simulation->MissionState();
    const MissionResult& r = mission.Result();
    const bool success = mission.Phase() == MissionPhase::Complete;
    const float w = U(610), h = U(success ? 520.0f : 500.0f), x = (canvas_.Width() - w) * 0.5f, y = (canvas_.Height() - h) * 0.44f;
    canvas_.Panel(x, y, w, h, U(10), kPanel.Fade(1.45f), kPanelEdge, 1.0f);
    canvas_.Text(x + w * 0.5f, y + U(62), T(31.0f), success ? "MISSION COMPLETE" : "MISSION FAILED", success ? kGreen : kRed, Align::Center);
    canvas_.Text(x + w * 0.5f, y + U(94), T(14.0f), success ? (mission.PrecisionLanding() ? "PRECISION LANDING" : "SAFE LANDING") : FailureText(mission.Failure()), success ? kAmber : kWhite, Align::Center);
    float row = y + U(140);
    const auto line = [&](std::string_view name, const std::string& value, Ink ink = kWhite) {
        canvas_.Text(x + U(40), row, T(14.0f), name, kMuted.Fade(1.3f));
        canvas_.Text(x + w - U(40), row, T(15.0f), value, ink, Align::Right);
        canvas_.Line({x + U(40), row + U(11)}, {x + w - U(40), row + U(11)}, U(0.8f), kMuted.Fade(0.22f));
        row += U(33);
    };
    line("ELAPSED TIME", Clock(r.time));
    line("AIRCRAFT DESTROYED", std::format("{} / {}", r.vipers + r.mantas, Mission::kEnemyTotal));
    line("GUN ACCURACY", r.roundsFired > 0 ? std::format("{:.1f}%   {} OF {}", r.Accuracy() * 100.0, r.roundsHit, r.roundsFired) : "NO ROUNDS FIRED");
    line("ROCKETS FIRED", std::format("{}   HITS {}", r.rocketsFired, r.rocketsHit));
    line("DAMAGE TAKEN", std::format("{:.0f}", r.damageTaken));
    line("LANDING SCORE", std::format("{}", r.landingScore));
    row += U(6);
    canvas_.Text(x + U(40), row + U(8), T(18.0f), "TOTAL SCORE", kWhite);
    canvas_.Text(x + w - U(40), row + U(8), T(25.0f), std::format("{}", r.totalScore), kAmber, Align::Right);
    row += U(44);
    canvas_.Text(x + U(40), row, T(14.0f), in.newBest ? "NEW BEST SCORE" : "BEST SCORE", in.newBest ? kGreen : kMuted.Fade(1.3f));
    canvas_.Text(x + w - U(40), row, T(15.0f), in.bestScore > 0 ? std::format("{}", in.bestScore) : "NONE YET", in.newBest ? kGreen : kWhite, Align::Right);
    const float pulse = 0.84f + 0.16f * static_cast<float>(std::sin(in.clock * 3.4));
    canvas_.Text(x + w * 0.5f, y + h - U(26), T(16.0f), success ? "PRESS ENTER TO FLY AGAIN" : "PRESS ENTER TO RETRY", kGreen.Fade(pulse), Align::Center);
}

void Hud::DrawDiagnostics(const HudInput& in) {
    const Diagnostics& d = *in.measurements;
    const Simulation& sim = *in.simulation;
    const FlightState& s = sim.Player().flight;
    std::vector<std::pair<std::string_view, std::string>> rows;
    const auto measured = [](double v, const char* unit) { return v < 0.0 ? std::string("UNAVAILABLE") : std::format("{:.2f} {}", v, unit); };
    rows.emplace_back("FPS", d.framesPerSecond < 0.0 ? "UNAVAILABLE" : std::format("{:.1f}", d.framesPerSecond));
    rows.emplace_back("CPU FRAME", measured(d.cpuMilliseconds, "MS"));
    rows.emplace_back("GPU FRAME", measured(d.gpuMilliseconds, "MS"));
    rows.emplace_back("PHYSICS STEPS", std::format("{} PER FRAME", d.physicsSteps));
    rows.emplace_back("DROPPED STEPS", std::format("{}", d.droppedSteps));
    rows.emplace_back("EAST NORTH ALT", std::format("{:.0f} {:.0f} {:.1f}", s.pose.position.x, -s.pose.position.z, s.pose.position.y));
    rows.emplace_back("AIRSPEED", std::format("{:.1f} KM/H TRUE", MsToKmh(s.airspeed)));
    rows.emplace_back("GROUND SPEED", std::format("{:.1f} KM/H", MsToKmh(s.groundSpeed)));
    rows.emplace_back("ANGLE OF ATTACK", std::format("{:.1f}^", Degrees(s.alpha)));
    rows.emplace_back("SIDESLIP", std::format("{:.1f}^", Degrees(s.beta)));
    rows.emplace_back("LOAD FACTOR", std::format("{:.2f} G", s.loadFactor));
    rows.emplace_back("VERTICAL SPEED", std::format("{:+.1f} M/S", s.VerticalSpeed()));
    rows.emplace_back("ENGINE POWER", std::format("{:.0f} KW", s.engine[0].power / 1000.0));
    rows.emplace_back("GEAR / FLAPS", std::format("{:.0f}% / {:.0f}% {}", s.gear * 100.0, s.flap * 100.0, FlapName(sim.Controls().Flaps())));
    const int target = sim.SelectedTarget();
    if (target > 0) {
        rows.emplace_back("TARGET", std::format("{} {:.0f} M", sim.AllAircraft()[static_cast<size_t>(target)].spec->name, Distance(s.pose.position, sim.AllAircraft()[static_cast<size_t>(target)].Position())));
        rows.emplace_back("TARGET AI", AiStateName(sim.Pilot(target).State()));
    } else {
        rows.emplace_back("TARGET", "NONE");
    }
    rows.emplace_back("ROUNDS / ROCKETS", std::format("{} / {} LIVE", sim.Weapons().LiveRounds(), sim.Weapons().LiveRockets()));
    rows.emplace_back("PARTICLES", std::format("{}", d.particles));
    rows.emplace_back("DEBRIS", std::format("{}", sim.Weapons().LiveDebris()));
    rows.emplace_back("TRIANGLES", std::format("{}", d.triangles));
    rows.emplace_back("DRAW CALLS", std::format("{}", d.drawCalls));
    rows.emplace_back("PRESENT MODE", d.presentMode);
    const float row = std::max(U(18.5f), 14.0f), size = std::max(U(11.0f), 8.2f), w = std::max(U(390), 300.0f), x = U(22), y = U(portrait_ ? 240.0f : 164.0f), h = row * static_cast<float>(rows.size()) + U(20);
    canvas_.Panel(x, y, w, h, U(6), kPanel.Fade(1.25f), kPanelEdge, 1.0f);
    float line = y + row + U(3);
    for (const auto& [name, value] : rows) {
        canvas_.Text(x + U(12), line, size, name, kMuted);
        canvas_.Text(x + w - U(12), line, size, value, kWhite, Align::Right);
        line += row;
    }
}

}  // namespace bw
