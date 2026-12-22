#include "render/scenery_mesh.h"

#include <algorithm>
#include <array>

#include "core/random.h"
#include "render/model_builder.h"
#include "world/geography.h"

namespace bw {
namespace {

/// Edge length in meters covered by one repetition of each material.
constexpr float kTile[] = {3.0f, 4.0f, 2.2f, 1.9f, 3.6f, 7.0f, 4.0f, 2.4f, 9.0f, 2.4f, 4.0f, 1.0f, 1.0f};

struct Tint { float r{1}, g{1}, b{1}; };
constexpr Tint kNone{}, kDark{0.16f, 0.16f, 0.17f}, kWhite{1.35f, 1.35f, 1.32f};

/// Collects geometry in the local frame of one structure: x right, y up, front toward -z.
class Kit {
public:
    Kit(SceneryMesh& mesh, const Structure& s) : mesh_(mesh), origin_(s.position), rotation_(Quat(QuatFromHeadingPitchBank(s.heading, 0.0, 0.0))) {}

    uint32_t motion{};           ///< 0 static, 1 cloth, 2-7 floating with different phases

    void Triangle(const Vec3& a, const Vec3& b, const Vec3& c, Vec2 ua, Vec2 ub, Vec2 uc, const Vec3& normal, Wall wall, Tint tint) {
        const std::array<std::pair<Vec3, Vec2>, 3> corners{std::pair{a, ua}, std::pair{b, ub}, std::pair{c, uc}};
        for (const auto& [p, uv] : corners) mesh_.indices.push_back(Add(p, normal, uv, wall, tint));
    }
    /// Planar quad with counterclockwise corners as seen from the front. Texture coordinates follow the edges in meters.
    void Quad(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, Wall wall, Tint tint = {}, Vec2 offset = {}) {
        const Vec3 n = Normalize(Cross(b - a, d - a), Normalize(Cross(c - b, d - b), Vec3{0, 1, 0}));
        const Vec3 u = Normalize(b - a, Vec3{1, 0, 0}), v = Cross(n, u);
        const float scale = 1.0f / kTile[static_cast<size_t>(wall)];
        const auto uv = [&](const Vec3& p) { return (Vec2{Dot(p - a, u), -Dot(p - a, v)} + offset) * scale; };
        const uint32_t i = Add(a, n, uv(a), wall, tint);
        Add(b, n, uv(b), wall, tint);
        Add(c, n, uv(c), wall, tint);
        Add(d, n, uv(d), wall, tint);
        for (const uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) mesh_.indices.push_back(i + k);
    }
    void DoubleQuad(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, Wall wall, Tint tint = {}) {
        Quad(a, b, c, d, wall, tint);
        Quad(d, c, b, a, wall, tint);
    }
    /// Box that stands on y = base. `faces` can leave out the bottom.
    void Box(const Vec3& center, const Vec3& half, Wall wall, Tint tint = {}, const Quat& q = {}, bool bottom = false) {
        const auto at = [&](float x, float y, float z) { return center + q.Rotate({x * half.x, y * half.y, z * half.z}); };
        Quad(at(-1, -1, 1), at(1, -1, 1), at(1, 1, 1), at(-1, 1, 1), wall, tint);
        Quad(at(1, -1, -1), at(-1, -1, -1), at(-1, 1, -1), at(1, 1, -1), wall, tint);
        Quad(at(1, -1, 1), at(1, -1, -1), at(1, 1, -1), at(1, 1, 1), wall, tint);
        Quad(at(-1, -1, -1), at(-1, -1, 1), at(-1, 1, 1), at(-1, 1, -1), wall, tint);
        Quad(at(-1, 1, 1), at(1, 1, 1), at(1, 1, -1), at(-1, 1, -1), wall, tint);
        if (bottom) Quad(at(-1, -1, -1), at(1, -1, -1), at(1, -1, 1), at(-1, -1, 1), wall, tint);
    }
    void Block(float x, float y, float z, float w, float h, float d, Wall wall, Tint tint = {}) { Box({x, y + h * 0.5f, z}, {w * 0.5f, h * 0.5f, d * 0.5f}, wall, tint); }
    /// Straight bar between two points.
    void Bar(const Vec3& a, const Vec3& b, float width, Wall wall, Tint tint = {}) {
        Box((a + b) * 0.5f, {width * 0.5f, width * 0.5f, Distance(a, b) * 0.5f}, wall, tint, LookRotation(b - a, std::abs(Normalize(b - a).y) > 0.95f ? Vec3{0, 0, 1} : Vec3{0, 1, 0}), true);
    }
    /// Rounded wall around the vertical or any other axis with one radius per level.
    void Revolve(const Vec3& base, const Vec3& axis, const std::vector<Vec2>& profile, int sides, Wall wall, const std::vector<Tint>& tints, bool smooth = true) {
        const Vec3 u = AnyPerpendicular(axis), v = Cross(axis, u);
        const float scale = 1.0f / kTile[static_cast<size_t>(wall)];
        float along = 0.0f;
        for (size_t i = 0; i + 1 < profile.size(); ++i) {
            const Vec2 p0 = profile[i], p1 = profile[i + 1];
            const float step = Length(p1 - p0);
            const Vec2 slope = Normalize(Vec2{p1.x - p0.x, p0.y - p1.y});
            const Tint tint = tints[std::min(i, tints.size() - 1)];
            for (int s = 0; s < sides; ++s) {
                const auto corner = [&](int k, Vec2 p) {
                    const float a = 2.0f * kPiF * static_cast<float>(k) / static_cast<float>(sides);
                    return base + (u * std::cos(a) + v * std::sin(a)) * p.y + axis * p.x;
                };
                const auto normal = [&](int k) {
                    const float a = 2.0f * kPiF * (smooth ? static_cast<float>(k) : static_cast<float>(s) + 0.5f) / static_cast<float>(sides);
                    return Normalize((u * std::cos(a) + v * std::sin(a)) * slope.x + axis * slope.y);
                };
                const auto uv = [&](int k, float t) { return Vec2{2.0f * kPiF * std::max(p0.y, p1.y) * static_cast<float>(k) / static_cast<float>(sides), -t} * scale; };
                const uint32_t i0 = Add(corner(s, p0), normal(s), uv(s, along), wall, tint);
                Add(corner(s + 1, p0), normal(s + 1), uv(s + 1, along), wall, tint);
                Add(corner(s + 1, p1), normal(s + 1), uv(s + 1, along + step), wall, tint);
                Add(corner(s, p1), normal(s), uv(s, along + step), wall, tint);
                for (const uint32_t k : {0u, 1u, 2u, 0u, 2u, 3u}) mesh_.indices.push_back(i0 + k);
            }
            along += step;
        }
    }
    void Cylinder(const Vec3& a, const Vec3& b, float radius, int sides, Wall wall, Tint tint = {}, bool caps = true) {
        const float length = Distance(a, b);
        std::vector<Vec2> profile{{0, radius}, {length, radius}};
        if (caps) profile = {{0, 0}, {0, radius}, {length, radius}, {length, 0}};
        Revolve(a, Normalize(b - a), profile, sides, wall, {tint});
    }
    /// Gable roof with overhang, plus the triangular wall pieces below it.
    void GableRoof(float width, float eaves, float ridge, float length, float overhang, Wall roof, Tint roofTint, Wall gable, Tint gableTint, float x = 0.0f, float z = 0.0f) {
        const float hw = width * 0.5f, hl = length * 0.5f, slope = (ridge - eaves) / hw, ow = hw + overhang, oy = eaves - slope * overhang, ol = hl + overhang;
        const float thick = 0.14f;
        for (const float s : {-1.0f, 1.0f}) {
            const Vec3 e0{x + s * ow, oy, z + ol}, e1{x + s * ow, oy, z - ol}, r1{x, ridge, z - ol}, r0{x, ridge, z + ol}, up{0, thick, 0};
            if (s > 0) {
                Quad(e0 + up, e1 + up, r1 + up, r0 + up, roof, roofTint);
                Quad(e1, e0, r0, r1, Wall::Planks, kDark);
                Quad(e1, e1 + up, e0 + up, e0, Wall::Planks, kNone);
            } else {
                Quad(e1 + up, e0 + up, r0 + up, r1 + up, roof, roofTint);
                Quad(e0, e1, r1, r0, Wall::Planks, kDark);
                Quad(e0, e0 + up, e1 + up, e1, Wall::Planks, kNone);
            }
            for (const float end : {-1.0f, 1.0f}) {
                const Vec3 a{x + s * ow, oy, z + end * ol}, b{x, ridge, z + end * ol};
                if (s * end > 0) Quad(a, a + up, b + up, b, Wall::Planks, kNone);
                else Quad(b, b + up, a + up, a, Wall::Planks, kNone);
            }
        }
        const float t = 1.0f / kTile[static_cast<size_t>(gable)];
        for (const float end : {-1.0f, 1.0f}) {
            const Vec3 a{x - end * hw, eaves, z + end * hl}, b{x + end * hw, eaves, z + end * hl}, c{x, ridge, z + end * hl};
            Triangle(a, b, c, Vec2{0, 0}, Vec2{width, 0} * t, Vec2{hw, -(ridge - eaves)} * t, {0, 0, end}, gable, gableTint);
        }
    }
    /// Framed window slightly in front of a wall. `right` runs along the wall as seen from outside.
    void Window(const Vec3& center, const Vec3& right, const Vec3& out, float width, float height, Tint frame = kWhite) {
        const Vec3 r = right * (width * 0.5f), u{0, height * 0.5f, 0}, o = out * 0.035f;
        Quad(center - r - u + o, center + r - u + o, center + r + u + o, center - r + u + o, Wall::Glazing, kNone);
        constexpr float w = 0.09f;
        const auto strip = [&](const Vec3& c, float hw, float hh) {
            const Vec3 a = right * hw, b{0, hh, 0}, f = out * 0.07f;
            Quad(c - a - b + f, c + a - b + f, c + a + b + f, c - a + b + f, Wall::Plain, frame);
        };
        strip(center + u, width * 0.5f + w, w * 0.5f);
        strip(center - u, width * 0.5f + w * 1.6f, w * 0.7f);
        strip(center + r, w * 0.5f, height * 0.5f);
        strip(center - r, w * 0.5f, height * 0.5f);
    }
    void Door(const Vec3& foot, const Vec3& right, const Vec3& out, float width, float height, Wall wall, Tint tint) {
        const Vec3 r = right * (width * 0.5f), h{0, height, 0}, o = out * 0.04f;
        Quad(foot - r + o, foot + r + o, foot + r + h + o, foot - r + h + o, wall, tint);
    }
    /// Seven-segment numeral painted on a wall.
    void Digit(int digit, const Vec3& center, const Vec3& right, const Vec3& out, float height, Tint tint) {
        static constexpr uint8_t kSegments[] = {0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F};
        const float w = height * 0.27f, h = height * 0.5f, t = height * 0.085f;
        const auto bar = [&](float x, float y, float hw, float hh) {
            const Vec3 c = center + right * x + Vec3{0, y, 0} + out * 0.05f, a = right * hw, b{0, hh, 0};
            Quad(c - a - b, c + a - b, c + a + b, c - a + b, Wall::Plain, tint);
        };
        const uint8_t bits = kSegments[digit % 10];
        if (bits & 0x01) bar(0, h, w + t, t);
        if (bits & 0x02) bar(w, h * 0.5f, t, h * 0.5f);
        if (bits & 0x04) bar(w, -h * 0.5f, t, h * 0.5f);
        if (bits & 0x08) bar(0, -h, w + t, t);
        if (bits & 0x10) bar(-w, -h * 0.5f, t, h * 0.5f);
        if (bits & 0x20) bar(-w, h * 0.5f, t, h * 0.5f);
        if (bits & 0x40) bar(0, 0, w + t, t);
    }
    /// Two triangles of a quad whose corners were added in counterclockwise order.
    void Emit(const uint32_t (&v)[4], bool reversed) {
        if (reversed) for (const int i : {0, 2, 1, 0, 3, 2}) mesh_.indices.push_back(v[i]);
        else for (const int i : {0, 1, 2, 0, 2, 3}) mesh_.indices.push_back(v[i]);
    }
    void Wheel(const Vec3& center, float radius, float width) {
        Cylinder(center - Vec3{width * 0.5f, 0, 0}, center + Vec3{width * 0.5f, 0, 0}, radius, 14, Wall::Plain, {0.05f, 0.05f, 0.05f});
        Cylinder(center - Vec3{width * 0.52f, 0, 0}, center + Vec3{width * 0.52f, 0, 0}, radius * 0.52f, 10, Wall::Plain, {0.22f, 0.23f, 0.18f});
    }

