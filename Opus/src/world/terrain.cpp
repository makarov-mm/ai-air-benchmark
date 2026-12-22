#include "world/terrain.h"

#include <array>
#include <limits>

#include "core/noise.h"
#include "core/parallel.h"
#include "world/geography.h"

namespace bw {
namespace {

constexpr uint32_t kSeed = kWorldSeed;

/// Signed distance to a smooth coastline sampled on a small grid. Positive values lie inland.
class CoastField {
public:
    CoastField(std::span<const Vec2> outline, Vec2 lo, Vec2 hi) : lo_(lo), hi_(hi) {
        const std::vector<Vec2> loop = geo::SampleSpline(outline, true, 40.0f);
        nx_ = static_cast<int>((hi.x - lo.x) / kCell) + 1;
        ny_ = static_cast<int>((hi.y - lo.y) / kCell) + 1;
        values_.resize(static_cast<size_t>(nx_) * static_cast<size_t>(ny_));
        ParallelFor(ny_, 4, [&](int begin, int end) {
            for (int y = begin; y < end; ++y) {
                for (int x = 0; x < nx_; ++x) values_[Index(x, y)] = Evaluate(loop, {lo.x + static_cast<float>(x) * kCell, lo.y + static_cast<float>(y) * kCell});
            }
        });
    }
    bool Covers(Vec2 p) const { return p.x > lo_.x && p.y > lo_.y && p.x < hi_.x && p.y < hi_.y; }

    /// Cubic B-spline reconstruction, smooth in value and slope.
    float Sample(Vec2 p) const {
        const float gx = (p.x - lo_.x) / kCell, gy = (p.y - lo_.y) / kCell;
        const int ix = static_cast<int>(std::floor(gx)), iy = static_cast<int>(std::floor(gy));
        const std::array<float, 4> wx = Weights(gx - static_cast<float>(ix)), wy = Weights(gy - static_cast<float>(iy));
        float sum = 0.0f;
        for (int j = 0; j < 4; ++j) {
            for (int i = 0; i < 4; ++i) {
                sum += values_[Index(std::clamp(ix + i - 1, 0, nx_ - 1), std::clamp(iy + j - 1, 0, ny_ - 1))] *
                       wx[static_cast<size_t>(i)] * wy[static_cast<size_t>(j)];
            }
        }
        return sum;
    }

private:
    static constexpr float kCell = 48.0f;
    size_t Index(int x, int y) const { return static_cast<size_t>(y) * static_cast<size_t>(nx_) + static_cast<size_t>(x); }
    static std::array<float, 4> Weights(float t) {
        const float t2 = t * t, t3 = t2 * t;
        return {(1.0f - 3.0f * t + 3.0f * t2 - t3) / 6.0f, (4.0f - 6.0f * t2 + 3.0f * t3) / 6.0f,
                (1.0f + 3.0f * t + 3.0f * t2 - 3.0f * t3) / 6.0f, t3 / 6.0f};
    }
    static float Evaluate(const std::vector<Vec2>& loop, Vec2 p) {
        float best = 1e30f;
        bool inside = false;
        for (size_t i = 0, j = loop.size() - 1; i < loop.size(); j = i++) {
            const Vec2 a = loop[i], b = loop[j], d = b - a;
            const float t = Saturate(Dot(p - a, d) / std::max(Dot(d, d), 1e-6f));
            const Vec2 q = p - (a + d * t);
            best = std::min(best, Dot(q, q));
            if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
        }
        return inside ? std::sqrt(best) : -std::sqrt(best);
    }

