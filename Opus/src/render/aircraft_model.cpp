#include "render/aircraft_model.h"

#include <memory>

#include "render/aircraft_shapes.h"

namespace bw {
namespace {

using namespace shape;

EmitStyle Style(uint8_t part, Finish finish = Finish::Skin, Layout layout = Layout::Plain, float density = 1.0f, float occlusion = 1.0f) {
    EmitStyle s;
    s.part = part;
    s.finish = finish;
    s.layout = layout;
    s.density = density;
    s.occlusion = occlusion;
    return s;
}

/// Geometry of one design at one level of detail. Opaque parts and glazing are collected separately.
struct Assembly {
    ModelBuilder body;
    ModelBuilder glass;
    AircraftModel& model;
    const AircraftSpec& spec;
    Assembly(ModelBuilder::ChartMap& charts, float detail, AircraftModel& m, const AircraftSpec& s) : body(charts, detail), glass(charts, detail), model(m), spec(s) {}
    bool Fine() const { return body.Detail() > 0.75f; }
    bool Medium() const { return body.Detail() > 0.35f; }
};

struct WingLayout {
    Foil right;
    float breakAt{};                 ///< Span position where a damaged wing separates
    ControlCut flap, aileron;
    std::vector<SkinHole> innerHoles, outerHoles;
};

Foil Mirror(Foil foil) {
    foil.span.x = -foil.span.x;
    foil.root.x = -foil.root.x;
    return foil;
}

void AddWings(Assembly& a, const WingLayout& w) {
    ModelBuilder& b = a.body;
    // The center section runs through the fuselage and stays with it.
    Foil center = w.right;
    std::vector<SkinHole> holes = w.innerHoles;
    for (const SkinHole& hole : w.innerHoles) holes.push_back({-hole.s1, -hole.s0, hole.c0, hole.c1});
    center.tipBegin = center.tipEnd = 0.0f;
    EmitFoil(b, center, -w.breakAt, w.breakAt, Style(PartBody, Finish::Skin, Layout::Wing), "wing center", {}, holes, false);
    for (const bool left : {true, false}) {
        const Foil foil = left ? Mirror(w.right) : w.right;
        const std::string side = left ? " L" : " R";
        const uint8_t part = left ? PartWingL : PartWingR;
        ControlCut flap = w.flap, aileron = w.aileron;
        flap.part = left ? PartFlapL : PartFlapR;
        aileron.part = left ? PartAileronL : PartAileronR;
        const EmitStyle skin = Style(part, Finish::Skin, Layout::Wing);
        EmitFoil(b, foil, w.breakAt, w.right.tipEnd, skin, "wing" + side, {flap, aileron}, w.outerHoles, false);
        a.model.hinges[flap.part] = EmitControl(b, foil, flap, skin, "flap" + side);
        a.model.hinges[aileron.part] = EmitControl(b, foil, aileron, skin, "aileron" + side);
        for (const SkinHole& hole : w.outerHoles) EmitWell(b, foil, hole, part, "strut well");
        if (a.Medium()) {
            const std::vector<Vec3> outline = foil.Outline(w.breakAt, 26);
            const Vec3 out{left ? -1.0f : 1.0f, 0, 0};
            std::vector<Vec3> spars;
            for (const float c : {0.22f, 0.38f, 0.64f}) for (const float h : {1.0f, -1.0f}) spars.push_back(foil.Point(w.breakAt, c, h, 0.03f));
            EmitBreak(b, outline, out, left ? PartStubWingL : PartStubWingR, 1.0f, left ? 21u : 22u, spars);
            EmitBreak(b, outline, -out, left ? PartTornWingL : PartTornWingR, 1.0f, left ? 23u : 24u, spars);
        }
    }
    for (const SkinHole& hole : w.innerHoles) {
        EmitWell(b, w.right, hole, PartBody, "wheel well");
        EmitWell(b, Mirror(w.right), hole, PartBody, "wheel well");
    }
}

/// Fixed and moving tail surfaces of a conventional tail.
void AddTail(Assembly& a, const Foil& stabilizer, const ControlCut& elevator, const Foil& fin, const ControlCut& rudder) {
    ModelBuilder& b = a.body;
    for (const bool left : {true, false}) {
        const Foil foil = left ? Mirror(stabilizer) : stabilizer;
        const std::string side = left ? " L" : " R";
        const EmitStyle skin = Style(PartTail, Finish::Skin, Layout::Tail);
        EmitFoil(b, foil, stabilizer.keys.front().s, stabilizer.tipEnd, skin, "stabilizer" + side, {elevator}, {}, false);
        a.model.hinges[PartElevator] = EmitControl(b, foil, elevator, skin, "elevator" + side);
    }
    a.model.hinges[PartElevator].pivot.x = 0.0f;
    const EmitStyle skin = Style(PartTail, Finish::Skin, Layout::Fin);
    EmitFoil(b, fin, fin.keys.front().s, fin.tipEnd, skin, "fin", {rudder}, {}, false);
    a.model.hinges[PartRudderL] = EmitControl(b, fin, rudder, skin, "rudder");
}

void AddWheel(Assembly& a, const Vec3& center, float radius, float width, uint8_t part, const std::string& name) {
    ModelBuilder& b = a.body;
    const int sides = b.Steps(32, 10);
    // Tire profile revolved around the axle
    const float half = width * 0.5f, inner = radius * 0.60f;
    const std::vector<Vec2> profile{{-half * 0.72f, inner}, {-half * 0.98f, inner + (radius - inner) * 0.30f}, {-half * 0.94f, inner + (radius - inner) * 0.68f}, {-half * 0.62f, radius * 0.975f},
                                    {-half * 0.22f, radius}, {half * 0.22f, radius}, {half * 0.62f, radius * 0.975f}, {half * 0.94f, inner + (radius - inner) * 0.68f},
                                    {half * 0.98f, inner + (radius - inner) * 0.30f}, {half * 0.72f, inner}};
    const auto revolve = [&](const std::vector<Vec2>& shape, const EmitStyle& style, const std::string& chart) {
        Grid g(static_cast<int>(shape.size()), sides + 1);
        for (int r = 0; r < g.rows; ++r) {
            for (int c = 0; c <= sides; ++c) {
                const float angle = 2.0f * kPiF * static_cast<float>(c) / static_cast<float>(sides);
                const Vec2 p = shape[static_cast<size_t>(r)];
                g.At(r, c) = center + Vec3{p.x, p.y * std::cos(angle), p.y * std::sin(angle)};
                g.Panel(r, c) = {angle, p.y / radius};
            }
        }
        EmitStyle s = style;
        s.closed = true;
        s.flip = true;
        b.Emit(g, s, chart);
    };
    revolve(profile, Style(part, Finish::Rubber, Layout::Plain, 0.8f), name + " tire");
    const std::vector<Vec2> hub{{-half * 0.30f, 0.0f}, {-half * 0.34f, inner * 0.28f}, {-half * 0.10f, inner * 0.40f}, {-half * 0.12f, inner * 0.82f}, {-half * 0.76f, inner * 0.90f}, {-half * 0.74f, inner * 1.02f}};
    revolve(hub, Style(part, Finish::Hub, Layout::Plain, 0.9f), name + " hub");
    std::vector<Vec2> other;
    for (auto it = hub.rbegin(); it != hub.rend(); ++it) other.push_back({-it->x, it->y});
    revolve(other, Style(part, Finish::Hub, Layout::Plain, 0.9f), name + " hub outside");
    if (a.Medium()) b.Tube({center - Vec3{half * 0.2f, 0, 0}, center + Vec3{half * 0.55f, 0, 0}}, {inner * 0.55f, inner * 0.55f}, b.Steps(16, 8), Style(part, Finish::Steel, Layout::Plain, 0.5f), "brake drum");
}

/// Main gear leg that folds sideways into the wing, with oleo strut, scissor link, wheel and doors.
void AddMainGear(Assembly& a, const WingLayout& wing, int index, const Vec3& pivot, const Vec3& retracted, const SkinHole& legHole, const SkinHole* wheelHole) {
    ModelBuilder& b = a.body;
    const bool left = index == 0;
    const uint8_t strut = static_cast<uint8_t>(PartStrutL + index), oleo = static_cast<uint8_t>(PartOleoL + index), wheel = static_cast<uint8_t>(PartWheelL + index);
    const float side = left ? -1.0f : 1.0f;
    const Vec3 axle(a.spec.wheels[static_cast<size_t>(index)].axle);
    const float radius = static_cast<float>(a.spec.wheels[static_cast<size_t>(index)].radius);
    const Vec3 inboard{-side * radius * 0.42f, 0, 0};
    const Vec3 foot = axle - inboard * 0.62f;           // The leg stands beside the wheel on the outer side.
    const Vec3 leg = foot - pivot, direction = Normalize(leg), knee = pivot + leg * 0.52f;
    const EmitStyle steel = Style(strut, Finish::Steel, Layout::Plain, 0.7f);
    b.Tube({pivot - Vec3{0, 0, 0.09f}, pivot + Vec3{0, 0, 0.09f}}, {0.055f, 0.055f}, b.Steps(12, 6), steel, "gear trunnion");
    b.Tube({pivot, knee, knee + direction * 0.03f}, {0.056f, 0.056f, 0.066f}, b.Steps(14, 6), steel, "gear cylinder");
    b.Tube({knee - direction * 0.12f, foot + direction * 0.02f}, {0.040f, 0.040f}, b.Steps(12, 6), Style(oleo, Finish::Chrome, Layout::Plain, 0.7f), "gear piston");
    b.Tube({foot + Vec3{side * 0.03f, 0, 0}, axle + inboard * 0.12f}, {0.036f, 0.032f}, b.Steps(10, 5), Style(oleo, Finish::Steel, Layout::Plain, 0.6f), "gear axle");
    if (a.Medium()) {
        // Scissor links and the hydraulic line on the front of the leg
        const Vec3 elbow = Lerp(knee, foot, 0.42f) + Vec3{0, 0, 0.13f};
        b.Tube({knee + Vec3{0, 0, 0.04f}, elbow}, {0.017f, 0.014f}, 6, steel, "scissor upper");
        b.Tube({elbow, foot + Vec3{0, 0.05f, 0.03f}}, {0.014f, 0.017f}, 6, Style(oleo, Finish::Steel, Layout::Plain, 0.5f), "scissor lower");
        b.Tube({pivot + Vec3{0, -0.05f, -0.06f}, Lerp(pivot, knee, 0.5f) + Vec3{side * 0.02f, 0, -0.075f}, knee + Vec3{0, 0, -0.06f}}, {0.009f, 0.009f, 0.009f}, 5, Style(strut, Finish::Rubber, Layout::Plain, 0.4f), "brake line");
        const Vec3 brace = pivot + Vec3{-side * 0.42f, 0.03f, 0.02f};
        b.Tube({brace, Lerp(pivot, knee, 0.72f)}, {0.024f, 0.020f}, 7, steel, "drag brace");
    }
    AddWheel(a, axle, radius, radius * 0.52f, wheel, left ? "wheel L" : "wheel R");

    AircraftModel::GearLeg& gear = a.model.gear[static_cast<size_t>(index)];
    gear.pivot = pivot;
    const Vec3 from = Normalize(axle - pivot), to = Normalize(retracted - pivot);
    gear.axis = Normalize(Cross(from, to));
    gear.angle = std::acos(Clamp(Dot(from, to), -1.0f, 1.0f));
    gear.slide = -direction;
    gear.wheel = axle;
    gear.radius = radius;

    // The leg door is cut from the wing skin and then carried by the leg: undo the retraction for its rest position.
    const Foil foil = left ? Mirror(wing.right) : wing.right;
    const size_t first = b.vertices.size();
    EmitSkinPanel(b, foil, legHole, 0.014f, Style(static_cast<uint8_t>(PartLegDoorL + index), Finish::Skin, Layout::Wing), left ? "leg door L" : "leg door R");
    const Quat unfold = Quat::AxisAngle(gear.axis, -gear.angle);
    for (size_t i = first; i < b.vertices.size(); ++i) {
        ModelVertex& v = b.vertices[i];
        v.position = pivot + unfold.Rotate(v.position - pivot);
        // Decode, rotate and encode the normal again.
        Vec2 e{static_cast<float>(static_cast<int16_t>(v.normal & 0xFFFF)) / 32767.0f, static_cast<float>(static_cast<int16_t>(v.normal >> 16)) / 32767.0f};
        Vec3 n{e.x, e.y, 1.0f - std::abs(e.x) - std::abs(e.y)};
        if (n.z < 0.0f) n = {(1.0f - std::abs(e.y)) * (e.x >= 0 ? 1.0f : -1.0f), (1.0f - std::abs(e.x)) * (e.y >= 0 ? 1.0f : -1.0f), n.z};
        v.normal = PackNormal(unfold.Rotate(Normalize(n)));
    }
    if (wheelHole != nullptr) {
        const uint8_t door = static_cast<uint8_t>(PartInnerDoorL + index);
        EmitSkinPanel(b, foil, *wheelHole, 0.014f, Style(door, Finish::Skin, Layout::Wing), left ? "wheel door L" : "wheel door R");
        const Vec3 h0 = foil.Point(wheelHole->s0, wheelHole->c0, -1.0f), h1 = foil.Point(wheelHole->s0, wheelHole->c1, -1.0f);
        gear.innerDoor = {(h0 + h1) * 0.5f, Normalize(h1 - h0)};
        gear.innerDoorAngle = -side * Radians(86.0f);
    }
}

/// Steerable tailwheel that swings forward through a slot into the tail cone, closed by two doors.
void AddTailWheel(Assembly& a, const Body& body, float stemTop) {
    ModelBuilder& b = a.body;
    const Vec3 axle(a.spec.wheels[2].axle);
    const float radius = static_cast<float>(a.spec.wheels[2].radius);
    const Vec3 pivot{0, stemTop, axle.z - 0.16f};
    b.Tube({pivot, Vec3{0, axle.y + radius * 1.2f, axle.z - 0.03f}}, {0.034f, 0.028f}, b.Steps(10, 5), Style(PartTailStrut, Finish::Steel, Layout::Plain, 0.6f), "tail strut");
    if (a.Medium()) {
        for (const float side : {-1.0f, 1.0f}) {
            b.Tube({Vec3{side * radius * 0.45f, axle.y + radius * 1.18f, axle.z - 0.03f}, axle + Vec3{side * radius * 0.45f, 0, 0}}, {0.016f, 0.016f}, 6, Style(PartTailStrut, Finish::Steel, Layout::Plain, 0.5f), "tail fork");
        }
        b.Tube({Vec3{-radius * 0.47f, axle.y + radius * 1.18f, axle.z - 0.03f}, Vec3{radius * 0.47f, axle.y + radius * 1.18f, axle.z - 0.03f}}, {0.02f, 0.02f}, 6, Style(PartTailStrut, Finish::Steel, Layout::Plain, 0.5f), "tail yoke");
    }
    AddWheel(a, axle, radius, radius * 0.62f, PartTailWheel, "tail wheel");
    AircraftModel::GearLeg& gear = a.model.gear[2];
    gear.pivot = pivot;
    gear.axis = {1, 0, 0};
    gear.slide = {0, 1, 0};
    gear.wheel = axle;
    gear.radius = radius;
    // The stowed wheel ends in the middle of the cone.
    Vec3 stowed = axle;
    float best = 1e9f;
    for (float degrees = 80.0f; degrees <= 135.0f; degrees += 1.0f) {
        const Vec3 p = pivot + Quat::AxisAngle(gear.axis, Radians(degrees)).Rotate(axle - pivot);
        const Station s = body.At(p.z);
        const float error = std::abs(p.y - (s.center + 0.5f * (s.up - s.down)));
        if (error >= best) continue;
        best = error;
        gear.angle = Radians(degrees);
        stowed = p;
    }

    // Slot and doors follow the skin of the cone. The slot is a dark patch just outside the skin that the doors cover.
    const float front = stowed.z - radius * 1.12f, back = pivot.z + 0.07f, spread = Radians(47.0f);
    const auto patch = [&](float a0, float a1, float inset, const EmitStyle& style, const std::string& chart) {
        const int rows = b.Steps(16, 5), columns = b.Steps(6, 3);
        Grid g(rows + 1, columns + 1);
        for (int r = 0; r <= rows; ++r) {
            const float z = Lerp(front, back, static_cast<float>(r) / static_cast<float>(rows));
            for (int c = 0; c <= columns; ++c) {
                const float angle = Lerp(a0, a1, static_cast<float>(c) / static_cast<float>(columns));
                g.At(r, c) = body.Point(z, angle, inset);
                const Station s = body.At(z);
                g.Panel(r, c) = {z, std::abs(angle + 0.5f * kPiF) * 0.5f * (s.width + s.down)};
            }
        }
        EmitStyle emit = style;
        emit.flip = !style.flip;
        b.Emit(g, emit, chart);
    };
    constexpr float kKeel = -0.5f * kPiF;
    patch(kKeel - spread, kKeel + spread, -0.003f, Style(PartTail, Finish::Interior, Layout::Plain, 0.3f, 0.12f), "tail well");
    for (int side = 0; side < 2; ++side) {
        const uint8_t part = static_cast<uint8_t>(PartTailDoorL + side);
        const float edge = side == 0 ? kKeel - spread : kKeel + spread;
        const float a0 = side == 0 ? edge : kKeel, a1 = side == 0 ? kKeel : edge;
        patch(a0, a1, -0.007f, Style(part, Finish::Skin, Layout::Fuselage), side == 0 ? "tail door L" : "tail door R");
        EmitStyle inner = Style(part, Finish::Interior, Layout::Plain, 0.4f, 0.6f);
        inner.flip = true;
        patch(a0, a1, -0.005f, inner, side == 0 ? "tail door L inside" : "tail door R inside");
        a.model.hinges[part] = {body.Point(Lerp(front, back, 0.5f), edge, -0.007f), Normalize(body.Point(back, edge) - body.Point(front, edge))};
    }
}

/// Spinner with hub and three twisted blades around a propeller axis.
void AddPropeller(Assembly& a, int index, float spinnerRadius, float spinnerLength, float bluntness) {
    ModelBuilder& b = a.body;
    const Vec3 hub(a.spec.propeller[static_cast<size_t>(index)]);
    const uint8_t part = static_cast<uint8_t>(PartPropL + index);
    const int rows = b.Steps(18, 6), sides = b.Steps(32, 10);
    const float back = hub.z + 0.17f, tip = back - spinnerLength;
    Grid g(rows + 2, sides + 1);
    for (int r = 0; r <= rows + 1; ++r) {
        const float t = std::min(static_cast<float>(r) / static_cast<float>(rows), 1.0f), u = t * t * (1.0f - 0.35f * t) / 0.65f;
        const float radius = r > rows ? spinnerRadius * 0.80f : spinnerRadius * std::pow(std::max(1.0f - std::pow(1.0f - u, bluntness), 0.0f), 0.62f);
        const float z = r > rows ? back + 0.004f : Lerp(tip, back, u);
        for (int c = 0; c <= sides; ++c) {
            const float angle = 2.0f * kPiF * static_cast<float>(c) / static_cast<float>(sides);
            g.At(r, c) = {hub.x + radius * std::cos(angle), hub.y + radius * std::sin(angle), z};
            g.Panel(r, c) = {z - tip, angle * spinnerRadius};
        }
    }
    EmitStyle s = Style(part, Finish::Spinner);
    s.closed = true;
    s.flip = true;
    b.Emit(g, s, index == 0 ? "spinner L" : "spinner R");
    a.model.hinges[part] = {hub, {0, 0, 1}};
    a.model.propRadius = static_cast<float>(a.spec.propDiameter * 0.5);

    // Blades are twisted from a coarse root to a fine tip and drawn as a separate range.
    const float length = a.model.propRadius;
    for (int blade = 0; blade < 3; ++blade) {
        const float around = 2.0f * kPiF * static_cast<float>(blade) / 3.0f + 0.5f * kPiF;
        const Vec3 radial{std::cos(around), std::sin(around), 0}, tangent{-std::sin(around), std::cos(around), 0};
        const int stations = b.Steps(16, 5), section = b.Steps(12, 5);
        Grid p(stations + 1, section + 1);
        for (int r = 0; r <= stations; ++r) {
            const float t = Lerp(0.10f, 1.0f, static_cast<float>(r) / static_cast<float>(stations));
            const float chord = (t < 0.22f ? Lerp(0.115f, 0.20f, (t - 0.10f) / 0.12f) : Lerp(0.20f, 0.245f, SmoothStep(0.22f, 0.45f, t)) * (1.0f - 0.36f * SmoothStep(0.55f, 1.0f, t))) *
                                std::sqrt(std::max(1.0f - std::pow(Saturate((t - 0.90f) / 0.10f), 2.4f), 0.0f)) + 0.002f;
            const float pitch = std::atan2(1.35f, 2.0f * kPiF * std::max(t, 0.18f)) + Radians(4.0f), thickness = Lerp(0.105f, 0.018f, std::sqrt(Saturate((t - 0.10f) / 0.6f))) * 0.5f;
            // The advancing edge leads in the direction of rotation, which is clockwise seen from behind.
            const Vec3 along = -tangent * std::cos(pitch) - Vec3{0, 0, 1} * std::sin(pitch), normal = Cross(radial, along);
            for (int c = 0; c <= section; ++c) {
                const float angle = 2.0f * kPiF * static_cast<float>(c) / static_cast<float>(section);
                const Vec3 offset = along * (std::cos(angle) * chord * 0.5f) + normal * (std::sin(angle) * std::min(thickness, chord * 0.5f));
                p.At(r, c) = hub + radial * (t * length) + offset;
                p.Panel(r, c) = {t, std::cos(angle)};
            }
        }
        EmitStyle style = Style(part, Finish::Blade, Layout::Plain, 0.7f);
        style.closed = true;
        style.flip = true;
        b.Emit(p, style, "blade");
    }
}

void AddPilot(Assembly& a, const Vec3& seat, uint8_t part, bool harness) {
    ModelBuilder& b = a.body;
    const EmitStyle cloth = Style(part, Finish::Cloth, Layout::Plain, 0.6f, 0.8f);
    b.Ellipsoid(seat + Vec3{0, 0.30f, 0.02f}, {0.205f, 0.30f, 0.145f}, {}, cloth, "pilot torso");
    b.Ellipsoid(seat + Vec3{0, 0.48f, 0.03f}, {0.245f, 0.10f, 0.115f}, {}, cloth, "pilot shoulders");
    const Vec3 head = seat + Vec3{0, 0.735f, -0.02f};
    b.Ellipsoid(head, {0.108f, 0.135f, 0.128f}, {}, Style(part, Finish::Leather, Layout::Plain, 0.9f), "pilot helmet");
    b.Ellipsoid(head + Vec3{0, -0.022f, -0.030f}, {0.082f, 0.095f, 0.108f}, {}, Style(part, Finish::Face, Layout::Plain, 0.8f), "pilot face");
    if (a.Medium()) {
        b.Box(head + Vec3{0, 0.030f, -0.118f}, {0.070f, 0.027f, 0.022f}, {}, Style(part, Finish::Glazing, Layout::Plain, 0.6f), "pilot goggles");
        b.Box(head + Vec3{0, 0.030f, 0.0f}, {0.112f, 0.016f, 0.130f}, {}, Style(part, Finish::Harness, Layout::Plain, 0.5f), "goggle strap");
        b.Ellipsoid(head + Vec3{0, -0.062f, -0.125f}, {0.045f, 0.042f, 0.045f}, {}, Style(part, Finish::Rubber, Layout::Plain, 0.5f), "pilot mask");
        for (const float side : {-1.0f, 1.0f}) {
            b.Tube({seat + Vec3{side * 0.21f, 0.46f, 0.02f}, seat + Vec3{side * 0.25f, 0.24f, -0.10f}, seat + Vec3{side * 0.05f, 0.16f, -0.33f}}, {0.062f, 0.056f, 0.040f}, b.Steps(10, 5), cloth, "pilot arm");
            b.Tube({seat + Vec3{side * 0.10f, 0.02f, -0.02f}, seat + Vec3{side * 0.12f, 0.06f, -0.42f}, seat + Vec3{side * 0.12f, -0.22f, -0.60f}}, {0.085f, 0.075f, 0.055f}, b.Steps(10, 5), cloth, "pilot leg");
            if (harness) b.Box(seat + Vec3{side * 0.085f, 0.37f, -0.118f}, {0.022f, 0.17f, 0.006f}, Quat::AxisAngle({1, 0, 0}, 0.22f), Style(part, Finish::Harness, Layout::Plain, 0.6f), "harness strap");
        }
    }
}

/// Seat, instrument panel, stick, gunsight and tub below a canopy opening.
void AddCockpit(Assembly& a, const Opening& opening, float sill, float floor, float panelZ, const Vec3& seat, uint8_t part, bool gunsight) {
    ModelBuilder& b = a.body;
    const float w = opening.halfWidth - 0.012f;
    const EmitStyle dark = Style(part, Finish::Cockpit, Layout::Plain, 0.5f, 0.55f);
    // Tub walls, open toward the canopy
    Grid tub(5, 2);
    const Vec2 profile[5] = {{w, sill}, {w, floor}, {0.0f, floor}, {-w, floor}, {-w, sill}};
    for (int r = 0; r < 5; ++r) {
        for (int c = 0; c < 2; ++c) {
            tub.At(r, c) = {profile[r].x, profile[r].y, c == 0 ? opening.z0 : opening.z1};
            tub.Panel(r, c) = {static_cast<float>(r) * 0.3f, static_cast<float>(c)};
        }
    }
    EmitStyle walls = dark;
    walls.flat = true;
    b.Emit(tub, walls, "cockpit tub");
    for (const bool front : {true, false}) {
        const float z = front ? opening.z0 : opening.z1;
        b.Cap({{w, sill + 0.05f, z}, {w, floor, z}, {-w, floor, z}, {-w, sill + 0.05f, z}}, {0, 0.5f * (sill + floor), z}, {0, 0, front ? 1.0f : -1.0f}, dark, "cockpit bulkhead");
    }
    b.Box({0, sill - 0.02f, panelZ}, {w * 0.96f, 0.145f, 0.012f}, {}, Style(part, Finish::Panel, Layout::Plain, 1.6f, 0.8f), "instrument panel");
    b.Box({0, sill + 0.135f, panelZ - 0.07f}, {w * 0.90f, 0.012f, 0.085f}, Quat::AxisAngle({1, 0, 0}, 0.08f), Style(part, Finish::Leather, Layout::Plain, 0.5f), "glare shield");
    b.Box(seat + Vec3{0, 0.26f, 0.205f}, {0.215f, 0.34f, 0.022f}, Quat::AxisAngle({1, 0, 0}, 0.12f), dark, "seat back");
    b.Box(seat + Vec3{0, -0.04f, -0.02f}, {0.215f, 0.035f, 0.20f}, {}, dark, "seat pan");
    b.Box(seat + Vec3{0, 0.72f, 0.235f}, {0.105f, 0.135f, 0.026f}, {}, Style(part, Finish::Leather, Layout::Plain, 0.5f), "head rest");
    b.Tube({seat + Vec3{0, -0.18f, -0.34f}, seat + Vec3{0, 0.14f, -0.34f}, seat + Vec3{0, 0.21f, -0.33f}}, {0.014f, 0.014f, 0.022f}, 7, Style(part, Finish::Barrel, Layout::Plain, 0.5f), "control stick");
    if (gunsight && a.Medium()) {
        b.Box({0, sill + 0.185f, panelZ + 0.01f}, {0.045f, 0.040f, 0.055f}, {}, Style(part, Finish::Barrel, Layout::Plain, 0.6f), "gunsight");
        a.glass.Box({0, sill + 0.285f, panelZ + 0.02f}, {0.050f, 0.058f, 0.002f}, Quat::AxisAngle({1, 0, 0}, -0.7f), Style(part, Finish::Glazing, Layout::Plain, 0.4f), "sight glass");
    }
}

void AddLights(Assembly& a, const Vec3& left, const Vec3& tail) {
    a.model.navigationLights = {left, Vec3{-left.x, left.y, left.z}, tail};
    if (!a.Medium()) return;
    a.body.Ellipsoid(left, {0.030f, 0.026f, 0.055f}, {}, Style(PartWingL, Finish::LightRed, Layout::Plain, 0.6f), "light red");
    a.body.Ellipsoid({-left.x, left.y, left.z}, {0.030f, 0.026f, 0.055f}, {}, Style(PartWingR, Finish::LightGreen, Layout::Plain, 0.6f), "light green");
    a.body.Ellipsoid(tail, {0.022f, 0.022f, 0.034f}, {}, Style(PartTail, Finish::LightWhite, Layout::Plain, 0.6f), "light white");
}

/// Short curved exhaust stubs with open dark ends.
void AddExhaust(Assembly& a, const Vec3& from, const Vec3& to, const Vec3& bend, float radius, uint8_t part) {
    const Vec3 middle = (from + to) * 0.5f + bend, direction = Normalize(to - middle);
    a.body.Tube({from, middle, to}, {radius * 0.95f, radius, radius * 1.04f}, a.body.Steps(10, 5), Style(part, Finish::Exhaust, Layout::Plain, 0.8f), "exhaust stack", false, false);
    a.body.Tube({to - direction * 0.004f, to - direction * (radius * 2.2f)}, {radius * 0.82f, radius * 0.80f}, a.body.Steps(10, 5), Style(part, Finish::Interior, Layout::Plain, 0.3f, 0.1f), "exhaust bore", true, false);
    a.model.exhausts.push_back(to);
}

void AddGuns(Assembly& a, const Foil& wing) {
    if (!a.Medium()) return;
    for (const Vec3d& gun : a.spec.guns) {
        const Vec3 muzzle(gun);
        const bool left = muzzle.x < 0;
        const float s = std::abs(muzzle.x), lead = wing.At(s).lead;
        const uint8_t part = left ? PartWingL : PartWingR;
        const int sides = a.body.Steps(12, 6);
        a.body.Tube({muzzle, {muzzle.x, muzzle.y, lead + 0.12f}}, {0.020f, 0.020f}, sides, Style(part, Finish::Barrel, Layout::Plain, 0.8f), "gun barrel", false, false);
        a.body.Tube({{muzzle.x, muzzle.y, muzzle.z + 0.002f}, {muzzle.x, muzzle.y, muzzle.z + 0.06f}}, {0.012f, 0.012f}, 8, Style(part, Finish::Interior, Layout::Plain, 0.4f, 0.1f), "gun bore", true, false);
        a.body.Tube({{muzzle.x, muzzle.y, muzzle.z + 0.09f}, {muzzle.x, muzzle.y, lead + 0.02f}, {muzzle.x, muzzle.y, lead + 0.16f}}, {0.032f, 0.038f, 0.052f}, sides, Style(part, Finish::Skin, Layout::Plain, 0.8f), "gun fairing", true, false);
    }
}

void AddRockets(Assembly& a, const Foil& wing) {
    ModelBuilder& b = a.body;
    for (size_t i = 0; i < a.spec.rocketRails.size(); ++i) {
        const Vec3 rail(a.spec.rocketRails[i]);
        const bool left = rail.x < 0;
        const uint8_t wingPart = left ? PartWingL : PartWingR, part = static_cast<uint8_t>(PartRocket0 + i);
        const float s = std::abs(rail.x);
        const Foil foil = left ? Mirror(wing) : wing;
        const FoilKey key = foil.At(s);
        const float skin = foil.Point(s, (rail.z - key.lead) / (key.trail - key.lead) + 0.2f, -1.0f).y;
        const float top = rail.y + 0.062f;
        // Rail with two streamlined posts
        b.Box({rail.x, top + 0.012f, rail.z + 0.05f}, {0.018f, 0.014f, 0.42f}, {}, Style(wingPart, Finish::Steel, Layout::Plain, 0.6f), "rocket rail");
        for (const float z : {rail.z - 0.02f, rail.z + 0.34f}) {
            const float height = std::max((skin + 0.03f - top) * 0.5f, 0.01f);
            b.Box({rail.x, top + height, z}, {0.012f, height, 0.045f}, {}, Style(wingPart, Finish::Steel, Layout::Plain, 0.5f), "rail post");
        }
        const int sides = b.Steps(14, 6);
        b.Tube({rail + Vec3{0, 0, -0.62f}, rail + Vec3{0, 0, -0.52f}, rail + Vec3{0, 0, -0.38f}, rail + Vec3{0, 0, -0.20f}, rail + Vec3{0, 0, -0.17f}}, {0.012f, 0.036f, 0.056f, 0.058f, 0.044f}, sides,
               Style(part, Finish::RocketHead, Layout::Plain, 0.9f), "rocket head", true, false);
        b.Tube({rail + Vec3{0, 0, -0.17f}, rail + Vec3{0, 0, 0.55f}, rail + Vec3{0, 0, 0.60f}}, {0.044f, 0.044f, 0.034f}, sides, Style(part, Finish::RocketBody, Layout::Plain, 0.9f), "rocket body", false, true);
        for (int fin = 0; fin < 4; ++fin) {
            const float angle = kPiF * (0.25f + 0.5f * static_cast<float>(fin));
            const Quat q = Quat::AxisAngle({0, 0, 1}, angle);
            b.Box(rail + q.Rotate({0.095f, 0, 0}) + Vec3{0, 0, 0.47f}, {0.055f, 0.003f, 0.085f}, q, Style(part, Finish::RocketBody, Layout::Plain, 0.6f), "rocket fin");
        }
    }
}

/// Scoop with a dark inlet and an outlet, drawn as a body with open ends.
void AddScoop(Assembly& a, const Body& shape, float inlet, uint8_t part, const std::string& name) {
    ModelBuilder& b = a.body;
    EmitBody(b, shape, shape.First(), shape.Last(), b.Steps(18, 5), b.Steps(32, 10), Style(part, Finish::Skin, Layout::Nacelle), name);
    const std::vector<Vec3> rim = shape.Outline(shape.First(), b.Steps(24, 8)), deep = shape.Outline(shape.First() + 0.02f, b.Steps(24, 8), 0.02f);
    std::vector<Vec3> back;
    Grid throat(3, static_cast<int>(rim.size()) + 1);
    for (int c = 0; c < throat.columns; ++c) {
        const size_t i = static_cast<size_t>(c) % rim.size();
        throat.At(0, c) = rim[i];
        throat.At(1, c) = deep[i];
        throat.At(2, c) = deep[i] + Vec3{0, 0, inlet};
        if (c + 1 < throat.columns) back.push_back(throat.At(2, c));
    }
    EmitStyle s = Style(part, Finish::Interior, Layout::Plain, 0.4f, 0.3f);
    s.closed = true;
    s.flip = false;
    b.Emit(throat, s, name + " throat");
    Vec3 center;
    for (const Vec3& p : back) center += p / static_cast<float>(back.size());
    b.Cap(back, center, {0, 0, -1}, Style(part, Finish::Engine, Layout::Plain, 0.5f, 0.35f), name + " core");
}

/// Round cowling with a colored lip ring, cooling fan opening and engine cylinders behind it.
void AddRadialCowling(Assembly& a, const Vec3& axis, float front, float back, float radius, float lipRadius, uint8_t part, bool gills, const std::string& name) {
    ModelBuilder& b = a.body;
    const int sides = b.Steps(56, 16);
    const auto ring = [&](const std::vector<Vec2>& profile, const EmitStyle& style, const std::string& chart) {
        Grid g(static_cast<int>(profile.size()), sides + 1);
        for (int r = 0; r < g.rows; ++r) {
            for (int c = 0; c <= sides; ++c) {
                const float angle = 2.0f * kPiF * static_cast<float>(c) / static_cast<float>(sides) - 0.5f * kPiF;
                const Vec2 p = profile[static_cast<size_t>(r)];
                g.At(r, c) = axis + Vec3{p.y * std::cos(angle), p.y * std::sin(angle), p.x - axis.z};
                g.Panel(r, c) = {p.x, angle * radius};
            }
        }
        EmitStyle s = style;
        s.closed = true;
        s.flip = true;
        b.Emit(g, s, chart);
    };
    std::vector<Vec2> lip;
    const int turns = b.Steps(12, 4);
    for (int i = 0; i <= turns; ++i) {
        const float t = kPiF * (0.12f + 0.88f * static_cast<float>(i) / static_cast<float>(turns));
        lip.push_back({front + 0.075f - 0.075f * std::sin(t), lipRadius - 0.042f * std::cos(t)});
    }
    lip.push_back({front + 0.15f, Lerp(lipRadius + 0.042f, radius, 0.55f)});
    lip.push_back({front + 0.26f, Lerp(lipRadius + 0.042f, radius, 0.86f)});
    ring(lip, Style(part, Finish::CowlRing, Layout::Cowling), name + " ring");
    std::vector<Vec2> shell{{front + 0.26f, Lerp(lipRadius + 0.042f, radius, 0.86f)}};
    const int rows = b.Steps(10, 3);
    for (int i = 1; i <= rows; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(rows);
        shell.push_back({Lerp(front + 0.26f, back, t), Lerp(Lerp(lipRadius + 0.042f, radius, 0.86f), radius, SmoothStep(0.0f, 0.45f, t)) * (1.0f - 0.035f * SmoothStep(0.55f, 1.0f, t))});
    }
    ring(shell, Style(part, Finish::Skin, Layout::Cowling), name + " shell");
    ring({{back, radius * 0.965f}, {back - 0.02f, radius * 0.94f}, {back - 0.30f, radius * 0.93f}}, Style(part, Finish::Interior, Layout::Plain, 0.4f, 0.25f), name + " rear lip");
    // Inner duct, crank case and cylinders
    ring({{front + 0.55f, lipRadius - 0.02f}, {front + 0.06f, lipRadius - 0.044f}}, Style(part, Finish::Interior, Layout::Plain, 0.4f, 0.4f), name + " duct");
    std::vector<Vec3> plate;
    for (int i = 0; i < 24; ++i) plate.push_back(axis + Vec3{(lipRadius - 0.01f) * std::cos(2.0f * kPiF * static_cast<float>(i) / 24.0f), (lipRadius - 0.01f) * std::sin(2.0f * kPiF * static_cast<float>(i) / 24.0f), front + 0.54f - axis.z});
    b.Cap(plate, {axis.x, axis.y, front + 0.54f}, {0, 0, -1}, Style(part, Finish::Engine, Layout::Plain, 0.6f, 0.3f), name + " firewall");
    b.Ellipsoid({axis.x, axis.y, front + 0.42f}, {0.17f, 0.17f, 0.26f}, {}, Style(part, Finish::Engine, Layout::Plain, 0.6f, 0.6f), "crank case");
    if (a.Medium()) {
        for (int i = 0; i < 9; ++i) {
            const float angle = 2.0f * kPiF * static_cast<float>(i) / 9.0f + 0.5f * kPiF;
            const Vec3 d{std::cos(angle), std::sin(angle), 0};
            const Vec3 base{axis.x, axis.y, front + 0.34f};
            std::vector<Vec3> path;
            std::vector<float> radii;
            const int fins = a.Fine() ? 6 : 1;
            for (int k = 0; k < fins; ++k) {
                const float r0 = Lerp(0.16f, lipRadius - 0.05f, static_cast<float>(k) / static_cast<float>(fins)), r1 = Lerp(0.16f, lipRadius - 0.05f, (static_cast<float>(k) + 0.55f) / static_cast<float>(fins));
                path.insert(path.end(), {base + d * r0, base + d * r1, base + d * (r1 + 0.002f)});
                radii.insert(radii.end(), {0.070f, 0.070f, 0.056f});
            }
            b.Tube(path, radii, b.Steps(12, 6), Style(part, Finish::Engine, Layout::Plain, 0.5f, 0.55f), "cylinder");
        }
    }
    if (gills && a.Medium()) {
        for (int i = 0; i < 22; ++i) {
            const float angle = Lerp(-0.20f * kPiF, 1.20f * kPiF, (static_cast<float>(i) + 0.5f) / 22.0f);
            const Quat q = Quat::AxisAngle({0, 0, 1}, angle - 0.5f * kPiF) * Quat::AxisAngle({1, 0, 0}, 0.17f);
            const Vec3 at = axis + Vec3{(radius * 0.985f) * std::cos(angle), (radius * 0.985f) * std::sin(angle), back + 0.075f - axis.z};
            b.Box(at, {0.052f, 0.004f, 0.082f}, q, Style(part, Finish::Skin, Layout::Plain, 0.8f), "cowl gill");
        }
    }
}

void AddFuselageBreaks(Assembly& a, const Body& body, float tailBreak, float noseBreak) {
    if (!a.Medium()) return;
    const auto stringers = [&](float z) {
        std::vector<Vec3> out;
        for (int i = 0; i < 7; ++i) out.push_back(body.Point(z, 2.0f * kPiF * (static_cast<float>(i) + 0.3f) / 7.0f, 0.03f));
        return out;
    };
    const std::vector<Vec3> tail = body.Outline(tailBreak, 28), nose = body.Outline(noseBreak, 28);
    EmitBreak(a.body, tail, {0, 0, 1}, PartStubTail, 0.9f, 31, stringers(tailBreak));
    EmitBreak(a.body, tail, {0, 0, -1}, PartTornTail, 0.9f, 32, stringers(tailBreak));
    EmitBreak(a.body, nose, {0, 0, -1}, PartStubNose, 0.9f, 33, stringers(noseBreak));
    EmitBreak(a.body, nose, {0, 0, 1}, PartTornNose, 0.9f, 34, stringers(noseBreak));
}

// ---------------------------------------------------------------------------------------------------------------------

void BuildKestrel(Assembly& a) {
    ModelBuilder& b = a.body;
    const Body body({{-1.10f, 0.05f, 0.500f, 0.500f, 0.520f, 2.05f}, {-0.70f, 0.05f, 0.505f, 0.525f, 0.590f, 2.10f}, {-0.20f, 0.05f, 0.500f, 0.545f, 0.640f, 2.20f}, {0.45f, 0.06f, 0.480f, 0.545f, 0.660f, 2.25f},
                     {1.20f, 0.08f, 0.440f, 0.535f, 0.640f, 2.20f}, {2.00f, 0.12f, 0.385f, 0.490f, 0.575f, 2.15f}, {3.00f, 0.19f, 0.300f, 0.405f, 0.460f, 2.10f}, {4.00f, 0.26f, 0.215f, 0.320f, 0.330f, 2.05f},
                     {5.00f, 0.32f, 0.130f, 0.235f, 0.205f, 2.00f}, {5.62f, 0.35f, 0.072f, 0.150f, 0.120f, 2.00f}, {6.02f, 0.37f, 0.022f, 0.050f, 0.045f, 2.00f}});
    const Opening opening{-0.36f, 1.12f, 0.300f};
    constexpr float kTailBreak = 3.42f, kNoseBreak = -1.08f;
    EmitBody(b, body, kNoseBreak, kTailBreak, b.Steps(40, 9), b.Steps(60, 16), Style(PartBody, Finish::Skin, Layout::Fuselage), "fuselage", &opening);
    EmitBody(b, body, kTailBreak, 6.02f, b.Steps(20, 5), b.Steps(60, 16), Style(PartTail, Finish::Skin, Layout::Fuselage), "fuselage aft");
    b.Cap(body.Outline(kNoseBreak, 24), {0, 0.05f, kNoseBreak}, {0, 0, -1}, Style(PartBody, Finish::Interior, Layout::Plain, 0.4f, 0.35f), "firewall");
    AddFuselageBreaks(a, body, kTailBreak, kNoseBreak);

    AddRadialCowling(a, {0, 0.05f, 0}, -2.42f, -1.10f, 0.555f, 0.425f, PartNose, true, "cowling");
    AddPropeller(a, 0, 0.292f, 0.62f, 1.9f);
    for (const float side : {-1.0f, 1.0f}) {
        for (int i = 0; i < 4; ++i) {
            const float y = 0.20f - 0.135f * static_cast<float>(i);
            const float x = body.At(-0.9f).width * std::sqrt(std::max(1.0f - Square((y - 0.05f) / 0.53f), 0.0f));
            AddExhaust(a, {side * (x - 0.03f), y, -1.16f}, {side * (x + 0.075f), y - 0.02f, -0.74f}, {side * 0.030f, 0, 0}, 0.038f, PartNose);
        }
    }
    // Carburetor intake below the cowling and the oil cooler under the belly
    AddScoop(a, Body({{-2.05f, -0.50f, 0.105f, 0.06f, 0.075f, 2.6f}, {-1.75f, -0.50f, 0.125f, 0.08f, 0.090f, 2.6f}, {-1.15f, -0.47f, 0.115f, 0.08f, 0.090f, 2.6f}, {-0.70f, -0.45f, 0.06f, 0.05f, 0.050f, 2.4f}}), 0.25f, PartNose, "intake");
    AddScoop(a, Body({{0.98f, -0.64f, 0.190f, 0.10f, 0.130f, 2.8f}, {1.35f, -0.62f, 0.215f, 0.12f, 0.160f, 2.8f}, {1.95f, -0.53f, 0.190f, 0.12f, 0.150f, 2.6f}, {2.55f, -0.38f, 0.115f, 0.08f, 0.090f, 2.4f}}), 0.30f, PartBody, "oil cooler");

    WingLayout wing;
    wing.right.root = {0, -0.42f, 0};
    wing.right.keys = {{0.0f, -1.06f, 1.50f, 0.0f, 0.145f, 0.016f}, {0.55f, -1.02f, 1.50f, 0.0f, 0.145f, 0.018f}, {5.70f, -0.605f, 0.705f, 0.495f, 0.102f, 0.020f}};
    wing.right.tipBegin = 4.95f;
    wing.right.tipEnd = 5.70f;
    wing.right.tipPower = 2.0f;
    wing.breakAt = 1.06f;
    wing.flap = {1.12f, 3.12f, 0.765f, 0};
    wing.aileron = {3.18f, 5.10f, 0.765f, 0};
    const SkinHole wheelWell{0.16f, 1.06f, 0.145f, 0.475f}, legWell{1.06f, 1.98f, 0.145f, 0.262f};
    wing.innerHoles = {wheelWell};
    wing.outerHoles = {legWell};
    AddWings(a, wing);
    for (const bool left : {true, false}) EmitFillet(b, left ? Mirror(wing.right) : wing.right, body, 0.30f, 0.20f, Style(PartBody, Finish::Skin, Layout::Nacelle), left ? "fillet L" : "fillet R");
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.0f : 1.0f;
        AddMainGear(a, wing, i, {side * 1.88f, -0.40f, -0.50f}, {side * 0.62f, -0.405f, -0.27f}, legWell, &wheelWell);
    }
    AddTailWheel(a, body, 0.22f);
    AddGuns(a, wing.right);
    AddRockets(a, wing.right);

