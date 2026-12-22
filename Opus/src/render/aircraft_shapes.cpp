#include "render/aircraft_shapes.h"

#include <algorithm>

namespace bw::shape {
namespace {

/// Monotone cubic interpolation of one member through the keys.
template <class Key, class Member, class Position>
float Interpolate(const std::vector<Key>& keys, Position position, Member member, float t) {
    const size_t n = keys.size();
    if (t <= keys.front().*position) return keys.front().*member;
    if (t >= keys.back().*position) return keys.back().*member;
    size_t i = 0;
    while (i + 2 < n && t > keys[i + 1].*position) ++i;
    const auto slope = [&](size_t k) { return (keys[k + 1].*member - keys[k].*member) / (keys[k + 1].*position - keys[k].*position); };
    const auto tangent = [&](size_t k) {
        if (k == 0) return slope(0);
        if (k == n - 1) return slope(n - 2);
        const float a = slope(k - 1), b = slope(k);
        return a * b <= 0.0f ? 0.0f : 2.0f * a * b / (a + b);
    };
    const float h = keys[i + 1].*position - keys[i].*position, u = (t - keys[i].*position) / h, u2 = u * u, u3 = u2 * u;
    return keys[i].*member * (2 * u3 - 3 * u2 + 1) + tangent(i) * h * (u3 - 2 * u2 + u) + keys[i + 1].*member * (-2 * u3 + 3 * u2) + tangent(i + 1) * h * (u3 - u2);
}

std::vector<float> ChordStations(const ModelBuilder& b) {
    if (b.Detail() > 0.75f) return {0.0f, 0.003f, 0.012f, 0.028f, 0.052f, 0.085f, 0.125f, 0.175f, 0.235f, 0.30f, 0.37f, 0.45f, 0.53f, 0.61f, 0.69f, 0.76f, 0.83f, 0.92f, 1.0f};
    if (b.Detail() > 0.35f) return {0.0f, 0.012f, 0.05f, 0.125f, 0.25f, 0.42f, 0.60f, 0.76f, 1.0f};
    return {0.0f, 0.05f, 0.25f, 0.62f, 1.0f};
}

}  // namespace

Station Body::At(float z) const {
    Station s;
    s.z = z;
    s.center = Interpolate(stations_, &Station::z, &Station::center, z);
    s.width = Interpolate(stations_, &Station::z, &Station::width, z);
    s.up = Interpolate(stations_, &Station::z, &Station::up, z);
    s.down = Interpolate(stations_, &Station::z, &Station::down, z);
    s.power = Interpolate(stations_, &Station::z, &Station::power, z);
    return s;
}

Vec3 Body::Point(float z, float angle, float inset) const {
    const Station s = At(z);
    const float c = std::cos(angle), k = std::sin(angle), e = 2.0f / s.power;
    const float w = std::max(s.width - inset, 0.0f), h = std::max((k > 0.0f ? s.up : s.down) - inset, 0.0f);
    return {offsetX_ + w * SignedPower(c, e), s.center + h * SignedPower(k, e), z};
}

float Body::AngleAt(float z, float x) const {
    const Station s = At(z);
    return std::acos(std::pow(Saturate(std::abs(x) / std::max(s.width, 1e-4f)), s.power * 0.5f));
}

float Body::Top(float z, float x) const { return Point(z, AngleAt(z, x)).y; }

std::vector<Vec3> Body::Outline(float z, int count, float inset) const {
    std::vector<Vec3> out;
    for (int i = 0; i < count; ++i) out.push_back(Point(z, 2.0f * kPiF * static_cast<float>(i) / static_cast<float>(count), inset));
    return out;
}

FoilKey Foil::At(float s) const {
    s = std::abs(s);
    size_t i = 0;
    while (i + 2 < keys.size() && s > keys[i + 1].s) ++i;
    const FoilKey &a = keys[i], &b = keys[i + 1];
    const float t = Saturate((s - a.s) / (b.s - a.s));
    FoilKey k{s, Lerp(a.lead, b.lead, t), Lerp(a.trail, b.trail, t), Lerp(a.offset, b.offset, t), Lerp(a.thickness, b.thickness, t), Lerp(a.camber, b.camber, t)};
    if (s > tipBegin && tipEnd > tipBegin) {
        const float u = Saturate((s - tipBegin) / (tipEnd - tipBegin));
        const float e = std::pow(std::max(1.0f - std::pow(u, tipPower), 0.0f), 1.0f / tipPower), middle = Lerp(k.lead, k.trail, 0.44f);
        k.lead = middle + (k.lead - middle) * e;
        k.trail = middle + (k.trail - middle) * e;
    }
    return k;
}

Vec3 Foil::Point(float s, float c, float side, float inset) const {
    const FoilKey k = At(s);
    const float chord = k.trail - k.lead, r = std::sqrt(c);
    const float half = 5.0f * k.thickness * (0.2969f * r - 0.1260f * c - 0.3516f * c * c + 0.2843f * c * c * c - 0.1036f * c * c * c * c);
    constexpr float p = 0.4f;
    const float line = c < p ? k.camber / (p * p) * (2.0f * p * c - c * c) : k.camber / Square(1.0f - p) * (1.0f - 2.0f * p + 2.0f * p * c - c * c);
    const float edge = 0.0016f * Saturate(c * 4.0f) * Saturate(chord * 3.0f);
    const float height = std::max(chord * half + edge - inset, 0.0f);
    return root + span * s + thick * (k.offset + chord * line + side * height) + Vec3{0, 0, k.lead + c * chord};
}

std::vector<Vec3> Foil::Outline(float s, int count, float inset) const {
    std::vector<Vec3> out;
    const int half = count / 2;
    for (int i = 0; i < half; ++i) out.push_back(Point(s, 0.5f + 0.5f * std::cos(kPiF * static_cast<float>(i) / static_cast<float>(half)), 1.0f, inset));
    for (int i = 0; i < half; ++i) out.push_back(Point(s, 0.5f - 0.5f * std::cos(kPiF * static_cast<float>(i) / static_cast<float>(half)), -1.0f, inset));
    return out;
}

void EmitFoil(ModelBuilder& b, const Foil& foil, float s0, float s1, const EmitStyle& style, const std::string& chart, const std::vector<ControlCut>& cuts,
              const std::vector<SkinHole>& holes, bool capEnd) {
    // Rows with the position along the span and the chord fraction where the fixed structure ends
    struct Row { float s, end; };
    std::vector<float> stations;
    const float regular = std::min(s1, foil.tipBegin > s0 ? foil.tipBegin : s1);
    const int count = b.Steps(std::max(static_cast<int>((regular - s0) / 0.28f), 3), 2);
    for (int i = 0; i <= count; ++i) stations.push_back(Lerp(s0, regular, static_cast<float>(i) / static_cast<float>(count)));
    if (regular < s1) {
        const int tip = b.Steps(12, 4);
        for (int i = 1; i <= tip; ++i) stations.push_back(Lerp(regular, s1, std::sin(0.5f * kPiF * static_cast<float>(i) / static_cast<float>(tip))));
    }
    const auto insert = [&](float s) {
        if (s <= s0 + 1e-4f || s >= s1 - 1e-4f) return;
        std::erase_if(stations, [&](float v) { return std::abs(v - s) < 0.03f && v != s0 && v != s1; });
        stations.push_back(s);
    };
    for (const ControlCut& cut : cuts) { insert(cut.s0); insert(cut.s1); }
    for (const SkinHole& hole : holes) { insert(hole.s0); insert(hole.s1); }
    std::sort(stations.begin(), stations.end());
    std::vector<Row> rows;
    const auto endAt = [&](float s) {
        for (const ControlCut& cut : cuts) if (s > cut.s0 && s < cut.s1) return cut.hinge;
        return 1.0f;
    };
    for (const float s : stations) {
        const float before = endAt(s - 1e-3f), after = endAt(s + 1e-3f);
        if (s > s0 + 1e-4f) rows.push_back({s, before});
        if (s <= s0 + 1e-4f || (std::abs(before - after) > 1e-4f && s < s1 - 1e-4f)) rows.push_back({s, after});
    }

    std::vector<float> chord = ChordStations(b);
    const auto insertChord = [&](float c) {
        std::erase_if(chord, [&](float v) { return std::abs(v - c) < 0.022f && v > 0.0f && v < 1.0f; });
        chord.push_back(c);
    };
    for (const ControlCut& cut : cuts) insertChord(cut.hinge);
    for (const SkinHole& hole : holes) { insertChord(hole.c0); insertChord(hole.c1); }
    std::sort(chord.begin(), chord.end());
    const int half = static_cast<int>(chord.size());
    Grid g(static_cast<int>(rows.size()), half * 2 - 1);
    for (int r = 0; r < g.rows; ++r) {
        const Row& row = rows[static_cast<size_t>(r)];
        const FoilKey key = foil.At(row.s);
        for (int c = 0; c < g.columns; ++c) {
            const bool upper = c < half;
            const float fraction = std::min(chord[static_cast<size_t>(upper ? half - 1 - c : c - half + 1)], row.end);
            g.At(r, c) = foil.Point(row.s, fraction, upper ? 1.0f : -1.0f);
            g.Panel(r, c) = {std::abs(row.s), fraction * (key.trail - key.lead)};
        }
    }
    EmitStyle s = style;
    const bool mirrored = foil.Mirrored();
    s.flip = mirrored != style.flip;
    s.skip = [&](int r, int c) {
        if (c < half - 1) return false;
        const float middle = 0.5f * (rows[static_cast<size_t>(r)].s + rows[static_cast<size_t>(r) + 1].s);
        const float fraction = 0.5f * (chord[static_cast<size_t>(c - half + 1)] + chord[static_cast<size_t>(c - half + 2)]);
        for (const SkinHole& hole : holes) {
            if (middle > hole.s0 && middle < hole.s1 && fraction > hole.c0 && fraction < hole.c1) return true;
        }
        return false;
    };
    b.Emit(g, s, chart);

    // Rear wall of the coves and the ribs next to the control surfaces
    EmitStyle wall = style;
    wall.layout = Layout::Plain;
    wall.finish = Finish::Interior;
    wall.occlusion = 0.45f;
    wall.density = 0.3f;
    for (const ControlCut& cut : cuts) {
        if (cut.s0 >= s1 || cut.s1 <= s0) continue;
        Grid cove(2, 2);
        for (int r = 0; r < 2; ++r) {
            cove.At(r, 0) = foil.Point(r == 0 ? cut.s0 : cut.s1, cut.hinge, -1.0f);
            cove.At(r, 1) = foil.Point(r == 0 ? cut.s0 : cut.s1, cut.hinge, 1.0f);
        }
        wall.flip = mirrored != style.flip;
        b.Emit(cove, wall, "cove");
        for (const bool first : {true, false}) {
            const float at = first ? cut.s0 : cut.s1;
            if (at <= s0 + 1e-3f || at >= s1 - 1e-3f) continue;
            std::vector<Vec3> outline;
            for (int i = 0; i <= 4; ++i) outline.push_back(foil.Point(at, Lerp(cut.hinge, 1.0f, static_cast<float>(i) / 4.0f), 1.0f));
            for (int i = 4; i >= 0; --i) outline.push_back(foil.Point(at, Lerp(cut.hinge, 1.0f, static_cast<float>(i) / 4.0f), -1.0f));
            EmitStyle rib = style;
            rib.layout = Layout::Plain;
            rib.density = 0.4f;
            b.Cap(outline, (outline[2] + outline[7]) * 0.5f, foil.span * (first ? 1.0f : -1.0f), rib, "control rib");
        }
    }
    if (capEnd) {
        const std::vector<Vec3> outline = foil.Outline(s1, 20);
        b.Cap(outline, foil.Point(s1, 0.45f, 0.0f), foil.span, style, chart + " end");
    }
}

Hinge EmitControl(ModelBuilder& b, const Foil& foil, const ControlCut& cut, const EmitStyle& style, const std::string& chart) {
    constexpr float kGap = 0.012f;
    const float s0 = cut.s0 + kGap, s1 = cut.s1 - kGap, start = cut.hinge + 0.022f;
    const int rows = b.Steps(std::max(static_cast<int>((s1 - s0) / 0.3f), 3), 2) + 1, surface = b.Steps(6, 2), nose = b.Steps(6, 2);
    Grid g(rows, surface * 2 + nose + 1);
    for (int r = 0; r < rows; ++r) {
        const float s = Lerp(s0, s1, static_cast<float>(r) / static_cast<float>(rows - 1));
        const FoilKey key = foil.At(s);
        const float chord = key.trail - key.lead;
        const Vec3 upper = foil.Point(s, start, 1.0f), lower = foil.Point(s, start, -1.0f), middle = (upper + lower) * 0.5f;
        const float radius = Distance(upper, lower) * 0.5f, depth = std::min(radius, chord * 0.018f);
        int c = 0;
        // Trailing edge at the seam: lower side forward, rounded nose, upper side back to the trailing edge
        for (int i = 0; i < surface; ++i, ++c) {
            const float f = Lerp(1.0f, start, static_cast<float>(i) / static_cast<float>(surface));
            g.At(r, c) = foil.Point(s, f, -1.0f);
            g.Panel(r, c) = {std::abs(s), f * chord};
        }
        for (int i = 0; i <= nose; ++i, ++c) {
            const float a = kPiF * static_cast<float>(i) / static_cast<float>(nose);
            g.At(r, c) = middle - foil.thick * (radius * std::cos(a)) - Vec3{0, 0, depth * std::sin(a)};
            g.Panel(r, c) = {std::abs(s), start * chord - depth};
        }
        for (int i = surface - 1; i >= 0; --i, ++c) {
            const float f = Lerp(1.0f, start, static_cast<float>(i) / static_cast<float>(surface));
            g.At(r, c) = foil.Point(s, f, 1.0f);
            g.Panel(r, c) = {std::abs(s), f * chord};
        }
    }
    EmitStyle s = style;
    s.part = cut.part;
    s.flip = foil.Mirrored() == style.flip;
    b.Emit(g, s, chart);
    for (const bool first : {true, false}) {
        std::vector<Vec3> outline;
        for (int c = 0; c < g.columns - 1; ++c) outline.push_back(g.At(first ? 0 : rows - 1, c));
        s.flip = false;
        s.layout = Layout::Plain;
        b.Cap(outline, (outline[0] + outline[static_cast<size_t>(surface + nose / 2)]) * 0.5f, foil.span * (first ? -1.0f : 1.0f), s, chart + (first ? " root" : " tip"));
    }
    const auto axisPoint = [&](float at) { return (foil.Point(at, start, 1.0f) + foil.Point(at, start, -1.0f)) * 0.5f; };
    const Vec3 p0 = axisPoint(s0), p1 = axisPoint(s1);
    Vec3 axis = Normalize(p1 - p0);
    if (axis.x + axis.y < 0.0f) axis = -axis;
    return {(p0 + p1) * 0.5f, axis};
}

void EmitSkinPanel(ModelBuilder& b, const Foil& foil, const SkinHole& hole, float thickness, const EmitStyle& style, const std::string& chart) {
    constexpr float kGap = 0.006f;
    const int rows = b.Steps(6, 2) + 1, columns = b.Steps(6, 2) + 1;
    const FoilKey key = foil.At(0.5f * (hole.s0 + hole.s1));
    const float chord = key.trail - key.lead, dc = kGap / chord;
    Grid outer(rows, columns), inner(rows, columns);
    for (int r = 0; r < rows; ++r) {
        const float s = Lerp(hole.s0 + kGap, hole.s1 - kGap, static_cast<float>(r) / static_cast<float>(rows - 1));
        for (int c = 0; c < columns; ++c) {
            const float f = Lerp(hole.c0 + dc, hole.c1 - dc, static_cast<float>(c) / static_cast<float>(columns - 1));
            outer.At(r, c) = foil.Point(s, f, -1.0f);
            inner.At(r, c) = foil.Point(s, f, -1.0f, thickness);
            outer.Panel(r, c) = inner.Panel(r, c) = {std::abs(s), f * chord};
        }
    }
    const bool mirrored = foil.Mirrored();
    EmitStyle s = style;
    s.flip = mirrored;
    b.Emit(outer, s, chart);
    EmitStyle back = style;
    back.finish = Finish::Interior;
    back.layout = Layout::Plain;
    back.flip = !mirrored;
    back.density = 0.4f;
    b.Emit(inner, back, chart + " inside");
    // Rim
    Grid rim(2, 2 * (rows + columns) - 3);
    int k = 0;
    const auto add = [&](int r, int c) {
        rim.At(0, k) = outer.At(r, c);
        rim.At(1, k++) = inner.At(r, c);
    };
    for (int c = 0; c < columns; ++c) add(0, c);
    for (int r = 1; r < rows; ++r) add(r, columns - 1);
    for (int c = columns - 2; c >= 0; --c) add(rows - 1, c);
    for (int r = rows - 2; r >= 0; --r) add(r, 0);
    back.flat = true;
    back.flip = !mirrored;
    b.Emit(rim, back, chart + " rim");
}

void EmitWell(ModelBuilder& b, const Foil& foil, const SkinHole& hole, uint8_t part, const std::string& chart) {
    const int rows = b.Steps(5, 2) + 1, columns = b.Steps(5, 2) + 1;
    Grid ceiling(rows, columns), floor(rows, columns);
    for (int r = 0; r < rows; ++r) {
        const float s = Lerp(hole.s0, hole.s1, static_cast<float>(r) / static_cast<float>(rows - 1));
        for (int c = 0; c < columns; ++c) {
            const float f = Lerp(hole.c0, hole.c1, static_cast<float>(c) / static_cast<float>(columns - 1));
            ceiling.At(r, c) = foil.Point(s, f, 1.0f, 0.018f);
            floor.At(r, c) = foil.Point(s, f, -1.0f);
            ceiling.Panel(r, c) = {s, f};
        }
    }
    const bool mirrored = foil.Mirrored();
    EmitStyle s;
    s.part = part;
    s.finish = Finish::Interior;
    s.occlusion = 0.32f;
    s.density = 0.3f;
    s.flip = mirrored;
    b.Emit(ceiling, s, chart + " ceiling");
    Grid wall(2, 2 * (rows + columns) - 3);
    int k = 0;
    const auto add = [&](int r, int c) {
        wall.At(0, k) = floor.At(r, c);
        wall.At(1, k++) = ceiling.At(r, c);
    };
    for (int c = 0; c < columns; ++c) add(0, c);
    for (int r = 1; r < rows; ++r) add(r, columns - 1);
    for (int c = columns - 2; c >= 0; --c) add(rows - 1, c);
    for (int r = rows - 2; r >= 0; --r) add(r, 0);
    s.flat = true;
    s.flip = mirrored;
    s.occlusion = 0.4f;
    b.Emit(wall, s, chart + " wall");
}

void EmitBody(ModelBuilder& b, const Body& body, float z0, float z1, int rows, int columns, const EmitStyle& style, const std::string& chart, const Opening* opening) {
    std::vector<float> stations;
    for (int i = 0; i <= rows; ++i) stations.push_back(Lerp(z0, z1, static_cast<float>(i) / static_cast<float>(rows)));
    if (opening != nullptr) {
        for (const float z : {opening->z0, opening->z1}) {
            if (z <= z0 || z >= z1) continue;
            std::erase_if(stations, [&](float v) { return std::abs(v - z) < 0.03f && v != z0 && v != z1; });
            stations.push_back(z);
        }
        std::sort(stations.begin(), stations.end());
    }
    const int side = std::max(columns * 3 / 8, 3), top = std::max(columns / 4, 2);
    Grid g(static_cast<int>(stations.size()), side * 2 + top + 1);
    for (int r = 0; r < g.rows; ++r) {
        const float z = stations[static_cast<size_t>(r)];
        const Station s = body.At(z);
        const float sill = body.AngleAt(z, std::min(opening != nullptr ? opening->halfWidth : s.width * 0.6f, s.width * 0.72f));
        float arc = 0.0f;
        for (int c = 0; c < g.columns; ++c) {
            float a;
            if (c <= side) a = Lerp(-0.5f * kPiF, sill, static_cast<float>(c) / static_cast<float>(side));
            else if (c <= side + top) a = Lerp(sill, kPiF - sill, static_cast<float>(c - side) / static_cast<float>(top));
            else a = Lerp(kPiF - sill, 1.5f * kPiF, static_cast<float>(c - side - top) / static_cast<float>(side));
            g.At(r, c) = body.Point(z, a);
            if (c > 0) arc += Distance(g.At(r, c), g.At(r, c - 1));
            g.Panel(r, c) = {z, arc};
        }
        // Distances are measured from the keel on both sides so that seams are symmetric.
        for (int c = 0; c < g.columns; ++c) g.Panel(r, c).y = std::min(g.Panel(r, c).y, arc - g.Panel(r, c).y);
    }
    EmitStyle s = style;
    s.closed = true;
    s.flip = !style.flip;
    if (opening != nullptr) {
        s.skip = [&, side, top](int r, int c) {
            const float middle = 0.5f * (stations[static_cast<size_t>(r)] + stations[static_cast<size_t>(r) + 1]);
            return middle > opening->z0 && middle < opening->z1 && c >= side && c < side + top;
        };
    }
    b.Emit(g, s, chart);
}

void EmitFillet(ModelBuilder& b, const Foil& foil, const Body& body, float reach, float rise, const EmitStyle& style, const std::string& chart) {
    const int rows = b.Steps(22, 6), columns = b.Steps(8, 3);
    Grid g(rows + 1, columns + 1);
    const float sign = foil.span.x > 0.0f ? 1.0f : -1.0f;
    for (int r = 0; r <= rows; ++r) {
        const float t = static_cast<float>(r) / static_cast<float>(rows);
        // The fillet starts thin at the leading edge, is widest near the trailing edge and runs out behind it.
        const float c = Lerp(0.01f, 1.22f, t), onWing = std::min(c, 0.985f);
        const float size = SmoothStep(0.0f, 0.30f, t) * SmoothStep(1.0f, 0.72f, t);
        const float width = body.At(foil.Point(0.6f, onWing, 1.0f).z).width;
        const float s = width - 0.03f + (reach + 0.10f * t) * (0.25f + 0.75f * size);
        Vec3 a = foil.Point(s, onWing, 1.0f), inner = foil.Point(s - 0.12f, onWing, 1.0f);
        const float behind = (c - onWing) * 2.0f;
        a.z += behind;
        inner.z += behind;
        const float y = a.y + rise * (0.30f + 0.70f * size) + 0.02f;
        const Station st = body.At(a.z);
        const float k = (y - st.center) / std::max(y > st.center ? st.up : st.down, 1e-3f);
        const auto sidePoint = [&](float height) {
            const float h = Clamp((height - st.center) / std::max(height > st.center ? st.up : st.down, 1e-3f), -0.999f, 0.999f);
            return Vec3{sign * st.width * std::pow(1.0f - std::pow(std::abs(h), st.power), 1.0f / st.power), height, a.z};
        };
        const Vec3 d = k < 0.98f ? sidePoint(y) : sidePoint(st.center);
        const Vec3 below = sidePoint(y - 0.10f);
        const Vec3 p1 = a + Normalize(inner - a) * (reach * 0.75f * std::max(size, 0.2f)), p2 = d + Normalize(below - d) * (rise * 0.75f * std::max(size, 0.2f));
        for (int i = 0; i <= columns; ++i) {
            const float u = static_cast<float>(i) / static_cast<float>(columns), v = 1.0f - u;
            g.At(r, i) = a * (v * v * v) + p1 * (3.0f * v * v * u) + p2 * (3.0f * v * u * u) + d * (u * u * u);
            g.Panel(r, i) = {a.z, u * (reach + rise)};
        }
    }
    EmitStyle s = style;
    s.flip = sign > 0.0f ? !style.flip : style.flip;
    b.Emit(g, s, chart);
}

void EmitBreak(ModelBuilder& b, const std::vector<Vec3>& outline, const Vec3& outward, uint8_t part, float scale, uint32_t seed, const std::vector<Vec3>& spars) {
    Vec3 center;
    for (const Vec3& p : outline) center += p / static_cast<float>(outline.size());
    EmitStyle torn;
    torn.part = part;
    torn.finish = Finish::Torn;
    torn.density = 0.8f;
    b.TornEdge(outline, outward, center, 0.26f * scale, torn, seed);
    // Dark recess with a bulkhead
    const int n = static_cast<int>(outline.size());
    Grid wall(2, n + 1);
    std::vector<Vec3> deep;
    for (int c = 0; c <= n; ++c) {
        const Vec3& p = outline[static_cast<size_t>(c % n)];
        wall.At(0, c) = p;
        wall.At(1, c) = center + (p - center) * 0.96f - outward * (0.22f * scale);
        if (c < n) deep.push_back(wall.At(1, c));
    }
    EmitStyle dark;
    dark.part = part;
    dark.finish = Finish::Interior;
    dark.occlusion = 0.25f;
    dark.density = 0.3f;
    const Vec3 rowDirection = wall.At(1, 0) - wall.At(0, 0), columnDirection = wall.At(0, 1) - wall.At(0, 0);
    dark.flip = Dot(Cross(rowDirection, columnDirection), center - wall.At(0, 0)) < 0.0f;
    b.Emit(wall, dark, "break wall");
    dark.flip = false;
    b.Cap(deep, center - outward * (0.22f * scale), outward, dark, "break bulkhead");
    // Broken spars and stringers of uneven length
    EmitStyle metal = torn;
    metal.finish = Finish::Steel;
    metal.density = 0.4f;
    for (size_t i = 0; i < spars.size(); ++i) {
        const float length = scale * (0.20f + 0.16f * static_cast<float>((seed * 7 + i * 5) % 5) / 4.0f);
        const Vec3 start = spars[i] - outward * (0.2f * scale), end = spars[i] + outward * length + Vec3{0.0f, (i % 2 == 0 ? -0.05f : 0.03f) * scale, 0.0f};
        b.Tube({start, Lerp(start, end, 0.6f), end}, {0.028f * scale, 0.026f * scale, 0.012f * scale}, 5, metal, "broken spar");
    }
}

CanopyKey Canopy::At(float z) const {
    return {z, Interpolate(keys, &CanopyKey::z, &CanopyKey::width, z), Interpolate(keys, &CanopyKey::z, &CanopyKey::top, z)};
}

Vec3 Canopy::Point(float z, float a, float offset) const {
    const CanopyKey k = At(z);
    const float sill = body->Top(z, k.width) - 0.012f, height = std::max(k.top - sill, 0.0f);
    const float angle = a * kPiF, e = 2.0f / power;
    const Vec2 p{SignedPower(std::cos(angle), e) * k.width * (1.0f + bulge * std::sin(angle * 2.0f) * (a < 0.5f ? 1.0f : -1.0f)), std::pow(std::max(std::sin(angle), 0.0f), e) * height};
    const Vec2 n = Normalize(Vec2{p.x / std::max(k.width * k.width, 1e-3f), p.y / std::max(height * height, 1e-3f)});
    return {p.x + n.x * offset, sill + p.y + n.y * offset, z};
}

void EmitGlass(ModelBuilder& glass, const Canopy& canopy, int rows, int columns, const EmitStyle& style, const std::string& chart) {
    Grid g(rows + 1, columns + 1);
    for (int r = 0; r <= rows; ++r) {
        const float z = Lerp(canopy.keys.front().z, canopy.keys.back().z, static_cast<float>(r) / static_cast<float>(rows));
        for (int c = 0; c <= columns; ++c) {
            g.At(r, c) = canopy.Point(z, static_cast<float>(c) / static_cast<float>(columns), 0.0f);
            g.Panel(r, c) = {z, static_cast<float>(c) / static_cast<float>(columns)};
        }
    }
    EmitStyle s = style;
    s.flip = !style.flip;
    s.flat = canopy.facets > 0;
    glass.Emit(g, s, chart);
}

void EmitFrame(ModelBuilder& b, const Canopy& canopy, float z0, float z1, float a0, float a1, uint8_t part) {
    const int rows = std::max(b.Steps(static_cast<int>((z1 - z0) / 0.12f) + 1, 1), 1), columns = std::max(b.Steps(static_cast<int>((a1 - a0) * 24.0f) + 1, 2), 1);
    for (const bool inside : {false, true}) {
        Grid g(rows + 1, columns + 1);
        for (int r = 0; r <= rows; ++r) {
            const float z = Lerp(z0, z1, static_cast<float>(r) / static_cast<float>(rows));
            for (int c = 0; c <= columns; ++c) {
                g.At(r, c) = canopy.Point(z, Lerp(a0, a1, static_cast<float>(c) / static_cast<float>(columns)), inside ? -0.012f : 0.008f);
                g.Panel(r, c) = {z, static_cast<float>(c)};
            }
        }
        EmitStyle s;
        s.part = part;
        s.finish = Finish::Frame;
        s.flip = !inside;
        s.density = 0.7f;
        b.Emit(g, s, "canopy frame");
    }
}

void EmitPost(ModelBuilder& b, const Canopy& canopy, float z0, float z1, float a, float width, uint8_t part) {
    const float girth = std::max(kPiF * canopy.At(0.5f * (z0 + z1)).width, 0.2f), half = 0.5f * width / girth;
    EmitFrame(b, canopy, z0, z1, a - half, a + half, part);
}

}  // namespace bw::shape