    Vec2 lo_, hi_;
    int nx_{}, ny_{};
    std::vector<float> values_;
};

const CoastField& HomeCoast() {
    static const Vec2 outline[] = {{0, 1150},      {300, 1165},    {590, 1235},    {840, 1400},    {985, 1600},    {1175, 1690},
                                   {1335, 1570},   {1385, 1350},   {1310, 1090},   {1365, 780},    {1520, 380},    {1660, -120},
                                   {1700, -720},   {1550, -1320},  {1240, -1820},  {780, -2160},   {190, -2310},   {-520, -2260},
                                   {-1220, -2110}, {-1930, -1800}, {-2520, -1240}, {-2820, -480},  {-2920, 320},   {-2860, 1120},
                                   {-2810, 1920},  {-2710, 2620},  {-2500, 3160},  {-2150, 3350},  {-1900, 3200},  {-1800, 2950},
                                   {-1797, 2600},  {-1800, 2300},  {-1690, 2060},  {-1350, 1830},  {-1000, 1490},  {-650, 1235},
                                   {-300, 1155}};
    static const CoastField field(outline, {-4200, -3600}, {3000, 4700});
    return field;
}

const CoastField& NorthCoast() {
    static const Vec2 outline[] = {{-1500, 5870}, {-1190, 5650}, {-1010, 5240}, {-640, 4990}, {-270, 5040}, {60, 5190},   {330, 5120},
                                   {560, 4860},   {960, 4790},   {1340, 4700},  {1800, 4950}, {2070, 5410}, {2230, 5760}, {2330, 6150},
                                   {2180, 6640},  {2110, 7160},  {1710, 7610},  {1290, 7800}, {900, 7700},  {560, 7470},  {250, 7380},
                                   {-60, 7610},   {-480, 7780},  {-900, 7550},  {-1190, 7170}, {-1560, 7050}, {-1820, 6680}, {-1770, 6280},
                                   {-1600, 6090}};
    static const CoastField field(outline, {-3000, 3500}, {3700, 9100});
    return field;
}

struct Islet {
    Vec2 center;
    float radius, height, cliff;
};
constexpr Islet kIslets[] = {
    {{-5300, 6700}, 620, 74, 0.3f},  {{5400, 3300}, 540, 58, 0.8f},   {{6700, 9300}, 980, 150, 0.6f},   {{-7700, 700}, 1150, 128, 0.2f},
    {{-4300, 10700}, 1350, 176, 0.5f}, {{3600, 1200}, 210, 26, 1.0f},  {{3750, 1420}, 120, 17, 1.0f},     {{2700, 11900}, 820, 95, 0.4f},
    {{8900, 4200}, 760, 88, 0.7f},   {{-9300, 6100}, 700, 66, 0.4f},  {{5200, -3300}, 900, 104, 0.4f},   {{-5200, -3800}, 760, 70, 0.6f},
    {{-3350, 4150}, 150, 14, 1.0f},  {{2950, 7900}, 170, 24, 1.0f},
};

struct Massif {
    Vec2 center, radius;
    float height;
};
constexpr Massif kMassifs[] = {
    {{-9500, 28500}, {10500, 5600}, 980},  {{7500, 32500}, {13500, 6800}, 1420},  {{23500, 25500}, {9500, 8000}, 1120},
    {{-25500, 18500}, {8800, 9800}, 930},  {{28500, 5500}, {8000, 10500}, 760},   {{-27500, -7500}, {7600, 11000}, 700},
    {{9500, -25500}, {13000, 6600}, 860},  {{-11500, -28500}, {10500, 6200}, 740}, {{20500, -13500}, {5600, 4800}, 430},
    {{-17800, 10500}, {3400, 2700}, 360},  {{17800, 15500}, {3300, 2900}, 420},   {{-15500, -9500}, {3000, 2300}, 270},
    {{2500, 41500}, {26000, 7000}, 1850},  {{40500, 14500}, {6500, 21000}, 1500}, {{-41500, 8500}, {6000, 24000}, 1380},
};

float SmoothMin(float a, float b, float k) {
    const float h = Saturate(0.5f + 0.5f * (b - a) / k);
    return Lerp(b, a, h) - k * h * (1.0f - h);
}

/// Distance to an axis-aligned rectangle, zero inside.
float RectDistance(Vec2 p, Vec2 lo, Vec2 hi) {
    const float dx = std::max({lo.x - p.x, p.x - hi.x, 0.0f}), dy = std::max({lo.y - p.y, p.y - hi.y, 0.0f});
    return std::sqrt(dx * dx + dy * dy);
}

float SegmentDistance(Vec2 p, Vec2 a, Vec2 b) {
    const Vec2 d = b - a;
    return Length(p - a - d * Saturate(Dot(p - a, d) / Dot(d, d)));
}

/// Distance to the center line of the drainage ditches east of the runway. The main ditch leads to the north beach.
/// The lines follow the grid of the elevation map and match ditchDistance in shaders/airfield.glsl.
float DitchDistance(Vec2 p) {
    return std::min({SegmentDistance(p, {66, -930}, {66, 1120}), SegmentDistance(p, {102, -620}, {102, 640}), SegmentDistance(p, {66, 248}, {102, 248})});
}

/// Sea floor below the coast. The argument is the distance from the shoreline.
float SeaFloor(float offshore, float cliff) {
    const float gentle = 0.032f * offshore + 30.0f * (1.0f - std::exp(-offshore / 520.0f));
    const float steep = 9.0f * (1.0f - std::exp(-offshore / 18.0f));
    return -std::min(gentle + steep * cliff, 80.0f);
}

/// Largest elevation allowed at a given distance inland: a beach followed by dunes, or a rocky cliff. `run` is the horizontal extent of the wall.
float CoastCap(float inland, float cliff, float roughness, float run = 30.0f) {
    const float rise = Square(std::max(inland - 95.0f, 0.0f)) * 0.0042f;
    const float beach = inland < 42.0f ? inland * 0.042f : 1.76f + (inland - 42.0f) * 0.125f + rise;
    const float face = Saturate(inland / run);
    const float wall = 60.0f * std::pow(face, 0.72f) + roughness * 9.0f * face * (1.0f - face) * 4.0f + std::max(inland - run, 0.0f) * 0.4f + rise;
    return Lerp(beach, std::max(wall, 0.0f), cliff);
}

/// Sea stacks and boulders in front of the rocky headland. `offshore` is the distance from its shoreline.
float SeaRocks(Vec2 p, float offshore) {
    struct Stack { Vec2 center; float radius, height; };
    static constexpr Stack kStacks[] = {{{914, 1640}, 21, 17}, {{934, 1668}, 11, 7}, {{1050, 1752}, 29, 34}, {{1082, 1786}, 15, 13}, {{1398, 1640}, 25, 25}, {{1424, 1606}, 13, 9}};
    float h = -80.0f;
    const Vec2 q = p + Vec2{GradientNoise(p / 14.0f, kSeed + 22), GradientNoise(p / 14.0f, kSeed + 23)} * 7.0f;
    for (const Stack& s : kStacks) {
        // Sheer walls with an uneven top
        const float r = Length(Vec2{q.x - s.center.x, (q.y - s.center.y) * 1.3f}) / s.radius;
        if (r < 1.6f) h = std::max(h, (s.height * (0.45f + 0.75f * RidgedFbm(p / 27.0f, 2, kSeed + 26)) + 10.0f) * (1.0f - SmoothStep(0.42f, 1.15f, r)) - 10.0f);
    }
    const CellSample cell = CellNoise(q / 19.0f, kSeed + 24);
    const float chance = HashToUnit(Hash(cell.id)), size = 0.24f + 0.22f * HashToUnit(Hash(cell.id + 7u));
    if (chance < 0.62f * SmoothStep(46.0f, 4.0f, offshore)) h = std::max(h, (9.0f * size / 0.46f) * (1.0f - Square(cell.nearest / size)) - 1.5f);
    return h;
}

float HomeIsland(Vec2 p) {
    const CoastField& coast = HomeCoast();
    if (!coast.Covers(p)) return -80.0f;
    const float axis = SmoothStep(110.0f, 430.0f, std::abs(p.x));
    const float quay = 1.0f - SmoothStep(40.0f, 200.0f, RectDistance(p, {-2200, 2130}, {-1780, 3040}));
    const float wander = axis * (1.0f - quay);
    const float loose = wander * (0.45f + 0.55f * SmoothStep(380.0f, 900.0f, Length(p - Vec2{1135, 1440})));
    const Vec2 warp{Fbm(p / 760.0f, 5, kSeed + 11) * 215.0f * loose, Fbm(p / 760.0f, 5, kSeed + 12) * 215.0f * loose};
    float d = coast.Sample(p + warp) + GradientNoise(p / 52.0f, kSeed + 13) * 6.5f * wander;
    if (d < -1500.0f) return -80.0f;

    const float headDistance = Length(p - Vec2{1135, 1440});
    const float head = 1.0f - SmoothStep(300.0f, 640.0f, headDistance);
    // Buttresses reach into the sea between deep gullies.
    const float crag = head > 0.0f ? RidgedFbm(p / 118.0f, 4, kSeed + 21) : 0.0f;
    d += head * (crag * 58.0f - 27.0f);
    float cliff = SmoothStep(0.02f, 0.28f, Fbm(p / 820.0f, 2, kSeed + 14)) * SmoothStep(900.0f, 1500.0f, std::abs(p.x)) * 0.85f;
    cliff = std::max(cliff, head) * (1.0f - quay);
    const float rock = Fbm(p / 26.0f, 4, kSeed + 15);
    if (d < 0.0f) {
        const float basin = 1.0f - SmoothStep(250.0f, 720.0f, Length(p - Vec2{-1560, 2590}) + 60.0f * Fbm(p / 210.0f, 3, kSeed + 19));
        const float floor = Lerp(SeaFloor(-d, cliff), -7.5f * SmoothStep(0.0f, 14.0f, -d), basin * 0.85f);
        return head > 0.5f ? std::max(floor, SeaRocks(p, -d)) : floor;
    }

    const float corridor = 1.0f - SmoothStep(260.0f, 760.0f, std::abs(p.x));
    const float rolling = ErodedFbm(p / 1500.0f, 7, kSeed + 16, 0.9f);
    float inner = 17.0f + 3.0f * Fbm(p / 520.0f, 3, kSeed + 17) + 78.0f * std::pow(Saturate(rolling * 0.62f + 0.48f), 1.7f) * (1.0f - corridor);
    const float plateau = 1.0f - SmoothStep(120.0f, 430.0f, headDistance);
    inner = Lerp(inner, 62.0f + 2.0f * GradientNoise(p / 70.0f, kSeed + 18) * SmoothStep(20.0f, 70.0f, headDistance), plateau);
    // The headland alternates between sheer walls and broken slopes.
    const float run = 30.0f + head * (26.0f * Saturate(0.5f + 1.2f * GradientNoise(p / 88.0f, kSeed + 25)) - 8.0f);
    float h = SmoothMin(inner, CoastCap(d, cliff, rock, run), 5.0f);
    h += rock * (3.6f + 5.0f * head * SmoothStep(70.0f, 30.0f, d)) * cliff * SmoothStep(4.0f, 14.0f, d) * (1.0f - plateau * SmoothStep(80.0f, 40.0f, headDistance));
    h = std::max(h, 0.02f * std::min(d, 40.0f));

    const float strip = RectDistance(p, {-92, -985}, {92, 985});
    const float apron = RectDistance(p, {-440, -600}, {-40, 330});
    const float level = 1.0f - SmoothStep(0.0f, 165.0f, std::min(strip, apron));
    h = Lerp(h, static_cast<float>(geo::kRunwayAltitude), level);
    h -= 1.25f * SmoothStep(6.5f, 0.0f, DitchDistance(p)) * SmoothStep(3.0f, 9.0f, h);

    const float dock = RectDistance(p, {-2080, 2130}, {-1806, 3040});
    h = Lerp(h, geo::kQuayAltitude, 1.0f - SmoothStep(0.0f, 210.0f, dock + 22.0f * GradientNoise(p / 85.0f, kSeed + 20) * SmoothStep(0.0f, 40.0f, dock)));
    return h;
}

float NorthIsland(Vec2 p) {
    const CoastField& coast = NorthCoast();
    if (!coast.Covers(p)) return -80.0f;
    const Vec2 warp{Fbm(p / 980.0f, 6, kSeed + 31, 0.55f) * 330.0f, Fbm(p / 980.0f, 6, kSeed + 32, 0.55f) * 330.0f};
    float d = coast.Sample(p + warp) + GradientNoise(p / 60.0f, kSeed + 33) * 8.0f;
    if (d < -1500.0f) return -80.0f;
    const float eastern = SmoothStep(1150.0f, 1950.0f, p.x), northern = SmoothStep(7250.0f, 7550.0f, p.y);
    const float cliff = Saturate(std::max(eastern, northern * SmoothStep(-0.2f, 0.25f, Fbm(p / 640.0f, 2, kSeed + 34))) +
                                 0.7f * SmoothStep(0.12f, 0.35f, Fbm(p / 700.0f, 2, kSeed + 35)));
    // Buttresses and gullies along the steep coasts
    if (cliff > 0.0f && std::abs(d) < 130.0f) d += Square(cliff) * SmoothStep(130.0f, 45.0f, std::abs(d)) * (RidgedFbm(p / 130.0f, 4, kSeed + 41) * 52.0f - 24.0f);
    if (d < 0.0f) return SeaFloor(-d, cliff);

    // The ridge is a smooth union of bell-shaped summits along its crest line.
    static constexpr Vec3 kCrest[] = {{1130, 5180, 120}, {1270, 5420, 190},  {1390, 5650, 268}, {1470, 5880, 340}, {1530, 6100, 402},
                                      {1530, 6320, 448}, {1490, 6540, 436},  {1420, 6760, 384}, {1320, 6970, 326}, {1190, 7160, 240},
                                      {1040, 7330, 165}, {1180, 6260, 268},  {960, 6160, 172},  {1190, 6740, 250}, {980, 6880, 158}};
    float power = 0.0f, nearest = 1e9f;
    const Vec2 bent = p + warp * 0.35f;
    for (const Vec3& summit : kCrest) {
        const float r = Length(bent - Vec2{summit.x, summit.y});
        nearest = std::min(nearest, r);
        const float bell = summit.z * std::exp(-std::pow(r / 470.0f, 1.5f)) / 430.0f;
        const float squared = bell * bell;
        power += squared * squared * bell;
    }
    const float body = std::pow(power, 0.2f) * 430.0f;
    const float profile = std::exp(-std::pow(nearest / 520.0f, 1.6f));
    const float spurs = RidgedFbm(p / 760.0f, 6, kSeed + 36, 0.5f);
    const float erosion = ErodedFbm(p / 620.0f, 7, kSeed + 37, 1.1f);
    const float ridge = body * (0.74f + 0.34f * spurs * (1.0f - 0.5f * profile) + 0.24f * erosion * (1.0f - 0.75f * profile * profile));

    const float valley = SmoothStep(180.0f, 1050.0f, std::abs(p.x + 460.0f));
    const float westHills = 62.0f * valley * SmoothStep(-250.0f, -900.0f, p.x) * Saturate(0.72f + 0.7f * Fbm(p / 540.0f, 4, kSeed + 38));
    const float rolling = 7.0f * Fbm(p / 380.0f, 4, kSeed + 39) + 13.0f;
    float inner = rolling + westHills + ridge + 9.0f * SmoothStep(100.0f, 800.0f, d);
    const float village = 1.0f - SmoothStep(150.0f, 420.0f, Length(p - geo::kVillageCenter));
    inner = Lerp(inner, 20.0f + 0.012f * (p.y - geo::kVillageCenter.y), village * 0.85f);

    const float rock = Fbm(p / 30.0f, 4, kSeed + 40);
    float h = SmoothMin(inner, CoastCap(d, cliff, rock, 26.0f + 24.0f * Saturate(0.5f + 1.2f * GradientNoise(p / 92.0f, kSeed + 42))), 6.0f);
    h += rock * (3.4f * cliff * SmoothStep(4.0f, 16.0f, d) + 5.0f * SmoothStep(140.0f, 300.0f, ridge)) * (1.0f - village);
    h = std::max(h, 0.02f * std::min(d, 40.0f));
    return SmoothMin(h, static_cast<float>(geo::kRidgeAltitude), 10.0f);
}

float IsletHeight(Vec2 p, const Islet& islet, uint32_t seed) {
    const Vec2 q = p - islet.center;
    if (std::abs(q.x) > islet.radius * 1.5f + 900.0f || std::abs(q.y) > islet.radius * 1.5f + 900.0f) return -80.0f;
    const float angleNoise = Fbm(p / (islet.radius * 0.75f), 4, seed);
    const float d = islet.radius * (1.0f + 0.42f * angleNoise) - Length(Vec2{q.x, q.y * 1.18f});
    if (d < 0.0f) return SeaFloor(-d, islet.cliff);
    const float body = Saturate(d / (islet.radius * 0.95f));
    const float relief = 0.62f + 0.5f * RidgedFbm(p / (islet.radius * 0.9f), 5, seed + 7) + 0.2f * Fbm(p / 90.0f, 3, seed + 9);
    const float inner = 5.0f + islet.height * std::pow(body, 1.05f) * relief;
    const float rock = Fbm(p / 28.0f, 4, seed + 11);
    float h = SmoothMin(inner, CoastCap(d, islet.cliff, rock), 5.0f) + rock * 2.6f * islet.cliff * SmoothStep(4.0f, 14.0f, d);
    return std::max(h, 0.02f * std::min(d, 40.0f));
}

float MassifHeight(Vec2 p, const Massif& massif, uint32_t seed) {
    const Vec2 q{(p.x - massif.center.x) / massif.radius.x, (p.y - massif.center.y) / massif.radius.y};
    if (Dot(q, q) > 2.4f) return -80.0f;
    const float m = 1.0f - Length(q) + 0.38f * Fbm(p / 4200.0f, 5, seed);
    const float scale = std::min(massif.radius.x, massif.radius.y);
    if (m < 0.0f) return SeaFloor(-m * scale, 0.4f);
    const float ridges = RidgedFbm(p / 5200.0f, 7, seed + 3, 0.52f);
    const float eroded = ErodedFbm(p / 3600.0f, 7, seed + 5, 1.0f);
    return std::min(m * scale * 0.09f + 2.0f, massif.height * std::pow(Saturate(m * 1.15f), 0.9f) * (0.28f + 0.95f * ridges + 0.22f * eroded));
}

/// Elevation of the whole archipelago at (east, north).
float Elevation(Vec2 p) {
    float h = std::max(HomeIsland(p), NorthIsland(p));
    for (uint32_t i = 0; i < std::size(kIslets); ++i) h = std::max(h, IsletHeight(p, kIslets[i], kSeed + 100 + i * 17));
    if (Length(p - Vec2{0, 3500}) > 12500.0f) {
        for (uint32_t i = 0; i < std::size(kMassifs); ++i) h = std::max(h, MassifHeight(p, kMassifs[i], kSeed + 400 + i * 23));
    }
    if (h > 1.0f) h += GradientNoise(p / 23.0f, kSeed + 61) * 0.28f * SmoothStep(120.0f, 420.0f, RectDistance(p, {-440, -985}, {92, 985}));
    return h;
}

uint32_t PackUnorm(float r, float g, float b, float a) {
    const auto byte = [](float v) { return static_cast<uint32_t>(Saturate(v) * 255.0f + 0.5f); };
    return byte(r) | (byte(g) << 8) | (byte(b) << 16) | (byte(a) << 24);
}

double SampleGrid(const std::vector<float>& grid, int cells, double cell, double minX, double minZ, double x, double z) {
    const double gx = Clamp((x - minX) / cell, 0.0, static_cast<double>(cells) - 1e-6);
    const double gz = Clamp((z - minZ) / cell, 0.0, static_cast<double>(cells) - 1e-6);
    const int ix = static_cast<int>(gx), iz = static_cast<int>(gz);
    const double fx = gx - ix, fz = gz - iz;
    const size_t row = static_cast<size_t>(iz) * static_cast<size_t>(cells + 1) + static_cast<size_t>(ix);
    const size_t below = row + static_cast<size_t>(cells + 1);
    const double a = Lerp<double>(grid[row], grid[row + 1], fx), b = Lerp<double>(grid[below], grid[below + 1], fx);
    return Lerp(a, b, fz);
}

}  // namespace

void Terrain::Generate(bool withSurfaceMaps) {
    HomeCoast();
    NorthCoast();
    geo::Roads();
    fine_.resize(static_cast<size_t>(kFineCells + 1) * static_cast<size_t>(kFineCells + 1));
    ParallelFor(kFineCells + 1, 16, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            const float north = static_cast<float>(-(kFineMinZ + iz * kFineCell));
            float* row = &fine_[static_cast<size_t>(iz) * static_cast<size_t>(kFineCells + 1)];
            for (int ix = 0; ix <= kFineCells; ++ix) row[ix] = Elevation({static_cast<float>(kFineMinX + ix * kFineCell), north});
        }
    });
    coarse_.resize(static_cast<size_t>(kCoarseCells + 1) * static_cast<size_t>(kCoarseCells + 1));
    ParallelFor(kCoarseCells + 1, 8, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            const float north = static_cast<float>(-(kCoarseMinZ + iz * kCoarseCell));
            float* row = &coarse_[static_cast<size_t>(iz) * static_cast<size_t>(kCoarseCells + 1)];
            for (int ix = 0; ix <= kCoarseCells; ++ix) row[ix] = Elevation({static_cast<float>(kCoarseMinX + ix * kCoarseCell), north});
        }
    });
    RaiseBreakwaters();
    if (withSurfaceMaps) {
        BuildSurfaceMaps();
        BuildShadowHeights();
        BuildShoreDistance();
    }
}