    Foil stabilizer;
    stabilizer.root = {0, 0.42f, 0};
    stabilizer.keys = {{0.06f, 4.62f, 5.98f, 0.0f, 0.10f, 0.0f}, {2.00f, 4.98f, 5.84f, 0.02f, 0.085f, 0.0f}};
    stabilizer.tipBegin = 1.55f;
    stabilizer.tipEnd = 2.00f;
    Foil fin;
    fin.root = {0, 0.42f, 0};
    fin.span = {0, 1, 0};
    fin.thick = {1, 0, 0};
    fin.keys = {{0.0f, 3.90f, 6.10f, 0.0f, 0.070f, 0.0f}, {0.26f, 4.48f, 6.15f, 0.0f, 0.085f, 0.0f}, {1.46f, 5.10f, 6.02f, 0.0f, 0.080f, 0.0f}};
    fin.tipBegin = 1.02f;
    fin.tipEnd = 1.46f;
    AddTail(a, stabilizer, {0.12f, 1.80f, 0.655f, PartElevator}, fin, {0.10f, 1.20f, 0.66f, PartRudderL});

    // Bubble canopy with a framed windshield
    Canopy canopy;
    canopy.body = &body;
    canopy.keys = {{-0.62f, 0.215f, 0.575f}, {-0.45f, 0.262f, 0.735f}, {-0.05f, 0.318f, 1.000f}, {0.32f, 0.335f, 1.078f}, {0.75f, 0.318f, 1.035f}, {1.20f, 0.240f, 0.860f}, {1.62f, 0.070f, 0.600f}};
    canopy.power = 2.25f;
    EmitGlass(a.glass, canopy, b.Steps(30, 8), b.Steps(28, 8), Style(PartCanopy, Finish::Glazing, Layout::Plain, 0.8f), "canopy glass");
    EmitFrame(b, canopy, -0.075f, -0.025f, 0.0f, 1.0f, PartCanopy);
    EmitFrame(b, canopy, -0.62f, -0.565f, 0.0f, 1.0f, PartBody);
    for (const float x : {0.30f, 0.70f}) EmitPost(b, canopy, -0.60f, -0.05f, x, 0.040f, PartBody);
    for (const float x : {0.022f, 0.978f}) EmitPost(b, canopy, -0.60f, 1.60f, x, 0.045f, PartCanopy);
    EmitPost(b, canopy, 0.55f, 1.60f, 0.5f, 0.030f, PartCanopy);
    AddCockpit(a, opening, 0.56f, -0.12f, -0.235f, {0, 0.115f, 0.46f}, PartBody, true);
    AddPilot(a, {0, 0.115f, 0.46f}, PartBody, true);

