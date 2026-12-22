#include "world/geography.h"

#include <array>

namespace bw::geo {
namespace {

constexpr float kFieldAngle = 0.31f;
constexpr float kFieldLengthU = 150.0f;
constexpr float kFieldLengthV = 104.0f;

Vec2 FieldWarp(Vec2 p) {
    return {0.24f * std::sin(p.y * 0.0033f + 1.3f) + 0.10f * std::sin(p.x * 0.0061f + p.y * 0.0022f),
            0.22f * std::sin(p.x * 0.0037f + 0.4f) + 0.12f * std::sin(p.y * 0.0053f - p.x * 0.0017f + 2.0f)};
}

Road MakeRoad(std::initializer_list<Vec2> control, float width, bool paved) {
    const std::vector<Vec2> points(control);
    return {SampleSpline(points, false, 9.0f), width, paved};
}

}  // namespace

std::vector<Vec2> SampleSpline(std::span<const Vec2> control, bool closed, float spacing) {
    std::vector<Vec2> out;
    const int n = static_cast<int>(control.size());
    const auto at = [&](int i) {
        return closed ? control[static_cast<size_t>((i % n + n) % n)] : control[static_cast<size_t>(std::clamp(i, 0, n - 1))];
    };
    const int segments = closed ? n : n - 1;
    for (int i = 0; i < segments; ++i) {
        const Vec2 p0 = at(i - 1), p1 = at(i), p2 = at(i + 1), p3 = at(i + 2);
        const int steps = std::max(1, static_cast<int>(Length(p2 - p1) / spacing));
        for (int s = 0; s < steps; ++s) {
            const float t = static_cast<float>(s) / static_cast<float>(steps), t2 = t * t, t3 = t2 * t;
            out.push_back((p1 * 2.0f + (p2 - p0) * t + (p0 * 2.0f - p1 * 5.0f + p2 * 4.0f - p3) * t2 +
                           (p1 * 3.0f - p0 - p2 * 3.0f + p3) * t3) * 0.5f);
        }
    }
    if (!closed) out.push_back(control.back());
    return out;
}

float DistanceToPolyline(std::span<const Vec2> line, Vec2 p, float* along) {
    float best = 1e30f, bestAlong = 0.0f;
    for (size_t i = 0; i + 1 < line.size(); ++i) {
        const Vec2 a = line[i], d = line[i + 1] - a;
        const float t = Saturate(Dot(p - a, d) / std::max(Dot(d, d), 1e-6f));
        const Vec2 q = p - (a + d * t);
        const float distance = Dot(q, q);
        if (distance < best) {
            best = distance;
            bestAlong = (static_cast<float>(i) + t) / static_cast<float>(line.size() - 1);
        }
    }
    if (along) *along = bestAlong;
    return std::sqrt(best);
}

const std::vector<Road>& Roads() {
    static const std::vector<Road> roads = {
        // Airfield access road from the hangars to the harbor.
        MakeRoad({{-330, -330}, {-470, -260}, {-640, -60}, {-780, 260}, {-960, 640}, {-1230, 980}, {-1560, 1240},
                  {-1880, 1520}, {-2060, 1900}, {-2010, 2210}, {-1960, 2600}, {-1965, 2960}}, 6.5f, true),
        // Winding road to the lighthouse.
        MakeRoad({{240, 975}, {330, 930}, {450, 960}, {560, 1060}, {640, 1180}, {760, 1220}, {850, 1165}, {960, 1190},
                  {1010, 1290}, {960, 1390}, {1010, 1470}, {1105, 1462}}, 4.5f, false),
        // Perimeter track connecting the lighthouse road with the hangars south of the strip.
        MakeRoad({{240, 975}, {300, 700}, {330, 200}, {320, -400}, {290, -900}, {120, -1080}, {-150, -1090},
                  {-330, -900}, {-350, -600}, {-330, -330}}, 4.0f, false),
        // South loop of the home island.
        MakeRoad({{-640, -60}, {-900, -480}, {-1180, -900}, {-1150, -1450}, {-700, -1800}, {-100, -1890}, {520, -1720},
                  {980, -1250}, {1150, -700}, {1020, -150}, {760, 260}, {560, 640}, {450, 960}}, 4.5f, false),
        // North Island: coast to village to northern beach.
        MakeRoad({{-330, 5120}, {-350, 5260}, {-400, 5430}, {-420, 5640}, {-470, 5900}, {-610, 6200}, {-700, 6550},
                  {-640, 6900}, {-480, 7200}, {-330, 7480}}, 5.0f, false),
        // North Island: valley road to the western farms.
        MakeRoad({{-420, 5640}, {-640, 5610}, {-880, 5720}, {-1100, 5950}, {-1230, 6250}, {-1190, 6600}, {-960, 6850},
                  {-640, 6900}}, 4.5f, false),
        // North Island: road climbing toward the ridge.
        MakeRoad({{-420, 5640}, {-160, 5700}, {80, 5830}, {240, 6040}, {470, 6100}, {620, 6280}, {560, 6480}, {700, 6620},
                  {860, 6560}}, 4.5f, false),
    };
    return roads;
}

std::span<const Vec2> NorthBreakwater() {
    static const std::vector<Vec2> line = SampleSpline(
        std::array<Vec2, 5>{Vec2{-1790, 3010}, {-1560, 3030}, {-1330, 2985}, {-1190, 2880}, {-1140, 2765}}, false, 6.0f);
    return line;
}

std::span<const Vec2> SouthBreakwater() {
    static const std::vector<Vec2> line = SampleSpline(
        std::array<Vec2, 5>{Vec2{-1560, 2065}, {-1400, 2135}, {-1260, 2220}, {-1165, 2335}, {-1130, 2455}}, false, 6.0f);
    return line;
}

Vec2 FieldGrid(Vec2 p) {
    const float c = std::cos(kFieldAngle), s = std::sin(kFieldAngle);
    const Vec2 warp = FieldWarp(p);
    return {(p.x * c + p.y * s) / kFieldLengthU + warp.x, (-p.x * s + p.y * c) / kFieldLengthV + warp.y};
}

Vec2 FieldGridInverse(Vec2 grid) {
    const float c = std::cos(kFieldAngle), s = std::sin(kFieldAngle);
    Vec2 p{};
    for (int i = 0; i < 24; ++i) {
        const Vec2 warp = FieldWarp(p);
        const float a = (grid.x - warp.x) * kFieldLengthU, b = (grid.y - warp.y) * kFieldLengthV;
        p = {a * c - b * s, a * s + b * c};
    }
    return p;
}

}  // namespace bw::geo