void Terrain::RaiseBreakwaters() {
    // Rubble mounds with a level crest and even slopes down to the sea floor
    for (const std::span<const Vec2> line : {geo::NorthBreakwater(), geo::SouthBreakwater()}) {
        Vec2 lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
        for (const Vec2& p : line) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y)};
        }
        constexpr float kMargin = 40.0f;
        const int x0 = static_cast<int>((lo.x - kMargin - kFineMinX) / kFineCell), x1 = static_cast<int>((hi.x + kMargin - kFineMinX) / kFineCell);
        const int z0 = static_cast<int>((-hi.y - kMargin - kFineMinZ) / kFineCell), z1 = static_cast<int>((-lo.y + kMargin - kFineMinZ) / kFineCell);
        for (int iz = z0; iz <= z1; ++iz) {
            for (int ix = x0; ix <= x1; ++ix) {
                const Vec2 p{static_cast<float>(kFineMinX + ix * kFineCell), static_cast<float>(-(kFineMinZ + iz * kFineCell))};
                const float mound = geo::kBreakwaterCrest - 0.60f * std::max(geo::DistanceToPolyline(line, p) - 5.0f, 0.0f);
                float& h = fine_[static_cast<size_t>(iz) * static_cast<size_t>(kFineCells + 1) + static_cast<size_t>(ix)];
                h = std::max(h, std::min(mound, geo::kBreakwaterCrest));
            }
        }
    }
}