    if (a.Medium()) {
        // Antenna mast with wire, pitot tube
        const float deck = body.Top(1.95f, 0.0f);
        b.Tube({{0, deck - 0.03f, 1.93f}, {0, deck + 0.42f, 2.05f}}, {0.026f, 0.011f}, 8, Style(PartBody, Finish::Skin, Layout::Plain, 0.6f), "antenna mast");
        b.Tube({{0, deck + 0.41f, 2.05f}, {0, 1.835f, 5.42f}}, {0.0045f, 0.0045f}, 4, Style(PartBody, Finish::Barrel, Layout::Plain, 0.2f), "antenna wire");
        const Foil left = Mirror(wing.right);
        const Vec3 tip = left.Point(4.72f, 0.05f, -0.5f);
        b.Tube({tip, tip + Vec3{0, -0.03f, -0.22f}, tip + Vec3{0, -0.03f, -0.56f}}, {0.017f, 0.014f, 0.009f}, 7, Style(PartWingL, Finish::Steel, Layout::Plain, 0.5f), "pitot tube");
    }
    AddLights(a, {-5.60f, 0.065f, -0.12f}, {0, 0.37f, 6.03f});
}

void BuildViper(Assembly& a) {
    ModelBuilder& b = a.body;
    // Slim liquid-cooled nose, square shoulders and a raised spine behind the cockpit
    const Body body({{-2.34f, 0.02f, 0.300f, 0.300f, 0.330f, 2.10f}, {-2.00f, 0.02f, 0.350f, 0.355f, 0.440f, 2.40f}, {-1.40f, 0.02f, 0.400f, 0.415f, 0.560f, 2.70f}, {-0.80f, 0.02f, 0.420f, 0.480f, 0.610f, 2.80f},
                     {-0.20f, 0.03f, 0.425f, 0.545f, 0.620f, 2.80f}, {0.50f, 0.04f, 0.415f, 0.575f, 0.610f, 2.70f}, {1.30f, 0.06f, 0.370f, 0.790f, 0.560f, 2.30f}, {2.20f, 0.10f, 0.305f, 0.620f, 0.460f, 2.30f},
                     {3.20f, 0.15f, 0.225f, 0.455f, 0.340f, 2.30f}, {4.20f, 0.20f, 0.150f, 0.330f, 0.230f, 2.20f}, {5.10f, 0.25f, 0.078f, 0.200f, 0.130f, 2.10f}, {5.62f, 0.27f, 0.022f, 0.060f, 0.050f, 2.00f}});
    const Opening opening{-0.18f, 1.02f, 0.285f};
    constexpr float kTailBreak = 3.10f, kNoseBreak = -0.96f;
    EmitBody(b, body, -2.34f, kNoseBreak, b.Steps(18, 5), b.Steps(56, 16), Style(PartNose, Finish::Skin, Layout::Fuselage), "cowling");
    EmitBody(b, body, kNoseBreak, kTailBreak, b.Steps(38, 9), b.Steps(56, 16), Style(PartBody, Finish::Skin, Layout::Fuselage), "fuselage", &opening);
    EmitBody(b, body, kTailBreak, 5.62f, b.Steps(20, 5), b.Steps(56, 16), Style(PartTail, Finish::Skin, Layout::Fuselage), "fuselage aft");
    b.Cap(body.Outline(-2.34f, 24), {0, 0.02f, -2.34f}, {0, 0, -1}, Style(PartNose, Finish::Interior, Layout::Plain, 0.4f, 0.3f), "nose plate");
    AddFuselageBreaks(a, body, kTailBreak, kNoseBreak);
    AddPropeller(a, 0, 0.298f, 0.86f, 1.55f);
    for (const float side : {-1.0f, 1.0f}) {
        for (int i = 0; i < 6; ++i) {
            const float z = -1.98f + 0.165f * static_cast<float>(i);
            const float x = body.At(z).width * 0.965f;
            AddExhaust(a, {side * (x - 0.02f), 0.225f, z}, {side * (x + 0.085f), 0.235f, z + 0.125f}, {side * 0.030f, 0.004f, -0.02f}, 0.030f, PartNose);
        }
    }
    AddScoop(a, Body({{-2.10f, -0.42f, 0.205f, 0.10f, 0.165f, 2.6f}, {-1.70f, -0.45f, 0.255f, 0.12f, 0.215f, 2.8f}, {-1.05f, -0.50f, 0.250f, 0.12f, 0.190f, 2.7f}, {-0.45f, -0.52f, 0.150f, 0.08f, 0.095f, 2.4f}}), 0.30f, PartNose, "chin radiator");

    WingLayout wing;
    wing.right.root = {0, -0.36f, 0};
    wing.right.keys = {{0.0f, -1.00f, 1.44f, 0.0f, 0.145f, 0.016f}, {0.52f, -0.98f, 1.44f, 0.0f, 0.145f, 0.018f}, {5.30f, -0.575f, 0.835f, 0.415f, 0.105f, 0.020f}};
    // Clipped tips: the edges round off only over the last few centimeters.
    wing.right.tipBegin = 5.10f;
    wing.right.tipEnd = 5.30f;
    wing.right.tipPower = 4.5f;
    wing.breakAt = 1.06f;
    wing.flap = {1.12f, 2.96f, 0.765f, 0};
    wing.aileron = {3.02f, 5.00f, 0.765f, 0};
    const SkinHole wheelWell{0.16f, 1.06f, 0.145f, 0.475f}, legWell{1.06f, 1.98f, 0.145f, 0.262f};
    wing.innerHoles = {wheelWell};
    wing.outerHoles = {legWell};
    AddWings(a, wing);
    for (const bool left : {true, false}) EmitFillet(b, left ? Mirror(wing.right) : wing.right, body, 0.24f, 0.15f, Style(PartBody, Finish::Skin, Layout::Nacelle), left ? "fillet L" : "fillet R");
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.0f : 1.0f;
        AddMainGear(a, wing, i, {side * 1.88f, -0.34f, -0.50f}, {side * 0.62f, -0.345f, -0.25f}, legWell, &wheelWell);
        // Flat radiators below the inner wing
        const Vec3 skin = wing.right.Point(2.45f, 0.45f, -1.0f);
        const float x = side * 2.45f, y = skin.y - 0.035f;
        Body radiator({{-0.02f, y, 0.300f, 0.06f, 0.115f, 4.0f}, {0.35f, y, 0.320f, 0.07f, 0.135f, 4.0f}, {0.85f, y + 0.03f, 0.285f, 0.06f, 0.095f, 3.6f}, {1.02f, y + 0.05f, 0.24f, 0.04f, 0.050f, 3.2f}}, x);
        AddScoop(a, radiator, 0.22f, i == 0 ? PartWingL : PartWingR, "radiator");
    }
    AddTailWheel(a, body, 0.14f);
    AddGuns(a, wing.right);