    uint32_t Add(const Vec3& local, const Vec3& normal, Vec2 uv, Wall wall, Tint tint) {
        SceneryVertex v;
        v.position = Vec3(origin_ + Vec3d(rotation_.Rotate(local)));
        v.normal = PackNormal(rotation_.Rotate(normal));
        v.uv = uv;
        // Tints up to two are stored with half precision range.
        const auto pack = [](float c) { return static_cast<uint32_t>(std::lround(Saturate(c * 0.5f) * 255.0f)); };
        v.material = static_cast<uint32_t>(wall) | (motion << 5) | (pack(tint.r) << 8) | (pack(tint.g) << 16) | (pack(tint.b) << 24);
        mesh_.vertices.push_back(v);
        return static_cast<uint32_t>(mesh_.vertices.size() - 1);
    }

private:
    SceneryMesh& mesh_;
    Vec3d origin_;
    Quat rotation_;
};

/// Squares off a cosine for canvas covers.
float SignPow(float v) { return v < 0.0f ? -std::pow(-v, 0.45f) : std::pow(v, 0.45f); }

constexpr Vec3 kFrontRight{-1, 0, 0}, kFront{0, 0, -1}, kBackRight{1, 0, 0}, kBack{0, 0, 1}, kSideRight{0, 0, -1}, kSide{1, 0, 0}, kLeftRight{0, 0, 1}, kLeft{-1, 0, 0};

/// Four walls that start below the ground so that slopes never open a gap.
void Walls(Kit& k, float w, float h, float d, Wall wall, Tint tint, float below = 1.2f) {
    k.Box({0, (h - below) * 0.5f, 0}, {w * 0.5f, (h + below) * 0.5f, d * 0.5f}, wall, tint);
}

void BuildHangar(Kit& k, const Vec3& s, int number) {
    const float hw = s.x * 0.5f, hl = s.z * 0.5f, spring = 3.6f;
    constexpr int kArc = 18;
    std::vector<Vec2> arch;
    for (int i = 0; i <= kArc; ++i) {
        const float a = kPiF * static_cast<float>(i) / kArc;
        arch.push_back({hw * std::cos(a), spring + (s.y - spring) * std::pow(std::sin(a), 0.92f)});
    }
    const Tint skin{0.82f, 0.88f, 0.80f};
    for (int i = 0; i < kArc; ++i) {
        const Vec2 a = arch[static_cast<size_t>(i)], b = arch[static_cast<size_t>(i) + 1];
        k.Quad({a.x, a.y, hl}, {a.x, a.y, -hl}, {b.x, b.y, -hl}, {b.x, b.y, hl}, Wall::Corrugated, skin);
        k.Quad({b.x * 0.985f, b.y - 0.15f, hl}, {b.x * 0.985f, b.y - 0.15f, -hl}, {a.x * 0.985f, a.y - 0.15f, -hl}, {a.x * 0.985f, a.y - 0.15f, hl}, Wall::Corrugated, kDark);
    }
    for (const float side : {-1.0f, 1.0f}) {
        k.Box({side * hw, spring * 0.5f - 0.6f, 0}, {0.18f, spring * 0.5f + 0.6f, hl}, Wall::Brick, {0.95f, 0.95f, 0.95f});
        k.Box({side * hw, 0.25f, 0}, {0.45f, 0.9f, hl + 0.2f}, Wall::Concrete);
    }
    // Gable walls. The front one has an opening for the sliding doors.
    const float doorHalf = hw * 0.80f, doorHeight = 8.4f;
    for (const float end : {-1.0f, 1.0f}) {
        const float z = end * (hl - 0.1f);
        for (int i = 0; i < kArc; ++i) {
            Vec2 a = arch[static_cast<size_t>(i)], b = arch[static_cast<size_t>(i) + 1];
            const auto bottom = [&](float x) { return end < 0 && std::abs(x) < doorHalf - 0.01f ? doorHeight : -0.6f; };
            const float middle = 0.5f * (a.x + b.x), low = bottom(middle);
            if (a.y < low && b.y < low) continue;
            const Vec3 p0{a.x, low, z}, p1{b.x, low, z}, p2{b.x, b.y, z}, p3{a.x, a.y, z};
            if (end < 0) k.Quad(p0, p1, p2, p3, Wall::Corrugated, {0.78f, 0.84f, 0.77f});
            else k.Quad(p1, p0, p3, p2, Wall::Corrugated, {0.78f, 0.84f, 0.77f});
            if (end < 0) k.Quad(p1 + Vec3{0, 0, 0.12f}, p0 + Vec3{0, 0, 0.12f}, p3 + Vec3{0, 0, 0.12f}, p2 + Vec3{0, 0, 0.12f}, Wall::Corrugated, kDark);
        }
    }
    // Door leaves pushed to both sides, rail and floor
    for (int leaf = 0; leaf < 4; ++leaf) {
        const float side = leaf < 2 ? -1.0f : 1.0f, x = side * (doorHalf - 1.9f - static_cast<float>(leaf % 2) * (number == 2 ? 3.9f : 2.6f));
        k.Box({x, doorHeight * 0.5f, -hl - 0.18f - 0.16f * static_cast<float>(leaf % 2)}, {2.0f, doorHeight * 0.5f, 0.06f}, Wall::Corrugated, {0.62f, 0.70f, 0.60f});
    }
    k.Box({0, doorHeight + 0.15f, -hl - 0.26f}, {hw * 0.96f, 0.22f, 0.24f}, Wall::Steel, {0.5f, 0.55f, 0.5f});
    k.Quad({-hw, 0.06f, hl}, {hw, 0.06f, hl}, {hw, 0.06f, -hl - 1.5f}, {-hw, 0.06f, -hl - 1.5f}, Wall::Concrete, {0.62f, 0.62f, 0.62f});
    k.Quad({hw * 0.9f, 0.0f, hl - 0.4f}, {-hw * 0.9f, 0.0f, hl - 0.4f}, {-hw * 0.9f, 7.0f, hl - 0.4f}, {hw * 0.9f, 7.0f, hl - 0.4f}, Wall::Corrugated, kDark);
    // Crates and a work stand visible through the open door
    k.Block(-9.0f, 0.06f, 4.0f, 2.2f, 1.5f, 1.8f, Wall::Planks, {0.55f, 0.55f, 0.55f});
    k.Block(-6.4f, 0.06f, 6.5f, 1.6f, 1.1f, 1.6f, Wall::Planks, {0.45f, 0.45f, 0.45f});
    k.Block(8.5f, 0.06f, 2.0f, 1.4f, 2.4f, 3.0f, Wall::Steel, {0.45f, 0.40f, 0.15f});
    k.Digit(number, {0, doorHeight + 2.25f, -hl}, kFrontRight, kFront, 2.2f, kWhite);
    for (int i = 0; i < 5; ++i) {
        const float z = -hl + 5.5f + static_cast<float>(i) * (s.z - 11.0f) / 4.0f;
        k.Revolve({0, s.y - 0.1f, z}, {0, 1, 0}, {{0, 0.42f}, {0.7f, 0.42f}, {0.75f, 0.72f}, {1.0f, 0.10f}}, 10, Wall::Steel, {{0.6f, 0.62f, 0.6f}});
    }
}

void BuildTower(Kit& k, const Vec3& s) {
    const float base = s.y * 0.35f, shaft = s.x * 0.28f;
    Walls(k, s.x, base, s.z, Wall::Brick, {1.05f, 1.02f, 1.0f});
    k.Block(0, base, 0, s.x + 0.5f, 0.35f, s.z + 0.5f, Wall::Concrete, {1.1f, 1.1f, 1.1f});
    const float cab = s.y * 0.72f, top = s.y * 0.93f;
    k.Block(0, base, 0, shaft * 2.0f, cab - base, shaft * 2.0f, Wall::Plaster, kWhite);
    k.Block(0, cab - 0.3f, 0, shaft * 2.0f + 3.0f, 0.3f, shaft * 2.0f + 3.0f, Wall::Concrete, {1.1f, 1.1f, 1.1f});
    // Glazed cab with outward leaning windows
    const float lower = shaft + 0.25f, upper = shaft + 0.85f, sill = cab + 0.95f;
    k.Block(0, cab, 0, lower * 2.0f, 0.95f, lower * 2.0f, Wall::Plaster, kWhite);
    const Vec2 corners[] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
    for (int i = 0; i < 4; ++i) {
        const Vec2 a = corners[i], b = corners[(i + 1) % 4];
        k.Quad({a.x * lower, sill, a.y * lower}, {b.x * lower, sill, b.y * lower}, {b.x * upper, top, b.y * upper}, {a.x * upper, top, a.y * upper}, Wall::Glazing);
        k.Bar({a.x * lower, sill, a.y * lower}, {a.x * upper, top, a.y * upper}, 0.16f, Wall::Plain, kWhite);
        // Balcony railing
        const float r = shaft + 1.42f;
        for (const float h : {0.5f, 1.0f}) k.Bar({a.x * r, cab + h, a.y * r}, {b.x * r, cab + h, b.y * r}, 0.05f, Wall::Plain, kWhite);
        for (int p = 0; p < 5; ++p) {
            const Vec2 q = Lerp(a, b, static_cast<float>(p) / 5.0f);
            k.Bar({q.x * r, cab, q.y * r}, {q.x * r, cab + 1.0f, q.y * r}, 0.05f, Wall::Plain, kWhite);
        }
    }
    k.Block(0, top, 0, upper * 2.0f + 0.9f, 0.32f, upper * 2.0f + 0.9f, Wall::Concrete, {1.2f, 1.2f, 1.2f});
    k.Bar({0.8f, top + 0.3f, 0.6f}, {0.8f, top + 5.0f, 0.6f}, 0.09f, Wall::Plain, {0.7f, 0.1f, 0.08f});
    k.Bar({-1.0f, top + 0.3f, -0.5f}, {-1.0f, top + 2.6f, -0.5f}, 0.06f, Wall::Plain, kWhite);
    k.Bar({-1.9f, top + 2.3f, -0.5f}, {-0.1f, top + 2.3f, -0.5f}, 0.05f, Wall::Plain, kWhite);
    // Windows and the entrance of the ground floor
    for (int i = -1; i <= 1; ++i) {
        const float x = static_cast<float>(i) * s.x * 0.29f;
        if (i != 0) k.Window({x, 2.2f, -s.z * 0.5f}, kFrontRight, kFront, 1.5f, 1.4f);
        k.Window({x, 2.2f, s.z * 0.5f}, kBackRight, kBack, 1.5f, 1.4f);
        k.Window({s.x * 0.5f, 2.2f, x}, kSideRight, kSide, 1.5f, 1.4f);
        k.Window({-s.x * 0.5f, 2.2f, x}, kLeftRight, kLeft, 1.5f, 1.4f);
    }
    k.Door({0, 0, -s.z * 0.5f}, kFrontRight, kFront, 1.5f, 2.4f, Wall::Planks, {0.55f, 0.7f, 0.6f});
    for (const float y : {base + 2.0f, base + 4.4f}) {
        k.Window({0, y, -shaft}, kFrontRight, kFront, 0.9f, 1.1f);
        k.Window({shaft, y, 0}, kSideRight, kSide, 0.9f, 1.1f);
    }
}

void BuildWindsock(Kit& k, const Vec3& s) {
    k.Cylinder({0, -0.4f, 0}, {0, s.y, 0}, 0.07f, 8, Wall::Plain, kWhite);
    for (int i = 0; i < 4; ++i) {
        const float a = kPiF * 0.5f * static_cast<float>(i);
        k.Bar({0, 0.9f, 0}, {std::cos(a) * 0.7f, 0, std::sin(a) * 0.7f}, 0.05f, Wall::Plain, kWhite);
    }
    // Tapered cloth tube, moved by the vertex shader. The first coordinate measures the distance from the mast.
    k.motion = 1;
    constexpr int kRings = 15, kSides = 14;
    constexpr float kLength = 3.6f;
    const auto point = [&](int r, int c) {
        const float t = static_cast<float>(r) / kRings, radius = Lerp(0.46f, 0.24f, t), a = 2.0f * kPiF * static_cast<float>(c) / kSides;
        return Vec3{std::cos(a) * radius, s.y - 0.45f + std::sin(a) * radius, 0.12f + t * kLength};
    };
    for (int r = 0; r < kRings; ++r) {
        const Tint tint = (r / 3) % 2 == 0 ? Tint{1.5f, 0.36f, 0.05f} : Tint{1.5f, 1.5f, 1.45f};
        for (int c = 0; c < kSides; ++c) {
            for (const bool inside : {false, true}) {
                uint32_t v[4];
                int n = 0;
                for (const auto& [rr, cc] : {std::pair{r, c}, std::pair{r + 1, c}, std::pair{r + 1, c + 1}, std::pair{r, c + 1}}) {
                    const float a = 2.0f * kPiF * static_cast<float>(cc) / kSides;
                    const Vec3 normal{std::cos(a), std::sin(a), 0.05f};
                    v[n++] = k.Add(point(rr, cc), inside ? -normal : normal, {static_cast<float>(rr) / kRings, static_cast<float>(cc) / kSides}, Wall::Cloth, tint);
                }
                k.Emit(v, inside);
            }
        }
    }
    k.motion = 0;
}

void BuildTruck(Kit& k, const Vec3& s, StructureType type) {
    const float hw = s.x * 0.5f, hl = s.z * 0.5f;
    const Tint olive{0.33f, 0.37f, 0.20f}, canvas{0.80f, 0.80f, 0.62f}, fuel{0.36f, 0.42f, 0.36f};
    const float wheel = type == StructureType::Jeep ? 0.36f : 0.48f;
    if (type == StructureType::Jeep) {
        k.Block(0, 0.42f, 0.0f, s.x, 0.42f, s.z * 0.94f, Wall::Plain, olive);
        k.Block(0, 0.84f, -hl * 0.58f, s.x * 0.80f, 0.20f, s.z * 0.34f, Wall::Plain, olive);
        k.Bar({-hw * 0.86f, 0.84f, -hl * 0.20f}, {-hw * 0.82f, 1.42f, -hl * 0.10f}, 0.05f, Wall::Plain, olive);
        k.Bar({hw * 0.86f, 0.84f, -hl * 0.20f}, {hw * 0.82f, 1.42f, -hl * 0.10f}, 0.05f, Wall::Plain, olive);
        k.Bar({-hw * 0.82f, 1.42f, -hl * 0.10f}, {hw * 0.82f, 1.42f, -hl * 0.10f}, 0.05f, Wall::Plain, olive);
        for (const float x : {-0.42f, 0.42f}) {
            k.Block(x, 0.84f, 0.20f, 0.55f, 0.16f, 0.5f, Wall::Canvas, {0.6f, 0.58f, 0.40f});
            k.Block(x, 0.84f, 0.48f, 0.55f, 0.62f, 0.12f, Wall::Canvas, {0.6f, 0.58f, 0.40f});
        }
        k.Cylinder({-0.1f, 0.95f, hl * 0.98f}, {-0.1f, 0.95f, hl * 1.06f}, 0.34f, 14, Wall::Plain, {0.05f, 0.05f, 0.05f});
    } else {
        // Chassis, hood, cab
        k.Block(0, 0.62f, 0, s.x * 0.62f, 0.24f, s.z * 0.96f, Wall::Plain, {0.08f, 0.08f, 0.08f});
        k.Block(0, 0.86f, -hl * 0.76f, s.x * 0.64f, 0.72f, s.z * 0.20f, Wall::Plain, olive);
        k.Block(0, 0.84f, -hl * 0.42f, s.x * 0.90f, 1.30f, s.z * 0.18f, Wall::Plain, olive);
        k.Box({0, 1.78f, -hl * 0.605f}, {s.x * 0.40f, 0.26f, 0.02f}, Wall::Glazing);
        for (const float side : {-1.0f, 1.0f}) {
            k.Box({side * s.x * 0.452f, 1.74f, -hl * 0.42f}, {0.01f, 0.24f, s.z * 0.06f}, Wall::Glazing);
            k.Block(side * hw * 0.80f, 0.78f, -hl * 0.72f, s.x * 0.18f, 0.10f, s.z * 0.20f, Wall::Plain, olive);
            k.Cylinder({side * hw * 0.55f, 1.14f, -hl * 0.985f}, {side * hw * 0.55f, 1.14f, -hl * 0.94f}, 0.13f, 10, Wall::Plain, {1.2f, 1.2f, 1.0f});
        }
        if (type == StructureType::FuelTruck) {
            k.Revolve({0, 1.72f, -hl * 0.18f}, {0, 0, 1}, {{0, 0}, {0.02f, 0.78f}, {0.20f, 0.92f}, {s.z * 0.55f, 0.92f}, {s.z * 0.57f, 0.78f}, {s.z * 0.59f, 0}}, 20, Wall::Plain, {fuel});
            for (const float z : {0.05f, 0.40f, 0.75f}) k.Revolve({0, 1.72f, hl * z}, {0, 0, 1}, {{0, 0.92f}, {0.01f, 0.95f}, {0.07f, 0.95f}, {0.08f, 0.92f}}, 20, Wall::Plain, {{0.9f, 0.62f, 0.05f}});
            k.Cylinder({0, 2.6f, hl * 0.15f}, {0, 2.82f, hl * 0.15f}, 0.24f, 10, Wall::Plain, fuel);
            k.Block(0, 0.86f, hl * 0.92f, s.x * 0.8f, 0.9f, 0.35f, Wall::Plain, olive);
        } else {
            k.Block(0, 0.86f, hl * 0.34f, s.x, 0.62f, s.z * 0.60f, Wall::Planks, {0.55f, 0.60f, 0.35f});
            // Canvas tilt over hoops
            const float zf = -hl * 0.24f, zb = hl * 0.92f, y = 1.48f, r = hw * 0.98f;
            constexpr int kArc = 8;
            for (int i = 0; i < kArc; ++i) {
                const float a0 = kPiF * static_cast<float>(i) / kArc, a1 = kPiF * static_cast<float>(i + 1) / kArc;
                const auto p = [&](float a, float z) { return Vec3{r * SignPow(std::cos(a)), y + (s.y - y) * std::pow(std::sin(a), 0.7f), z}; };
                k.Quad(p(a0, zb), p(a0, zf), p(a1, zf), p(a1, zb), Wall::Canvas, canvas);
                k.Triangle({0, y, zf}, p(a1, zf), p(a0, zf), {0.5f, 0}, {0.2f, 0.4f}, {0.4f, 0.4f}, {0, 0, -1}, Wall::Canvas, canvas);
                k.Triangle({0, y, zb}, p(a0, zb), p(a1, zb), {0.5f, 0}, {0.2f, 0.4f}, {0.4f, 0.4f}, {0, 0, 1}, Wall::Canvas, {0.5f, 0.5f, 0.38f});
            }
        }
    }
    const float rear = type == StructureType::Jeep ? hl * 0.62f : hl * 0.60f;
    for (const float side : {-1.0f, 1.0f}) {
        k.Wheel({side * (hw - 0.14f), wheel, -hl * 0.68f}, wheel, 0.26f);
        k.Wheel({side * (hw - 0.14f), wheel, rear}, wheel, type == StructureType::Jeep ? 0.24f : 0.42f);
    }
}

void BuildDrums(Kit& k, uint32_t seed) {
    Random random(seed, 3);
    static constexpr Tint kPaint[] = {{0.22f, 0.30f, 0.20f}, {0.50f, 0.10f, 0.05f}, {0.18f, 0.24f, 0.32f}, {0.62f, 0.44f, 0.05f}};
    for (int i = 0; i < 9; ++i) {
        if (random.Chance(0.12f)) continue;
        const float x = -1.2f + 0.68f * static_cast<float>(i % 5) + random.Range(-0.05f, 0.05f), z = -0.5f + 0.72f * static_cast<float>(i / 5) + random.Range(-0.05f, 0.05f);
        const Tint tint = kPaint[random.Next() % 4];
        k.Revolve({x, 0, z}, {0, 1, 0}, {{0, 0.29f}, {0.29f, 0.29f}, {0.30f, 0.305f}, {0.33f, 0.305f}, {0.34f, 0.29f}, {0.60f, 0.29f}, {0.61f, 0.305f}, {0.64f, 0.305f}, {0.65f, 0.29f}, {0.90f, 0.29f}, {0.88f, 0.27f}, {0.88f, 0.0f}},
                  12, Wall::Steel, {tint});
    }
    // One drum lies on its side.
    k.Cylinder({1.0f, 0.30f, 0.9f}, {1.7f, 0.30f, 1.45f}, 0.29f, 12, Wall::Steel, kPaint[seed % 4]);
}

void BuildShed(Kit& k, const Vec3& s, uint32_t seed) {
    const bool sheet = seed % 2 == 0;
    const float eaves = s.y * 0.62f;
    Walls(k, s.x, eaves, s.z, Wall::Planks, sheet ? Tint{0.85f, 0.90f, 0.80f} : Tint{1.0f, 0.92f, 0.80f});
    k.GableRoof(s.x, eaves, s.y, s.z, 0.35f, sheet ? Wall::Corrugated : Wall::Tiles, {0.9f, 0.9f, 0.9f}, Wall::Planks, {0.95f, 0.92f, 0.85f});
    k.Door({0, 0, -s.z * 0.5f}, kFrontRight, kFront, 1.2f, 2.1f, Wall::Planks, {0.45f, 0.55f, 0.50f});
    for (float z = -s.z * 0.5f + 2.0f; z < s.z * 0.5f - 1.0f; z += 3.0f) {
        k.Window({s.x * 0.5f, eaves * 0.56f, z}, kSideRight, kSide, 1.1f, 0.95f);
        k.Window({-s.x * 0.5f, eaves * 0.56f, z}, kLeftRight, kLeft, 1.1f, 0.95f);
    }
    k.Cylinder({s.x * 0.22f, s.y * 0.7f, s.z * 0.2f}, {s.x * 0.22f, s.y + 0.8f, s.z * 0.2f}, 0.11f, 8, Wall::Steel, {0.4f, 0.4f, 0.4f});
}

void BuildWarehouse(Kit& k, const Vec3& s, uint32_t seed) {
    // The long side faces the quay. Several gables stand side by side.
    const int bays = std::max(static_cast<int>(s.x / 17.0f), 2);
    const float bay = s.x / static_cast<float>(bays), eaves = s.y * 0.64f;
    const Tint brick = seed % 3 == 0 ? Tint{1.1f, 0.95f, 0.85f} : (seed % 3 == 1 ? Tint{0.85f, 0.80f, 0.80f} : Tint{1.0f, 1.0f, 1.0f});
    Walls(k, s.x, eaves, s.z, Wall::Brick, brick, 2.0f);
    for (int i = 0; i < bays; ++i) {
        const float x = -s.x * 0.5f + (static_cast<float>(i) + 0.5f) * bay;
        k.GableRoof(bay, eaves, s.y, s.z, 0.12f, (seed + static_cast<uint32_t>(i)) % 4 == 0 ? Wall::Corrugated : Wall::Tiles, {0.85f, 0.80f, 0.78f}, Wall::Brick, brick, x);
        for (const float end : {-1.0f, 1.0f}) {
            const Vec3 right = end < 0 ? kFrontRight : kBackRight, out = end < 0 ? kFront : kBack;
            k.Door({x, 0, end * s.z * 0.5f}, right, out, 4.6f, 4.4f, Wall::Planks, i % 2 == 0 ? Tint{0.35f, 0.62f, 0.55f} : Tint{0.75f, 0.35f, 0.25f});
            for (const float w : {-0.36f, 0.36f}) k.Window({x + w * bay, eaves * 0.55f, end * s.z * 0.5f}, right, out, 1.7f, 2.2f);
            k.Window({x, eaves + (s.y - eaves) * 0.42f, end * s.z * 0.5f}, right, out, 1.5f, 1.5f);
        }
        k.Block(x, s.y - 0.1f, s.z * 0.18f, 1.2f, 0.9f, 1.2f, Wall::Steel, {0.55f, 0.55f, 0.5f});
    }
    for (float z = -s.z * 0.5f + 3.5f; z < s.z * 0.5f - 2.0f; z += 5.0f) {
        k.Window({s.x * 0.5f, eaves * 0.55f, z}, kSideRight, kSide, 1.7f, 2.2f);
        k.Window({-s.x * 0.5f, eaves * 0.55f, z}, kLeftRight, kLeft, 1.7f, 2.2f);
    }
    k.Digit(static_cast<int>(seed % 10), {-bay * 0.5f * (bays % 2 == 0 ? 1.0f : 0.0f), eaves * 0.86f, -s.z * 0.5f}, kFrontRight, kFront, 1.4f, kWhite);
}

/// Four corner posts with diagonal bracing.
void Lattice(Kit& k, const Vec3& a, const Vec3& b, const Vec3& side, const Vec3& up, float width, float taper, int cells, float bar, Tint tint) {
    const auto corner = [&](float t, int c) {
        const float w = width * 0.5f * Lerp(1.0f, taper, t);
        return Lerp(a, b, t) + side * (c == 0 || c == 3 ? -w : w) + up * (c < 2 ? -w : w);
    };
    for (int c = 0; c < 4; ++c) {
        k.Bar(corner(0, c), corner(1, c), bar, Wall::Steel, tint);
        for (int i = 0; i < cells; ++i) {
            const float t0 = static_cast<float>(i) / static_cast<float>(cells), t1 = static_cast<float>(i + 1) / static_cast<float>(cells);
            k.Bar(corner(i % 2 == 0 ? t0 : t1, c), corner(i % 2 == 0 ? t1 : t0, (c + 1) % 4), bar * 0.6f, Wall::Steel, tint);
        }
    }
}

void BuildCrane(Kit& k, const Vec3& s, uint32_t seed) {
    const Tint paint = seed % 2 == 0 ? Tint{0.62f, 0.55f, 0.18f} : Tint{0.45f, 0.55f, 0.58f};
    const float portal = s.y * 0.36f, cab = s.y * 0.50f;
    for (const float x : {-1.0f, 1.0f}) {
        for (const float z : {-1.0f, 1.0f}) {
            k.Bar({x * 2.7f, 0, z * 2.7f}, {x * 1.5f, portal, z * 1.5f}, 0.42f, Wall::Steel, paint);
            k.Block(x * 2.7f, 0, z * 2.7f, 0.9f, 0.5f, 1.4f, Wall::Steel, {0.25f, 0.25f, 0.25f});
        }
        k.Bar({x * 2.7f, 0.6f, -2.7f}, {x * 2.7f, 0.6f, 2.7f}, 0.32f, Wall::Steel, paint);
    }
    k.Block(0, portal, 0, 4.0f, 0.4f, 4.0f, Wall::Steel, paint);
    Lattice(k, {0, portal, 0}, {0, cab, 0}, {1, 0, 0}, {0, 0, 1}, 2.4f, 0.9f, 3, 0.16f, paint);
    k.Block(0, cab, 0.8f, 2.8f, 2.6f, 5.4f, Wall::Corrugated, paint);
    k.Box({0, cab + 1.6f, -1.95f}, {1.1f, 0.7f, 0.05f}, Wall::Glazing);
    k.Block(0, cab + 0.2f, 4.2f, 2.6f, 1.9f, 1.6f, Wall::Concrete, {0.8f, 0.8f, 0.8f});
    const Vec3 foot{0, cab + 1.0f, -1.8f}, tip{0, s.y * 1.02f, -20.5f}, mast{0, s.y * 0.84f, 0.8f};
    Lattice(k, foot, tip, {1, 0, 0}, Normalize(Vec3{0, 20.0f, 12.0f}), 1.5f, 0.45f, 12, 0.11f, paint);
    k.Bar({-0.8f, cab + 2.4f, 1.4f}, mast, 0.18f, Wall::Steel, paint);
    k.Bar({0.8f, cab + 2.4f, 1.4f}, mast, 0.18f, Wall::Steel, paint);
    for (const float x : {-0.3f, 0.3f}) k.Bar(mast + Vec3{x, 0, 0}, tip + Vec3{x, 0, 0}, 0.055f, Wall::Plain, {0.08f, 0.08f, 0.08f});
    k.Bar(tip, tip - Vec3{0, s.y * 0.55f, 0}, 0.055f, Wall::Plain, {0.08f, 0.08f, 0.08f});
    k.Block(0, tip.y - s.y * 0.55f - 0.7f, tip.z, 0.45f, 0.7f, 0.45f, Wall::Plain, {0.75f, 0.52f, 0.05f});
}

void BuildPier(Kit& k, const Vec3& s, uint32_t seed) {
    const float hw = s.x * 0.5f, hl = s.z * 0.5f, deck = s.y;
    const bool concrete = s.x > 15.0f;
    k.Box({0, deck - 0.35f, 0}, {hw, 0.35f, hl}, concrete ? Wall::Concrete : Wall::Planks, concrete ? Tint{0.95f, 0.95f, 0.95f} : Tint{0.9f, 0.88f, 0.85f}, {}, true);
    const float spacing = concrete ? 9.0f : 6.0f;
    for (float z = -hl + 2.0f; z < hl; z += spacing) {
        for (const float x : {-hw + 0.7f, 0.0f, hw - 0.7f}) k.Cylinder({x, -9.0f, z}, {x, deck - 0.6f, z}, concrete ? 0.45f : 0.24f, 8, concrete ? Wall::Concrete : Wall::Planks, {0.55f, 0.52f, 0.46f}, false);
        k.Bar({-hw + 0.5f, deck - 0.85f, z}, {hw - 0.5f, deck - 0.85f, z}, 0.4f, concrete ? Wall::Concrete : Wall::Planks, {0.6f, 0.58f, 0.52f});
    }
    Random random(seed, 9);
    for (float z = -hl + 6.0f; z < hl - 4.0f; z += 14.0f) {
        for (const float side : {-1.0f, 1.0f}) k.Cylinder({side * (hw - 0.5f), deck, z}, {side * (hw - 0.5f), deck + 0.55f, z}, 0.17f, 8, Wall::Plain, {0.12f, 0.12f, 0.12f});
        if (random.Chance(0.6f)) {
            const float x = random.Range(-hw * 0.45f, hw * 0.45f), w = random.Range(1.0f, 2.2f);
            k.Block(x, deck, z + random.Range(2.0f, 8.0f), w, random.Range(0.8f, 1.7f), random.Range(1.0f, 2.4f), Wall::Planks, {random.Range(0.8f, 1.2f), random.Range(0.75f, 1.05f), random.Range(0.6f, 0.9f)});
        }
    }
}

/// Hull with sheer, flared bow and rounded stern, built from sections along the length.
void Hull(Kit& k, float length, float beam, float depth, float draft, float sheer, Tint side, Tint bottom, Tint deck, Wall wall) {
    constexpr int kSections = 24, kSides = 6;
    const auto point = [&](int i, int j, float mirror) {
        const float t = static_cast<float>(i) / kSections, z = Lerp(-0.5f, 0.5f, t) * length;
        const float fore = Saturate((0.24f - t) / 0.24f), aft = Saturate((t - 0.86f) / 0.14f);
        const float v = static_cast<float>(j) / kSides, y = Lerp(-draft, depth + sheer * (fore * fore + 0.35f * aft * aft), v);
        // Fine entry below, more flare toward the deck
        const float widthDeck = std::sqrt(std::max(1.0f - std::pow(fore, 2.2f), 0.0f)) * (1.0f - 0.22f * aft * aft);
        const float widthKeel = std::max(1.0f - std::pow(fore, 1.15f), 0.0f) * (1.0f - 0.85f * aft);
        const float bilge = std::pow(std::min(v * 2.4f, 1.0f), 0.45f);
        const float rake = -fore * 0.045f * length * v;
        return Vec3{mirror * beam * 0.5f * Lerp(widthKeel, widthDeck, v) * bilge, y, z + rake};
    };
    for (const float mirror : {-1.0f, 1.0f}) {
        for (int i = 0; i < kSections; ++i) {
            for (int j = 0; j < kSides; ++j) {
                const Vec3 a = point(i, j, mirror), b = point(i + 1, j, mirror), c = point(i + 1, j + 1, mirror), d = point(i, j + 1, mirror);
                const Tint tint = 0.5f * (a.y + d.y) < 0.8f * depth * 0.10f ? bottom : side;
                if (mirror < 0) k.Quad(a, b, c, d, wall, tint);
                else k.Quad(b, a, d, c, wall, tint);
            }
            // Deck slightly below the bulwark
            const Vec3 a = point(i, kSides, mirror), b = point(i + 1, kSides, mirror), drop{0, -depth * 0.09f, 0}, ia{0, a.y, a.z}, ib{0, b.y, b.z};
            if (mirror < 0) k.Quad(b + drop, ib + drop, ia + drop, a + drop, Wall::Planks, deck);
            else k.Quad(a + drop, ia + drop, ib + drop, b + drop, Wall::Planks, deck);
            if (mirror < 0) k.Quad(b, a, a + drop, b + drop, wall, side);
            else k.Quad(a, b, b + drop, a + drop, wall, side);
        }
        // Transom
        const Vec3 center{0, depth * 0.3f, point(kSections, 0, mirror).z};
        for (int j = 0; j < kSides; ++j) {
            const Vec3 a = point(kSections, j, mirror), b = point(kSections, j + 1, mirror);
            if (mirror < 0) k.Triangle(center, b, a, {0, 0}, {0.2f, 0.2f}, {0.2f, 0}, {0, 0, 1}, wall, side);
            else k.Triangle(center, a, b, {0, 0}, {0.2f, 0}, {0.2f, 0.2f}, {0, 0, 1}, wall, side);
        }
    }
}

void BuildCargoShip(Kit& k, const Vec3& s) {
    const Tint black{0.10f, 0.105f, 0.12f}, red{0.42f, 0.10f, 0.07f}, white{1.35f, 1.33f, 1.26f}, buff{1.05f, 0.72f, 0.32f};
    const float deck = 6.2f;
    Hull(k, s.z, s.x, deck, 5.5f, 3.2f, black, red, {0.85f, 0.75f, 0.62f}, Wall::Steel);
    const float level = deck - 0.55f;
    // Superstructure with two decks, bridge and funnel behind the middle of the ship
    const float zc = s.z * 0.18f;
    k.Block(0, level, zc, s.x * 0.80f, 2.9f, 19.0f, Wall::Plaster, white);
    k.Block(0, level + 2.9f, zc, s.x * 0.72f, 2.7f, 15.0f, Wall::Plaster, white);
    k.Block(0, level + 5.6f, zc - 4.4f, s.x * 0.86f, 2.6f, 5.0f, Wall::Plaster, white);
    k.Box({0, level + 7.2f, zc - 6.95f}, {s.x * 0.40f, 0.5f, 0.04f}, Wall::Glazing);
    k.Block(0, level + 8.2f, zc - 4.4f, s.x * 0.90f, 0.18f, 5.6f, Wall::Planks, {1.1f, 1.0f, 0.9f});
    k.Revolve({0, level + 5.4f, zc + 3.2f}, Normalize(Vec3{0, 1.0f, 0.06f}), {{0, 1.9f}, {5.2f, 1.75f}, {5.3f, 1.80f}, {6.6f, 1.75f}, {6.7f, 1.55f}, {6.4f, 1.2f}}, 18, Wall::Steel, {buff, buff, {0.06f, 0.06f, 0.06f}});
    for (int row = 0; row < 2; ++row) {
        for (float z = zc - 7.5f + static_cast<float>(row); z < zc + 8.0f - static_cast<float>(row) * 2.0f; z += 2.4f) {
            const float x = s.x * (row == 0 ? 0.40f : 0.36f), y = level + 1.6f + static_cast<float>(row) * 2.8f;
            for (const float side : {-1.0f, 1.0f}) k.Box({side * x, y, z}, {0.04f, 0.32f, 0.32f}, Wall::Glazing);
        }
    }
    // Lifeboats and ventilators
    for (const float side : {-1.0f, 1.0f}) {
        for (const float z : {zc - 0.5f, zc + 5.4f}) k.Revolve({side * s.x * 0.40f, level + 6.5f, z - 2.4f}, {0, 0, 1}, {{0, 0}, {0.6f, 0.55f}, {1.6f, 0.80f}, {3.2f, 0.80f}, {4.2f, 0.55f}, {4.8f, 0}}, 10, Wall::Planks, {white});
        for (const float z : {zc - 11.5f, zc + 10.8f}) k.Revolve({side * 2.6f, level, z}, {0, 1, 0}, {{0, 0.32f}, {1.9f, 0.32f}, {2.0f, 0.6f}, {2.5f, 0.6f}, {2.7f, 0.0f}}, 10, Wall::Plain, {white});
    }
    // Hatches, masts and derricks
    for (const float z : {-0.37f, -0.24f, -0.09f, 0.34f}) {
        k.Block(0, level, z * s.z, s.x * 0.48f, 1.1f, 10.0f, Wall::Steel, {0.38f, 0.36f, 0.30f});
        k.Block(0, level + 1.1f, z * s.z, s.x * 0.50f, 0.16f, 10.4f, Wall::Canvas, {0.62f, 0.58f, 0.42f});
    }
    for (const float z : {-0.305f, -0.02f, 0.41f}) {
        const float height = z > 0.3f ? 15.0f : 19.0f, base = z * s.z;
        k.Revolve({0, level, base}, {0, 1, 0}, {{0, 0.42f}, {height * 0.6f, 0.34f}, {height, 0.16f}}, 10, Wall::Plain, {buff});
        k.Block(0, level, base, 3.6f, 2.2f, 2.0f, Wall::Plaster, white);
        k.Bar({-2.4f, level + height * 0.58f, base}, {2.4f, level + height * 0.58f, base}, 0.24f, Wall::Plain, buff);
        for (const float side : {-1.0f, 1.0f}) {
            for (const float along : {-1.0f, 1.0f}) {
                const Vec3 foot{side * 1.5f, level + 2.4f, base + along * 0.6f}, head{side * 2.2f, level + height * 0.52f, base + along * 9.6f};
                k.Bar(foot, head, 0.20f, Wall::Plain, buff);
                k.Bar(head, {side * 2.2f, level + height * 0.58f, base}, 0.05f, Wall::Plain, {0.1f, 0.1f, 0.1f});
            }
            k.Bar({0, level + height * 0.95f, base}, {side * s.x * 0.45f, level + 0.6f, base + 2.0f}, 0.045f, Wall::Plain, {0.1f, 0.1f, 0.1f});
        }
    }
    // Railing along the bow
    for (const float side : {-1.0f, 1.0f}) k.Bar({side * s.x * 0.30f, deck + 2.4f, -s.z * 0.42f}, {side * 0.6f, deck + 4.1f, -s.z * 0.525f}, 0.06f, Wall::Plain, white);
    k.Bar({0, deck + 3.0f, -s.z * 0.50f}, {0, deck + 7.0f, -s.z * 0.50f}, 0.08f, Wall::Plain, white);
}

void BuildFishingBoat(Kit& k, const Vec3& s, uint32_t seed) {
    Random random(seed, 13);
    k.motion = 2 + seed % 6;
    static constexpr Tint kPaint[] = {{0.10f, 0.20f, 0.42f}, {0.12f, 0.34f, 0.24f}, {0.52f, 0.10f, 0.07f}, {1.2f, 1.18f, 1.1f}, {0.16f, 0.17f, 0.19f}};
    const Tint hull = kPaint[random.Next() % 5], white{1.3f, 1.28f, 1.2f};
    const float free = s.z * 0.115f;
    Hull(k, s.z, s.x, free, 0.7f, s.z * 0.07f, hull, {0.40f, 0.10f, 0.07f}, {1.0f, 0.88f, 0.70f}, Wall::Planks);
    const bool aft = random.Chance(0.5f);
    const float z = aft ? s.z * 0.20f : -s.z * 0.12f, deck = free * 0.9f;
    k.Block(0, deck, z, s.x * 0.52f, 1.75f, s.z * 0.18f, Wall::Plaster, white);
    k.Block(0, deck + 1.75f, z, s.x * 0.60f, 0.10f, s.z * 0.21f, Wall::Planks, hull);
    k.Box({0, deck + 1.25f, z - s.z * 0.091f}, {s.x * 0.22f, 0.28f, 0.03f}, Wall::Glazing);
    for (const float side : {-1.0f, 1.0f}) k.Box({side * s.x * 0.262f, deck + 1.25f, z}, {0.03f, 0.26f, s.z * 0.055f}, Wall::Glazing);
    const float mast = z + (aft ? -s.z * 0.26f : s.z * 0.20f);
    k.Bar({0, deck, mast}, {0, s.y, mast}, 0.13f, Wall::Planks, {1.0f, 0.8f, 0.5f});
    k.Bar({0, deck + 1.1f, mast}, {0, s.y * 0.72f, mast + (aft ? -1.0f : 1.0f) * s.z * 0.25f}, 0.10f, Wall::Planks, {1.0f, 0.8f, 0.5f});
    k.Bar({0, s.y, mast}, {0, free + s.z * 0.06f, -s.z * 0.48f}, 0.03f, Wall::Plain, {0.1f, 0.1f, 0.1f});
    k.Bar({0, s.y, mast}, {0, free + 0.4f, s.z * 0.47f}, 0.03f, Wall::Plain, {0.1f, 0.1f, 0.1f});
    k.Block(s.x * 0.12f, deck, mast + 0.9f, 0.9f, 0.5f, 1.3f, Wall::Planks, {0.9f, 0.7f, 0.4f});
}

void BuildLighthouse(Kit& k, const Vec3& s) {
    const Tint white{1.55f, 1.54f, 1.50f}, red{0.86f, 0.09f, 0.06f};
    const float body = s.y * 0.76f, r0 = s.x * 0.5f, r1 = s.x * 0.33f;
    const auto radius = [&](float t) { return Lerp(r0, r1, std::pow(t, 0.85f)); };
    std::vector<Vec2> profile{{-1.5f, r0}};
    constexpr int kRings = 15;
    for (int i = 0; i <= kRings; ++i) {
        const float t = static_cast<float>(i) / kRings;
        profile.push_back({body * t, radius(t)});
    }
    // The first entry belongs to the foundation, band i spans ring i to ring i + 1.
    std::vector<Tint> bands{white};
    for (int i = 0; i < kRings; ++i) bands.push_back((i >= 4 && i < 7) || (i >= 10 && i < 13) ? red : white);
    k.Revolve({}, {0, 1, 0}, profile, 28, Wall::Plaster, bands);
    k.Revolve({}, {0, 1, 0}, {{-1.0f, r0 + 1.5f}, {0.35f, r0 + 1.5f}, {0.35f, r0 - 0.2f}}, 28, Wall::Concrete, {kNone});
    // Gallery with railing
    k.Revolve({0, body, 0}, {0, 1, 0}, {{-0.8f, r1}, {0.0f, r1 + 1.15f}, {0.30f, r1 + 1.15f}, {0.30f, 0.0f}}, 28, Wall::Plaster, {white});
    constexpr int kPosts = 16;
    for (int i = 0; i < kPosts; ++i) {
        const float a0 = 2.0f * kPiF * static_cast<float>(i) / kPosts, a1 = 2.0f * kPiF * static_cast<float>(i + 1) / kPosts, r = r1 + 1.05f;
        const Vec3 p0{std::cos(a0) * r, body + 0.3f, std::sin(a0) * r}, p1{std::cos(a1) * r, body + 0.3f, std::sin(a1) * r};
        k.Bar(p0, p0 + Vec3{0, 1.1f, 0}, 0.06f, Wall::Plain, white);
        k.Bar(p0 + Vec3{0, 1.1f, 0}, p1 + Vec3{0, 1.1f, 0}, 0.06f, Wall::Plain, white);
        k.Bar(p0 + Vec3{0, 0.55f, 0}, p1 + Vec3{0, 0.55f, 0}, 0.045f, Wall::Plain, white);
    }
    // Lantern room, lamp and roof
    const float lantern = body + 0.3f, glass = s.y * 0.13f, rl = r1 * 0.82f;
    k.Revolve({0, lantern, 0}, {0, 1, 0}, {{0, rl}, {0.8f, rl}}, 12, Wall::Plaster, {white});
    k.Revolve({0, lantern + 0.8f, 0}, {0, 1, 0}, {{0, rl * 0.98f}, {glass, rl * 0.98f}}, 12, Wall::Glazing, {kNone}, false);
    k.Revolve({0, lantern + 1.2f, 0}, {0, 1, 0}, {{0, 0.0f}, {0.1f, 0.45f}, {1.0f, 0.62f}, {1.9f, 0.45f}, {2.0f, 0.0f}}, 14, Wall::Lamp, {{1.6f, 1.45f, 1.1f}});
    for (int i = 0; i < 12; ++i) {
        const float a = 2.0f * kPiF * static_cast<float>(i) / 12.0f;
        const Vec3 p{std::cos(a) * rl, lantern + 0.8f, std::sin(a) * rl};
        k.Bar(p, p + Vec3{0, glass, 0}, 0.07f, Wall::Plain, red);
    }
    k.Revolve({0, lantern + 0.8f + glass, 0}, {0, 1, 0}, {{0, rl + 0.45f}, {0.18f, rl + 0.45f}, {0.9f, rl * 0.72f}, {1.6f, rl * 0.28f}, {1.75f, 0.20f}, {2.3f, 0.22f}, {2.5f, 0.0f}}, 20, Wall::Steel, {red});
    k.Bar({0, lantern + glass + 3.1f, 0}, {0, s.y + 2.4f, 0}, 0.05f, Wall::Plain, {0.1f, 0.1f, 0.1f});
    k.Door({0, 0.35f, -r0 + 0.02f}, kFrontRight, kFront, 1.3f, 2.4f, Wall::Planks, {0.20f, 0.42f, 0.40f});
    for (const float t : {0.22f, 0.56f, 0.90f}) k.Window({0, body * t, -radius(t) - 0.02f}, kFrontRight, kFront, 0.7f, 1.2f);
}

void BuildHouse(Kit& k, const Vec3& s, uint32_t seed, bool keeper) {
    Random random(seed, 17);
    const float eaves = s.y * 0.56f, hx = s.x * 0.5f, hz = s.z * 0.5f;
    static constexpr Tint kPaint[] = {{1.35f, 1.32f, 1.22f}, {1.30f, 1.18f, 0.92f}, {1.05f, 1.02f, 0.98f}, {1.28f, 1.05f, 0.90f}};
    const bool brick = !keeper && random.Chance(0.3f);
    const Wall wall = brick ? Wall::Brick : Wall::Plaster;
    const Tint paint = brick ? Tint{1.05f, 1.0f, 0.95f} : (keeper ? kPaint[0] : kPaint[random.Next() % 4]);
    const Tint roof{random.Range(0.75f, 1.1f), random.Range(0.72f, 0.95f), random.Range(0.70f, 0.90f)};
    Walls(k, s.x, eaves, s.z, wall, paint, 2.0f);
    k.Box({0, 0.1f, 0}, {hx + 0.08f, 0.45f, hz + 0.08f}, Wall::Armor, {1.0f, 1.0f, 1.0f});
    k.GableRoof(s.z, eaves, s.y, s.x, 0.45f, Wall::Tiles, roof, wall, paint, 0.0f, 0.0f);
    k.Block(hx * 0.55f, eaves, 0.35f, 0.75f, s.y - eaves + 1.1f, 0.95f, Wall::Brick, {0.9f, 0.85f, 0.8f});
    const Tint shutters[] = {{0.20f, 0.36f, 0.32f}, {0.18f, 0.28f, 0.45f}, {0.45f, 0.16f, 0.10f}};
    const Tint shutter = shutters[random.Next() % 3];
    const auto window = [&](const Vec3& at, const Vec3& right, const Vec3& out) {
        k.Window(at, right, out, 1.0f, 1.25f);
        for (const float side : {-1.0f, 1.0f}) k.Door(at + right * (side * 0.82f) - Vec3{0, 0.66f, 0}, right, out, 0.42f, 1.32f, Wall::Planks, shutter);
    };
    for (const float t : {-0.62f, 0.62f}) {
        window({t * hx, eaves * 0.52f, -hz}, kFrontRight, kFront);
        window({t * hx, eaves * 0.52f, hz}, kBackRight, kBack);
    }
    window({0, eaves * 0.52f, hz}, kBackRight, kBack);
    window({hx, eaves * 0.52f, 0}, kSideRight, kSide);
    window({-hx, eaves * 0.52f, 0}, kLeftRight, kLeft);
    k.Window({hx, eaves + (s.y - eaves) * 0.35f, 0}, kSideRight, kSide, 0.8f, 0.9f);
    k.Window({-hx, eaves + (s.y - eaves) * 0.35f, 0}, kLeftRight, kLeft, 0.8f, 0.9f);
    k.Door({0, 0.2f, -hz}, kFrontRight, kFront, 1.05f, 2.1f, Wall::Planks, shutter);
    k.Block(0, -0.4f, -hz - 0.5f, 1.7f, 0.6f, 1.0f, Wall::Concrete);
    if (random.Chance(0.55f)) {
        // Lean-to at the back
        const float w = s.x * 0.5f;
        k.Block(-hx + w * 0.5f, -1.0f, hz + 1.3f, w, 3.1f, 2.6f, wall, paint);
        k.Quad({-hx - 0.2f, 2.05f, hz + 2.9f}, {-hx + w + 0.2f, 2.05f, hz + 2.9f}, {-hx + w + 0.2f, 3.15f, hz - 0.05f}, {-hx - 0.2f, 3.15f, hz - 0.05f}, Wall::Tiles, roof);
    }
}

void BuildChurch(Kit& k, const Vec3& s) {
    const Tint stone{1.0f, 0.97f, 0.90f};
    const float eaves = s.y * 0.26f, ridge = s.y * 0.46f, tower = s.x * 0.30f, zt = -s.z * 0.5f;
    k.Box({0, (eaves - 2.0f) * 0.5f, 2.0f}, {s.x * 0.5f, (eaves + 2.0f) * 0.5f, s.z * 0.5f}, Wall::Armor, stone);
    k.GableRoof(s.x, eaves, ridge, s.z, 0.35f, Wall::Tiles, {0.62f, 0.66f, 0.70f}, Wall::Armor, stone, 0.0f, 2.0f);
    k.Box({0, s.y * 0.29f, zt}, {tower, s.y * 0.35f, tower}, Wall::Armor, stone);
    const float top = s.y * 0.64f;
    for (const auto& [right, out] : {std::pair{kFrontRight, kFront}, std::pair{kBackRight, kBack}, std::pair{kSideRight, kSide}, std::pair{kLeftRight, kLeft}}) {
        k.Door(Vec3{0, top - 3.2f, zt} + out * tower, right, out, 1.3f, 2.2f, Wall::Plain, {0.05f, 0.05f, 0.05f});
    }
    const Vec3 tip{0, s.y, zt};
    const float r = tower + 0.3f;
    const Vec2 corners[] = {{-1, 1}, {1, 1}, {1, -1}, {-1, -1}};
    for (int i = 0; i < 4; ++i) {
        const Vec3 a{corners[i].x * r, top, zt + corners[i].y * r}, b{corners[(i + 1) % 4].x * r, top, zt + corners[(i + 1) % 4].y * r};
        const Vec3 n = Normalize(Cross(b - a, tip - a));
        k.Triangle(a, b, tip, {0, 0}, {1.6f, 0}, {0.8f, -2.6f}, n, Wall::Tiles, {0.55f, 0.60f, 0.66f});
    }
    for (int i = 0; i < 4; ++i) {
        const float z = 2.0f - s.z * 0.34f + static_cast<float>(i) * s.z * 0.23f;
        for (const float side : {-1.0f, 1.0f}) {
            k.Window({side * s.x * 0.5f, eaves * 0.55f, z}, side > 0 ? kSideRight : kLeftRight, side > 0 ? kSide : kLeft, 0.9f, 3.0f, stone);
            k.Block(side * (s.x * 0.5f + 0.3f), -1.0f, z + s.z * 0.115f, 0.7f, eaves * 0.8f + 1.0f, 0.8f, Wall::Armor, stone);
        }
    }
    k.Door({0, 0, zt - tower}, kFrontRight, kFront, 2.0f, 3.2f, Wall::Planks, {0.5f, 0.36f, 0.24f});
}

void BuildBarn(Kit& k, const Vec3& s, uint32_t seed) {
    const Tint paint = seed % 2 == 0 ? Tint{0.95f, 0.42f, 0.32f} : Tint{0.9f, 0.85f, 0.78f};
    const float eaves = s.y * 0.52f;
    Walls(k, s.x, eaves, s.z, Wall::Planks, paint, 2.0f);
    k.Box({0, 0.0f, 0}, {s.x * 0.5f + 0.1f, 0.5f, s.z * 0.5f + 0.1f}, Wall::Armor);
    k.GableRoof(s.x, eaves, s.y, s.z, 0.5f, seed % 3 == 0 ? Wall::Corrugated : Wall::Tiles, {0.85f, 0.80f, 0.76f}, Wall::Planks, paint);
    k.Door({0, 0.2f, -s.z * 0.5f}, kFrontRight, kFront, 4.0f, 3.9f, Wall::Planks, {0.55f, 0.42f, 0.32f});
    k.Door({0, 0.2f, s.z * 0.5f}, kBackRight, kBack, 4.0f, 3.9f, Wall::Planks, {0.55f, 0.42f, 0.32f});
    k.Door({0, eaves + 0.6f, -s.z * 0.5f}, kFrontRight, kFront, 1.4f, 1.6f, Wall::Plain, {0.05f, 0.05f, 0.05f});
    for (float z = -s.z * 0.5f + 3.0f; z < s.z * 0.5f - 1.0f; z += 4.5f) {
        k.Window({s.x * 0.5f, eaves * 0.6f, z}, kSideRight, kSide, 0.9f, 0.8f);
        k.Window({-s.x * 0.5f, eaves * 0.6f, z}, kLeftRight, kLeft, 0.9f, 0.8f);
    }
}

void BuildBoard(Kit& k, const Vec3& s) {
    const float hw = s.x * 0.5f, hl = s.z * 0.5f;
    k.Quad({-hw, -0.1f, hl}, {-hw, -0.1f, -hl}, {0, s.y, -hl}, {0, s.y, hl}, Wall::Plain, {1.4f, 1.4f, 1.35f});
    k.Quad({hw, -0.1f, -hl}, {hw, -0.1f, hl}, {0, s.y, hl}, {0, s.y, -hl}, Wall::Plain, {1.4f, 1.4f, 1.35f});
    for (const float end : {-1.0f, 1.0f}) k.Triangle({-end * hw, -0.1f, end * hl}, {end * hw, -0.1f, end * hl}, {0, s.y, end * hl}, {0, 0}, {0.2f, 0}, {0.1f, 0.1f}, {0, 0, end}, Wall::Plain, {0.9f, 0.45f, 0.08f});
}

void BuildStructure(Kit& k, const Structure& s) {
    switch (s.type) {
    case StructureType::Hangar: BuildHangar(k, s.size, static_cast<int>(s.seed) - 9); break;
    case StructureType::ControlTower: BuildTower(k, s.size); break;
    case StructureType::Windsock: BuildWindsock(k, s.size); break;
    case StructureType::FuelTruck:
    case StructureType::CargoTruck:
    case StructureType::Jeep: BuildTruck(k, s.size, s.type); break;
    case StructureType::FuelDrums: BuildDrums(k, s.seed); break;
    case StructureType::Shed: BuildShed(k, s.size, s.seed); break;
    case StructureType::Warehouse: BuildWarehouse(k, s.size, s.seed); break;
    case StructureType::Crane: BuildCrane(k, s.size, s.seed); break;
    case StructureType::Pier: BuildPier(k, s.size, s.seed); break;
    case StructureType::CargoShip: BuildCargoShip(k, s.size); break;
    case StructureType::FishingBoat: BuildFishingBoat(k, s.size, s.seed); break;
    case StructureType::Lighthouse: BuildLighthouse(k, s.size); break;
    case StructureType::KeeperHouse: BuildHouse(k, s.size, s.seed, true); break;
    case StructureType::House: BuildHouse(k, s.size, s.seed, false); break;
    case StructureType::Church: BuildChurch(k, s.size); break;
    case StructureType::Barn: BuildBarn(k, s.size, s.seed); break;
    case StructureType::RunwayBoard: BuildBoard(k, s.size); break;
    case StructureType::Count: break;
    }
}

/// Irregular armor stones along both flanks of a breakwater, a concrete walkway and a beacon at its head.
void BuildBreakwater(SceneryMesh& mesh, std::span<const Vec2> line, bool redBeacon) {
    Structure ground;       // Identity frame: local coordinates are world coordinates
    Random random(kWorldSeed, redBeacon ? 71u : 72u);
    const auto world = [](Vec2 p, float y) { return Vec3{p.x, y, -p.y}; };
    constexpr size_t kChunk = 24;
    for (size_t first = 0; first + 1 < line.size(); first += kChunk) {
        SceneryBatch batch;
        batch.firstIndex = static_cast<uint32_t>(mesh.indices.size());
        const size_t firstVertex = mesh.vertices.size();
        Kit k(mesh, ground);
        for (size_t i = first; i < std::min(first + kChunk, line.size() - 1); ++i) {
            const Vec2 a = line[i], b = line[i + 1], along = Normalize(b - a), across{along.y, -along.x};
            const float crest = geo::kBreakwaterCrest;
            k.Quad(world(a - across * 1.7f, crest + 0.28f), world(a + across * 1.7f, crest + 0.28f), world(b + across * 1.7f, crest + 0.28f), world(b - across * 1.7f, crest + 0.28f), Wall::Concrete, {1.05f, 1.03f, 0.98f}, {0.0f, static_cast<float>(i) * 6.0f});
            k.Quad(world(a + across * 1.7f, crest - 1.0f), world(b + across * 1.7f, crest - 1.0f), world(b + across * 1.7f, crest + 0.28f), world(a + across * 1.7f, crest + 0.28f), Wall::Concrete);
            k.Quad(world(b - across * 1.7f, crest - 1.0f), world(a - across * 1.7f, crest - 1.0f), world(a - across * 1.7f, crest + 0.28f), world(b - across * 1.7f, crest + 0.28f), Wall::Concrete);
            for (int s = 0; s < 3; ++s) {
                for (const float side : {-1.0f, 1.0f}) {
                    for (int row = 0; row < 4; ++row) {
                        const float offset = 2.9f + static_cast<float>(row) * 2.1f + random.Range(-0.5f, 0.5f);
                        const Vec2 at = Lerp(a, b, (static_cast<float>(s) + random.Range(0.1f, 0.9f)) / 3.0f) + across * (side * offset);
                        const float y = crest + 0.05f - 0.60f * std::max(offset - 5.0f, 0.0f) + random.Range(-0.35f, 0.25f), size = random.Range(0.75f, 1.45f);
                        const Quat q = Quat::FromRotationVector({random.Range(-0.7f, 0.7f), random.Range(-3.1f, 3.1f), random.Range(-0.7f, 0.7f)});
                        // Eight displaced corners give every stone its own shape.
                        Vec3 c[8];
                        for (int n = 0; n < 8; ++n) {
                            const Vec3 corner{(n & 1) != 0 ? 1.0f : -1.0f, (n & 2) != 0 ? 0.72f : -0.72f, (n & 4) != 0 ? 1.0f : -1.0f};
                            c[n] = world(at, y) + q.Rotate(corner * (size * random.Range(0.68f, 1.0f)));
                        }
                        const float tone = random.Range(0.75f, 1.2f), wet = Lerp(0.45f, 1.0f, SmoothStep(0.4f, 1.8f, y));
                        const Tint tint{tone * wet, tone * wet * 0.98f, tone * wet * 0.94f};
                        static constexpr int kFaces[6][4] = {{4, 5, 7, 6}, {1, 0, 2, 3}, {5, 1, 3, 7}, {0, 4, 6, 2}, {6, 7, 3, 2}, {0, 1, 5, 4}};
                        const Vec2 shift{random.Range(0.0f, 9.0f), random.Range(0.0f, 9.0f)};
                        for (const auto& face : kFaces) k.Quad(c[face[0]], c[face[1]], c[face[2]], c[face[3]], Wall::Concrete, {tint.r * 0.78f, tint.g * 0.76f, tint.b * 0.72f}, shift);
                    }
                }
            }
        }
        if (first + kChunk + 1 >= line.size()) {
            const Vec3 head = world(line.back(), geo::kBreakwaterCrest);
            const Tint paint = redBeacon ? Tint{0.95f, 0.10f, 0.07f} : Tint{0.10f, 0.55f, 0.26f};
            k.Revolve(head, {0, 1, 0}, {{0, 2.6f}, {0.5f, 2.6f}, {0.5f, 1.2f}, {5.6f, 0.75f}, {5.7f, 1.15f}, {5.95f, 1.15f}, {5.95f, 0.0f}}, 14, Wall::Plaster, {{1.2f, 1.2f, 1.15f}, {1.2f, 1.2f, 1.15f}, paint});
            k.Revolve(head + Vec3{0, 5.95f, 0}, {0, 1, 0}, {{0, 0.34f}, {0.7f, 0.34f}, {0.95f, 0.05f}}, 10, Wall::Lamp, {redBeacon ? Tint{1.6f, 0.3f, 0.2f} : Tint{0.3f, 1.5f, 0.6f}});
        }
        for (size_t v = firstVertex; v < mesh.vertices.size(); ++v) {
            const Vec3& p = mesh.vertices[v].position;
            batch.lo = {std::min(batch.lo.x, p.x), std::min(batch.lo.y, p.y), std::min(batch.lo.z, p.z)};
            batch.hi = {std::max(batch.hi.x, p.x), std::max(batch.hi.y, p.y), std::max(batch.hi.z, p.z)};
        }
        batch.indexCount = static_cast<uint32_t>(mesh.indices.size()) - batch.firstIndex;
        batch.reach = 6000.0f;
        mesh.batches.push_back(batch);
    }
}

}  // namespace

SceneryMesh BuildSceneryMesh(const Scenery& scenery) {
    SceneryMesh mesh;
    // Neighboring structures share a batch.
    std::vector<const Structure*> order;
    for (const Structure& s : scenery.Structures()) order.push_back(&s);
    const auto key = [](const Structure& s) {
        const bool small = s.size.x * s.size.y < 12.0f;
        return std::array<int, 3>{small ? 1 : 0, static_cast<int>(std::floor(s.position.x / 420.0)), static_cast<int>(std::floor(s.position.z / 420.0))};
    };
    std::stable_sort(order.begin(), order.end(), [&](const Structure* a, const Structure* b) { return key(*a) < key(*b); });
    for (size_t i = 0; i < order.size();) {
        SceneryBatch batch;
        batch.firstIndex = static_cast<uint32_t>(mesh.indices.size());
        const auto group = key(*order[i]);
        const size_t firstVertex = mesh.vertices.size();
        float largest = 0.0f;
        for (; i < order.size() && key(*order[i]) == group; ++i) {
            Kit kit(mesh, *order[i]);
            BuildStructure(kit, *order[i]);
            largest = std::max({largest, order[i]->size.x, order[i]->size.y, order[i]->size.z});
        }
        for (size_t v = firstVertex; v < mesh.vertices.size(); ++v) {
            const Vec3& p = mesh.vertices[v].position;
            batch.lo = {std::min(batch.lo.x, p.x), std::min(batch.lo.y, p.y), std::min(batch.lo.z, p.z)};
            batch.hi = {std::max(batch.hi.x, p.x), std::max(batch.hi.y, p.y), std::max(batch.hi.z, p.z)};
        }
        batch.indexCount = static_cast<uint32_t>(mesh.indices.size()) - batch.firstIndex;
        batch.reach = std::max(largest * 700.0f, 900.0f);
        mesh.batches.push_back(batch);
    }
    BuildBreakwater(mesh, geo::NorthBreakwater(), true);
    BuildBreakwater(mesh, geo::SouthBreakwater(), false);
    return mesh;
}

}  // namespace bw