double Terrain::Height(double x, double z) const {
    const double fx = (x - kFineMinX) / kFineCell, fz = (z - kFineMinZ) / kFineCell;
    if (fx >= 0.0 && fz >= 0.0 && fx <= kFineCells && fz <= kFineCells) {
        return SampleGrid(fine_, kFineCells, kFineCell, kFineMinX, kFineMinZ, x, z);
    }
    return SampleGrid(coarse_, kCoarseCells, kCoarseCell, kCoarseMinX, kCoarseMinZ, x, z);
}

Vec3d Terrain::Normal(double x, double z) const {
    constexpr double e = 3.0;
    return Normalize(Vec3d{Height(x - e, z) - Height(x + e, z), 2.0 * e, Height(x, z - e) - Height(x, z + e)});
}

bool Terrain::IntersectSegment(const Vec3d& a, const Vec3d& b, double& t) const {
    const Vec3d d = b - a;
    if (std::min(a.y, b.y) > 440.0 && std::abs(a.x) < 12000.0 && std::abs(a.z + 3500.0) < 12000.0) return false;
    const double horizontal = std::sqrt(d.x * d.x + d.z * d.z);
    const int steps = std::max(1, static_cast<int>(std::ceil(horizontal / 4.0)));
    double previous = a.y - SurfaceHeight(a.x, a.z);
    if (previous <= 0.0) {
        t = 0.0;
        return true;
    }
    for (int i = 1; i <= steps; ++i) {
        const double s = static_cast<double>(i) / steps;
        const Vec3d p = a + d * s;
        const double clearance = p.y - SurfaceHeight(p.x, p.z);
        if (clearance <= 0.0) {
            const double back = previous / (previous - clearance);
            t = (static_cast<double>(i - 1) + back) / steps;
            return true;
        }
        previous = clearance;
    }
    return false;
}