    Foil stabilizer;
    stabilizer.root = {0, 0.36f, 0};
    stabilizer.keys = {{0.05f, 4.40f, 5.70f, 0.0f, 0.10f, 0.0f}, {1.90f, 4.72f, 5.56f, 0.02f, 0.085f, 0.0f}};
    stabilizer.tipBegin = 1.78f;
    stabilizer.tipEnd = 1.90f;
    stabilizer.tipPower = 4.0f;
    Foil fin;
    fin.root = {0, 0.36f, 0};
    fin.span = {0, 1, 0};
    fin.thick = {1, 0, 0};
    fin.keys = {{0.0f, 3.95f, 5.74f, 0.0f, 0.075f, 0.0f}, {0.22f, 4.30f, 5.78f, 0.0f, 0.085f, 0.0f}, {1.70f, 4.98f, 5.80f, 0.0f, 0.080f, 0.0f}};
    fin.tipBegin = 1.55f;
    fin.tipEnd = 1.70f;
    fin.tipPower = 3.5f;
    AddTail(a, stabilizer, {0.12f, 1.76f, 0.665f, PartElevator}, fin, {0.10f, 1.52f, 0.665f, PartRudderL});

    // Flat glazed canopy with heavy angular framing
    Canopy canopy;
    canopy.body = &body;
    canopy.keys = {{-0.46f, 0.245f, 0.560f}, {-0.08f, 0.285f, 0.915f}, {0.02f, 0.290f, 0.955f}, {0.52f, 0.292f, 0.965f}, {1.02f, 0.265f, 0.925f}, {1.30f, 0.205f, 0.850f}};
    canopy.power = 3.2f;
    canopy.facets = 5;
    canopy.bulge = 0.0f;
    EmitGlass(a.glass, canopy, b.Steps(12, 6), 5, Style(PartCanopy, Finish::Glazing, Layout::Plain, 0.8f), "canopy glass");
    for (const auto& [z0, z1] : {std::pair{-0.46f, -0.40f}, std::pair{-0.075f, -0.015f}, std::pair{0.34f, 0.375f}, std::pair{0.68f, 0.715f}, std::pair{1.00f, 1.055f}}) EmitFrame(b, canopy, z0, z1, 0.0f, 1.0f, PartCanopy);
    for (const float x : {0.02f, 0.21f, 0.40f, 0.60f, 0.79f, 0.98f}) EmitPost(b, canopy, -0.45f, x > 0.1f && x < 0.9f ? 1.05f : 1.29f, x, 0.036f, PartCanopy);
    AddCockpit(a, opening, 0.55f, -0.12f, -0.09f, {0, 0.055f, 0.56f}, PartBody, true);
    AddPilot(a, {0, 0.055f, 0.56f}, PartBody, true);
    if (a.Medium()) {
        b.Tube({{0, body.Top(1.75f, 0) - 0.03f, 1.72f}, {0, body.Top(1.75f, 0) + 0.34f, 1.84f}}, {0.024f, 0.010f}, 8, Style(PartBody, Finish::Skin, Layout::Plain, 0.6f), "antenna mast");
        b.Tube({{0, body.Top(1.75f, 0) + 0.33f, 1.84f}, {0, 2.00f, 5.22f}}, {0.0045f, 0.0045f}, 4, Style(PartBody, Finish::Barrel, Layout::Plain, 0.2f), "antenna wire");
        const Vec3 tip = Mirror(wing.right).Point(4.60f, 0.05f, -0.5f);
        b.Tube({tip, tip + Vec3{0, -0.03f, -0.20f}, tip + Vec3{0, -0.03f, -0.50f}}, {0.017f, 0.014f, 0.009f}, 7, Style(PartWingL, Finish::Steel, Layout::Plain, 0.5f), "pitot tube");
    }
    AddLights(a, {-5.28f, 0.045f, -0.18f}, {0, 0.27f, 5.64f});
}