bool Terrain::LineOfSight(const Vec3d& a, const Vec3d& b) const {
    const Vec3d d = b - a;
    const int steps = std::max(1, static_cast<int>(Length(d) / 40.0));
    for (int i = 1; i < steps; ++i) {
        const Vec3d p = a + d * (static_cast<double>(i) / steps);
        if (p.y < 440.0 && p.y < Height(p.x, p.z)) return false;
    }
    return true;
}

double Terrain::MaxHeightAlong(const Vec3d& a, const Vec3d& b, int samples) const {
    double highest = 0.0;
    for (int i = 0; i <= samples; ++i) {
        const Vec3d p = Lerp(a, b, static_cast<double>(i) / samples);
        highest = std::max(highest, Height(p.x, p.z));
    }
    return highest;
}

float Terrain::SampleSurface(double x, double z, int channel) const {
    if (fineSurface_.empty()) return 0.0f;
    const int ix = static_cast<int>((x - kFineMinX) / kFineCell), iz = static_cast<int>((z - kFineMinZ) / kFineCell);
    if (ix < 0 || iz < 0 || ix >= kFineCells || iz >= kFineCells) return 0.0f;
    const uint32_t v = fineSurface_[static_cast<size_t>(iz) * kFineCells + static_cast<size_t>(ix)];
    return static_cast<float>((v >> (channel * 8)) & 255u) / 255.0f;
}

void Terrain::BuildSurfaceMaps() {
    const auto evaluate = [&](Vec2 p, float h, float slope, bool withRoads) {
        if (h < 0.4f) return PackUnorm(0, 0, 0, 0);
        const float airfield = RectDistance(p, {-470, -1010}, {125, 1010});
        const float village = 1.0f - SmoothStep(110.0f, 330.0f, Length(p - geo::kVillageCenter));
        const float dock = 1.0f - SmoothStep(0.0f, 40.0f, RectDistance(p, {-2140, 2130}, {-1790, 3040}));

        const Vec2 valley{(p.x + 520.0f) / 830.0f, (p.y - 6230.0f) / 1000.0f};
        const Vec2 farms{(p.x + 1650.0f) / 760.0f, (p.y + 420.0f) / 860.0f};
        const float ragged = 0.32f * Fbm(p / 260.0f, 3, kSeed + 71);
        float field = std::max(SmoothStep(1.02f, 0.9f, Length(valley) + ragged), SmoothStep(1.02f, 0.9f, Length(farms) + ragged));
        field *= SmoothStep(0.34f, 0.22f, slope) * SmoothStep(3.5f, 6.0f, h) * (1.0f - village) * SmoothStep(110.0f, 60.0f, h);

        const float patch = Fbm(p / 520.0f, 4, kSeed + 72) + 0.35f * Fbm(p / 110.0f, 3, kSeed + 73);
        float forest = SmoothStep(0.06f, 0.24f, patch + 0.0009f * std::min(h, 200.0f));
        const float edge = 26.0f * Fbm(p / 70.0f, 3, kSeed + 74);
        const float treeLine = SmoothStep(118.0f, 142.0f, p.x + edge) * SmoothStep(282.0f, 226.0f, p.x + edge * 2.0f) *
                               SmoothStep(-840.0f, -760.0f, p.y) * SmoothStep(720.0f, 610.0f, p.y) * SmoothStep(-0.42f, -0.12f, Fbm(p / 130.0f, 2, kSeed + 75));
        forest *= SmoothStep(20.0f, 170.0f, airfield);
        forest = std::max(forest, treeLine);
        const float corridor = SmoothStep(120.0f, 300.0f, std::abs(p.x)) + SmoothStep(-2600.0f, -3000.0f, p.y);
        if (std::abs(p.y) < 3000.0f && std::abs(p.y) > 900.0f) forest *= Saturate(corridor);
        // An open aisle keeps the lighthouse in sight from the start of the take-off run.
        const Vec2 eye{0.0f, -705.0f}, light{static_cast<float>(geo::kLighthouse.x), static_cast<float>(-geo::kLighthouse.z)};
        const Vec2 aisle = Normalize(light - eye), offset = p - eye;
        const float ahead = Dot(offset, aisle), aside = std::abs(offset.x * aisle.y - offset.y * aisle.x);
        if (ahead > 0.0f) forest *= SmoothStep(13.0f + 0.018f * ahead, 24.0f + 0.026f * ahead, aside);
        forest *= SmoothStep(0.82f, 0.6f, slope) * SmoothStep(4.0f, 8.0f, h) * SmoothStep(360.0f, 280.0f, h) * (1.0f - Saturate(field * 1.5f)) *
                  (1.0f - Saturate(village * 1.4f)) * (1.0f - dock) * SmoothStep(210.0f, 330.0f, Length(p - Vec2{1130, 1445}));

        float road = 0.0f;
        if (withRoads) {
            for (const geo::Road& r : geo::Roads()) {
                bool near = false;
                for (size_t i = 0; i < r.points.size() && !near; i += 8) near = Length(r.points[i] - p) < 96.0f;
                if (!near) continue;
                road = std::max(road, Saturate((r.width * 0.5f - geo::DistanceToPolyline(r.points, p)) / 16.0f + 0.5f));
            }
            forest *= SmoothStep(0.5f, 0.28f, road);
        }
        return PackUnorm(forest, field, road, std::max(village * 0.8f, dock));
    };

    fineSurface_.resize(static_cast<size_t>(kFineCells) * kFineCells);
    ParallelFor(kFineCells, 16, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            const size_t row = static_cast<size_t>(iz) * static_cast<size_t>(kFineCells + 1);
            for (int ix = 0; ix < kFineCells; ++ix) {
                const size_t i = row + static_cast<size_t>(ix);
                const float h00 = fine_[i], h10 = fine_[i + 1], h01 = fine_[i + kFineCells + 1], h11 = fine_[i + kFineCells + 2];
                const float dx = (h10 + h11 - h00 - h01) / static_cast<float>(2.0 * kFineCell), dz = (h01 + h11 - h00 - h10) / static_cast<float>(2.0 * kFineCell);
                const Vec2 p{static_cast<float>(kFineMinX + (ix + 0.5) * kFineCell), static_cast<float>(-(kFineMinZ + (iz + 0.5) * kFineCell))};
                fineSurface_[static_cast<size_t>(iz) * kFineCells + static_cast<size_t>(ix)] =
                    evaluate(p, (h00 + h10 + h01 + h11) * 0.25f, std::sqrt(dx * dx + dz * dz), true);
            }
        }
    });
    coarseSurface_.resize(static_cast<size_t>(kCoarseCells) * kCoarseCells);
    ParallelFor(kCoarseCells, 16, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            for (int ix = 0; ix < kCoarseCells; ++ix) {
                const double x = kCoarseMinX + (ix + 0.5) * kCoarseCell, z = kCoarseMinZ + (iz + 0.5) * kCoarseCell;
                const float h = static_cast<float>(SampleGrid(coarse_, kCoarseCells, kCoarseCell, kCoarseMinX, kCoarseMinZ, x, z));
                coarseSurface_[static_cast<size_t>(iz) * kCoarseCells + static_cast<size_t>(ix)] =
                    evaluate({static_cast<float>(x), static_cast<float>(-z)}, h, 0.3f, false);
            }
        }
    });
}