void BuildManta(Assembly& a) {
    ModelBuilder& b = a.body;
    const Body body({{-4.72f, 0.02f, 0.060f, 0.070f, 0.070f, 2.0f}, {-4.55f, 0.02f, 0.260f, 0.300f, 0.300f, 2.0f}, {-4.20f, 0.04f, 0.430f, 0.480f, 0.500f, 2.1f}, {-3.50f, 0.08f, 0.570f, 0.600f, 0.660f, 2.2f},
                     {-2.60f, 0.12f, 0.660f, 0.720f, 0.800f, 2.3f}, {-1.40f, 0.15f, 0.700f, 0.800f, 0.870f, 2.4f}, {0.20f, 0.17f, 0.690f, 0.800f, 0.860f, 2.4f}, {1.80f, 0.21f, 0.620f, 0.730f, 0.770f, 2.3f},
                     {3.60f, 0.29f, 0.500f, 0.590f, 0.620f, 2.2f}, {5.40f, 0.40f, 0.370f, 0.440f, 0.460f, 2.2f}, {7.20f, 0.52f, 0.235f, 0.290f, 0.300f, 2.1f}, {8.60f, 0.62f, 0.105f, 0.140f, 0.140f, 2.0f}, {9.08f, 0.66f, 0.030f, 0.045f, 0.045f, 2.0f}});
    constexpr float kTailBreak = 5.45f, kNoseBreak = -2.35f, kGlassEnd = -3.62f;
    const Opening opening{-2.18f, -0.62f, 0.430f};
    EmitBody(b, body, kGlassEnd, kNoseBreak, b.Steps(10, 3), b.Steps(56, 16), Style(PartNose, Finish::Skin, Layout::Fuselage), "fuselage nose");
    EmitBody(b, body, kNoseBreak, kTailBreak, b.Steps(44, 10), b.Steps(56, 16), Style(PartBody, Finish::Skin, Layout::Fuselage), "fuselage", &opening);
    EmitBody(b, body, kTailBreak, 9.08f, b.Steps(20, 5), b.Steps(56, 16), Style(PartTail, Finish::Skin, Layout::Fuselage), "fuselage aft");
    AddFuselageBreaks(a, body, kTailBreak, kNoseBreak);

    // Glazed nose: transparent dome over a visible compartment, held by rings and longitudinal bars
    {
        const int rows = b.Steps(14, 5), columns = b.Steps(36, 12);
        Grid dome(rows + 1, columns + 1);
        for (int r = 0; r <= rows; ++r) {
            const float z = Lerp(-4.72f, kGlassEnd, std::pow(static_cast<float>(r) / static_cast<float>(rows), 1.5f));
            for (int c = 0; c <= columns; ++c) dome.At(r, c) = r == 0 ? Vec3{0, 0.02f, -4.725f} : body.Point(z, 2.0f * kPiF * static_cast<float>(c) / static_cast<float>(columns));
        }
        EmitStyle s = Style(PartNose, Finish::Glazing, Layout::Plain, 0.8f);
        s.closed = true;
        s.flip = true;
        a.glass.Emit(dome, s, "nose glass");
        const auto bar = [&](float z0, float z1, float a0, float a1) {
            const int n = std::max(b.Steps(static_cast<int>((z1 - z0) / 0.10f) + 1, 1), 1), m = std::max(b.Steps(static_cast<int>((a1 - a0) * 6.0f) + 1, 1), 1);
            for (const bool inside : {false, true}) {
                Grid g(n + 1, m + 1);
                for (int r = 0; r <= n; ++r) for (int c = 0; c <= m; ++c) g.At(r, c) = body.Point(Lerp(z0, z1, static_cast<float>(r) / static_cast<float>(n)), Lerp(a0, a1, static_cast<float>(c) / static_cast<float>(m)), inside ? 0.014f : -0.010f);
                EmitStyle f = Style(PartNose, Finish::Frame, Layout::Plain, 0.7f);
                f.flip = !inside;
                b.Emit(g, f, "nose frame");
            }
        };
        for (const float z : {-4.48f, -4.10f, -3.69f}) bar(z, z + 0.055f, 0.0f, 2.0f * kPiF);
        for (int i = 0; i < 8; ++i) {
            const float angle = kPiF * (0.125f + 0.25f * static_cast<float>(i));
            bar(-4.60f, kGlassEnd, angle - 0.055f, angle + 0.055f);
        }
        b.Cap(body.Outline(kGlassEnd + 0.03f, 28, 0.02f), {0, 0.07f, kGlassEnd + 0.03f}, {0, 0, -1}, Style(PartNose, Finish::Cockpit, Layout::Plain, 0.5f, 0.5f), "nose bulkhead");
        b.Box({0, -0.28f, -3.95f}, {0.30f, 0.02f, 0.36f}, {}, Style(PartNose, Finish::Cockpit, Layout::Plain, 0.5f, 0.6f), "nose floor");
        if (a.Medium()) {
            b.Tube({{0, -0.26f, -4.20f}, {0, 0.02f, -4.28f}, {0, 0.06f, -4.36f}}, {0.055f, 0.050f, 0.035f}, 10, Style(PartNose, Finish::Barrel, Layout::Plain, 0.6f), "aiming device");
            b.Box({0, -0.16f, -3.78f}, {0.17f, 0.10f, 0.10f}, {}, Style(PartNose, Finish::Leather, Layout::Plain, 0.4f), "nose seat");
        }
    }

    WingLayout wing;
    wing.right.root = {0, -0.12f, 0};
    wing.right.keys = {{0.0f, -1.42f, 1.92f, 0.0f, 0.155f, 0.018f}, {0.70f, -1.38f, 1.90f, 0.0f, 0.155f, 0.018f}, {2.95f, -1.22f, 1.68f, 0.14f, 0.150f, 0.018f}, {9.30f, -0.72f, 0.92f, 0.565f, 0.110f, 0.020f}};
    wing.right.tipBegin = 8.10f;
    wing.right.tipEnd = 9.30f;
    wing.breakAt = 3.78f;
    wing.flap = {3.86f, 5.60f, 0.755f, 0};
    wing.aileron = {5.68f, 8.40f, 0.755f, 0};
    AddWings(a, wing);
    for (const bool left : {true, false}) EmitFillet(b, left ? Mirror(wing.right) : wing.right, body, 0.30f, 0.18f, Style(PartBody, Finish::Skin, Layout::Nacelle), left ? "fillet L" : "fillet R");

    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? -1.0f : 1.0f, x = side * 2.95f;
        const uint8_t engine = static_cast<uint8_t>(PartEngineL + i);
        const std::string suffix = i == 0 ? " L" : " R";
        const Body nacelle({{-1.60f, 0.00f, 0.540f, 0.540f, 0.560f, 2.1f}, {-0.90f, -0.02f, 0.545f, 0.500f, 0.610f, 2.2f}, {0.10f, -0.06f, 0.510f, 0.400f, 0.610f, 2.2f}, {1.10f, -0.04f, 0.390f, 0.260f, 0.460f, 2.1f}, {2.20f, 0.03f, 0.130f, 0.090f, 0.150f, 2.0f}, {2.42f, 0.04f, 0.030f, 0.025f, 0.035f, 2.0f}}, x);
        constexpr float kEngineBreak = -1.12f;
        EmitBody(b, nacelle, -1.60f, kEngineBreak, b.Steps(5, 2), b.Steps(48, 14), Style(engine, Finish::Skin, Layout::Nacelle), "engine rear" + suffix);
        EmitBody(b, nacelle, kEngineBreak, 2.42f, b.Steps(24, 6), b.Steps(48, 14), Style(PartBody, Finish::Skin, Layout::Nacelle), "nacelle" + suffix);
        AddRadialCowling(a, {x, 0.0f, 0}, -2.86f, -1.62f, 0.580f, 0.440f, engine, true, "cowling" + suffix);
        AddPropeller(a, i, 0.235f, 0.50f, 2.0f);
        for (const float out : {-1.0f, 1.0f}) {
            for (int k = 0; k < 3; ++k) {
                const float y = 0.02f - 0.13f * static_cast<float>(k);
                AddExhaust(a, {x + out * 0.50f, y, -1.66f}, {x + out * 0.625f, y - 0.02f, -1.26f}, {out * 0.030f, 0, 0}, 0.042f, engine);
            }
        }
        AddScoop(a, Body({{-2.35f, -0.56f, 0.130f, 0.07f, 0.100f, 2.6f}, {-1.95f, -0.56f, 0.155f, 0.09f, 0.120f, 2.6f}, {-1.35f, -0.53f, 0.140f, 0.08f, 0.110f, 2.6f}, {-1.16f, -0.52f, 0.100f, 0.06f, 0.080f, 2.4f}}, x), 0.25f, engine, "engine intake");
        if (a.Medium()) {
            const std::vector<Vec3> outline = nacelle.Outline(kEngineBreak, 26);
            std::vector<Vec3> mounts;
            for (int k = 0; k < 6; ++k) mounts.push_back(nacelle.Point(kEngineBreak, 2.0f * kPiF * (static_cast<float>(k) + 0.5f) / 6.0f, 0.08f));
            EmitBreak(b, outline, {0, 0, -1}, static_cast<uint8_t>(PartStubEngineL + i), 1.0f, 41u + static_cast<uint32_t>(i), mounts);
        }
        // Gear leg folds back into the nacelle behind two doors.
        ModelBuilder& m = b;
        const uint8_t strut = static_cast<uint8_t>(PartStrutL + i), oleo = static_cast<uint8_t>(PartOleoL + i);
        const Vec3 axle(a.spec.wheels[static_cast<size_t>(i)].axle), pivot{x, -0.28f, -1.02f};
        const float radius = static_cast<float>(a.spec.wheels[static_cast<size_t>(i)].radius);
        const Vec3 knee = Lerp(pivot, axle, 0.5f), direction = Normalize(axle - pivot);
        for (const float fork : {-1.0f, 1.0f}) {
            const Vec3 offset{fork * radius * 0.42f, 0, 0};
            m.Tube({pivot + offset, knee + offset}, {0.052f, 0.052f}, m.Steps(12, 5), Style(strut, Finish::Steel, Layout::Plain, 0.6f), "gear cylinder");
            m.Tube({knee + offset - direction * 0.10f, axle + offset}, {0.038f, 0.038f}, m.Steps(10, 5), Style(oleo, Finish::Chrome, Layout::Plain, 0.6f), "gear piston");
        }
        m.Tube({pivot - Vec3{radius * 0.6f, 0, 0}, pivot + Vec3{radius * 0.6f, 0, 0}}, {0.05f, 0.05f}, m.Steps(10, 5), Style(strut, Finish::Steel, Layout::Plain, 0.6f), "gear trunnion");
        AddWheel(a, axle, radius, radius * 0.55f, static_cast<uint8_t>(PartWheelL + i), i == 0 ? "wheel L" : "wheel R");
        AircraftModel::GearLeg& gear = a.model.gear[static_cast<size_t>(i)];
        gear.pivot = pivot;
        gear.axis = {1, 0, 0};
        const Vec3 from = Normalize(axle - pivot), to = Normalize(Vec3{0, -0.10f, 1.0f});
        gear.axis = Normalize(Cross(from, to));
        gear.angle = std::acos(Clamp(Dot(from, to), -1.0f, 1.0f));
        gear.slide = -direction;
        gear.wheel = axle;
        gear.radius = radius;
    }
    AddTailWheel(a, body, 0.30f);

    // Twin tail with fins on the tips of the stabilizer
    Foil stabilizer;
    stabilizer.root = {0, 0.72f, 0};
    stabilizer.keys = {{0.08f, 7.02f, 8.88f, 0.0f, 0.105f, 0.0f}, {3.10f, 7.28f, 8.74f, 0.0f, 0.095f, 0.0f}};
    stabilizer.tipBegin = 3.05f;
    stabilizer.tipEnd = 3.10f;
    stabilizer.tipPower = 4.0f;
    for (const bool left : {true, false}) {
        const Foil foil = left ? Mirror(stabilizer) : stabilizer;
        const std::string side = left ? " L" : " R";
        const EmitStyle skin = Style(PartTail, Finish::Skin, Layout::Tail);
        EmitFoil(b, foil, 0.08f, 3.10f, skin, "stabilizer" + side, {{0.16f, 2.86f, 0.70f, PartElevator}}, {}, false);
        a.model.hinges[PartElevator] = EmitControl(b, foil, {0.16f, 2.86f, 0.70f, PartElevator}, skin, "elevator" + side);
        Foil fin;
        fin.root = {left ? -3.05f : 3.05f, 0.14f, 0};
        fin.span = {0, 1, 0};
        fin.thick = {1, 0, 0};
        fin.keys = {{0.0f, 7.50f, 8.62f, 0.0f, 0.085f, 0.0f}, {0.60f, 7.18f, 9.05f, 0.0f, 0.090f, 0.0f}, {1.05f, 7.24f, 9.08f, 0.0f, 0.090f, 0.0f}, {1.98f, 7.62f, 8.98f, 0.0f, 0.080f, 0.0f}};
        fin.tipBegin = 1.45f;
        fin.tipEnd = 1.98f;
        const uint8_t rudder = left ? PartRudderL : PartRudderR;
        const EmitStyle finSkin = Style(PartTail, Finish::Skin, Layout::Fin);
        EmitFoil(b, fin, 0.0f, 1.98f, finSkin, "fin" + side, {{0.12f, 1.66f, 0.68f, rudder}}, {}, false);
        a.model.hinges[rudder] = EmitControl(b, fin, {0.12f, 1.66f, 0.68f, rudder}, finSkin, "rudder" + side);
        const std::vector<Vec3> bottom = fin.Outline(0.0f, 20);
        b.Cap(bottom, fin.Point(0.0f, 0.45f, 0.0f), {0, -1, 0}, finSkin, "fin bottom" + side);
    }
    a.model.hinges[PartElevator].pivot.x = 0.0f;

    // Long greenhouse canopy above the wing root
    Canopy canopy;
    canopy.body = &body;
    canopy.keys = {{-2.62f, 0.330f, 0.800f}, {-2.28f, 0.400f, 1.090f}, {-1.95f, 0.425f, 1.265f}, {-1.20f, 0.430f, 1.300f}, {-0.60f, 0.410f, 1.250f}, {0.05f, 0.300f, 0.960f}};
    canopy.power = 2.9f;
    canopy.facets = 7;
    canopy.bulge = 0.0f;
    EmitGlass(a.glass, canopy, b.Steps(16, 6), 7, Style(PartCanopy, Finish::Glazing, Layout::Plain, 0.8f), "canopy glass");
    for (const float z : {-2.62f, -2.30f, -1.92f, -1.52f, -1.12f, -0.70f, -0.30f}) EmitFrame(b, canopy, z, z + 0.045f, 0.0f, 1.0f, PartCanopy);
    for (const float x : {0.015f, 0.285f, 0.5f, 0.715f, 0.985f}) EmitPost(b, canopy, -2.60f, 0.04f, x, 0.042f, PartCanopy);
    AddCockpit(a, opening, 0.86f, 0.02f, -2.05f, {0, 0.30f, -1.30f}, PartBody, false);
    AddPilot(a, {-0.0f, 0.30f, -1.30f}, PartBody, true);
    if (a.Medium()) {
        b.Tube({{0, body.Top(0.6f, 0) - 0.03f, 0.55f}, {0, body.Top(0.6f, 0) + 0.46f, 0.72f}}, {0.030f, 0.012f}, 8, Style(PartBody, Finish::Skin, Layout::Plain, 0.6f), "antenna mast");
        for (const float side : {-1.0f, 1.0f}) b.Tube({{0, body.Top(0.6f, 0) + 0.45f, 0.72f}, {side * 3.05f, 2.08f, 8.15f}}, {0.005f, 0.005f}, 4, Style(PartBody, Finish::Barrel, Layout::Plain, 0.2f), "antenna wire");
        const Vec3 tip = Mirror(wing.right).Point(7.9f, 0.05f, -0.5f);
        b.Tube({tip, tip + Vec3{0, -0.04f, -0.26f}, tip + Vec3{0, -0.04f, -0.66f}}, {0.020f, 0.016f, 0.010f}, 7, Style(PartWingL, Finish::Steel, Layout::Plain, 0.5f), "pitot tube");
    }
    AddLights(a, {-9.20f, 0.44f, -0.05f}, {0, 0.66f, 9.09f});
}

}  // namespace