void Terrain::BuildShadowHeights() {
    // Sweeps the elevation toward the sun and keeps the altitude of the shadow boundary above every cell.
    const Vec3d sun = geo::SunDirection();
    const double horizontal = std::sqrt(sun.x * sun.x + sun.z * sun.z);
    const Vec2d step{sun.x / horizontal, sun.z / horizontal};
    const double drop = sun.y / horizontal;
    shadowHeights_.resize(static_cast<size_t>(kHelperSize) * kHelperSize);
    const double texel = kFineCells * kFineCell / kHelperSize;
    ParallelFor(kHelperSize, 16, [&](int begin, int end) {
        for (int iz = begin; iz < end; ++iz) {
            for (int ix = 0; ix < kHelperSize; ++ix) {
                const double x = kFineMinX + (ix + 0.5) * texel, z = kFineMinZ + (iz + 0.5) * texel;
                double boundary = -100.0;
                double distance = 14.0;
                while (distance * drop < 430.0) {
                    boundary = std::max(boundary, Height(x + step.x * distance, z + step.y * distance) - distance * drop);
                    distance *= 1.045;
                    distance += 5.0;
                }
                shadowHeights_[static_cast<size_t>(iz) * kHelperSize + static_cast<size_t>(ix)] = static_cast<float>(boundary);
            }
        }
    });
}

void Terrain::BuildShoreDistance() {
    // Exact squared Euclidean distance transform, one axis at a time.
    constexpr int n = kHelperSize;
    const auto transform = [](const float* f, float* d, int count, std::vector<int>& v, std::vector<float>& z) {
        int k = 0;
        v[0] = 0;
        z[0] = -1e20f;
        z[1] = 1e20f;
        for (int q = 1; q < count; ++q) {
            const auto cut = [&](int parabola) {
                return ((f[q] + static_cast<float>(q) * static_cast<float>(q)) - (f[parabola] + static_cast<float>(parabola) * static_cast<float>(parabola))) /
                       static_cast<float>(2 * (q - parabola));
            };
            float s = cut(v[static_cast<size_t>(k)]);
            while (s <= z[static_cast<size_t>(k)]) s = cut(v[static_cast<size_t>(--k)]);
            v[static_cast<size_t>(++k)] = q;
            z[static_cast<size_t>(k)] = s;
            z[static_cast<size_t>(k) + 1] = 1e20f;
        }
        k = 0;
        for (int q = 0; q < count; ++q) {
            while (z[static_cast<size_t>(k) + 1] < static_cast<float>(q)) ++k;
            const float offset = static_cast<float>(q - v[static_cast<size_t>(k)]);
            d[q] = offset * offset + f[v[static_cast<size_t>(k)]];
        }
    };
    std::vector<float> land(static_cast<size_t>(n) * n), rows(land.size());
    for (int iz = 0; iz < n; ++iz) {
        for (int ix = 0; ix < n; ++ix) {
            const float h = fine_[static_cast<size_t>(iz * 2 + 1) * static_cast<size_t>(kFineCells + 1) + static_cast<size_t>(ix * 2 + 1)];
            land[static_cast<size_t>(iz) * n + static_cast<size_t>(ix)] = h > 0.0f ? 0.0f : 1e12f;
        }
    }
    ParallelFor(n, 32, [&](int begin, int end) {
        std::vector<int> v(n + 1);
        std::vector<float> z(n + 2);
        for (int iz = begin; iz < end; ++iz) transform(&land[static_cast<size_t>(iz) * n], &rows[static_cast<size_t>(iz) * n], n, v, z);
    });
    shoreDistance_.resize(land.size());
    const float texel = static_cast<float>(kFineCells * kFineCell / n);
    ParallelFor(n, 32, [&](int begin, int end) {
        std::vector<int> v(n + 1);
        std::vector<float> z(n + 2), column(n), result(n);
        for (int ix = begin; ix < end; ++ix) {
            for (int iz = 0; iz < n; ++iz) column[static_cast<size_t>(iz)] = rows[static_cast<size_t>(iz) * n + static_cast<size_t>(ix)];
            transform(column.data(), result.data(), n, v, z);
            for (int iz = 0; iz < n; ++iz) {
                const float distance = std::sqrt(result[static_cast<size_t>(iz)]) * texel;
                shoreDistance_[static_cast<size_t>(iz) * n + static_cast<size_t>(ix)] = static_cast<uint8_t>(std::min(distance, kShoreRange));
            }
        }
    });
}

}  // namespace bw