AircraftModel BuildAircraftModel(AircraftType type, int textureSize) {
    AircraftModel model;
    model.type = type;
    model.textureSize = textureSize;
    const AircraftSpec& spec = SpecOf(type);
    model.engines = spec.engines;
    ModelBuilder::ChartMap charts;
    constexpr float kDetail[kModelLods] = {1.0f, 0.45f, 0.22f};
    std::vector<std::unique_ptr<Assembly>> levels;
    for (int level = 0; level < kModelLods; ++level) {
        model.exhausts.clear();
        auto assembly = std::make_unique<Assembly>(charts, kDetail[level], model, spec);
        switch (type) {
        case AircraftType::Kestrel: BuildKestrel(*assembly); break;
        case AircraftType::Viper: BuildViper(*assembly); break;
        case AircraftType::Manta: BuildManta(*assembly); break;
        }
        levels.push_back(std::move(assembly));
    }
    ModelBuilder::Pack(charts, textureSize);
    for (int level = 0; level < kModelLods; ++level) {
        for (const bool glass : {false, true}) {
            ModelBuilder& b = glass ? levels[static_cast<size_t>(level)]->glass : levels[static_cast<size_t>(level)]->body;
            b.ApplyCharts();
            AircraftModel::Range& range = glass ? model.lods[static_cast<size_t>(level)].glass : model.lods[static_cast<size_t>(level)].opaque;
            range = {static_cast<uint32_t>(model.indices.size()), static_cast<uint32_t>(b.indices.size())};
            const auto base = static_cast<uint32_t>(model.vertices.size());
            for (const uint32_t i : b.indices) model.indices.push_back(base + i);
            model.vertices.insert(model.vertices.end(), b.vertices.begin(), b.vertices.end());
        }
    }
    return model;
}

}  // namespace bw
