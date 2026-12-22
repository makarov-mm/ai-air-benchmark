#include "world/clouds.h"

#include "core/parallel.h"
#include "core/random.h"
#include "world/geography.h"

namespace bw {
namespace {

struct Puff {
    Vec3 center;      // x, altitude, z
    Vec3 radius;
    float base;
};

/// Builds one cumulus from a flat-based body and several rising towers. Smaller heads bulge from their shoulders like on a cauliflower.
void AddCumulus(std::vector<Puff>& puffs, Vec2 eastNorth, float radius, float base, float top, Random& random) {
    const float height = top - base;
    Random detail(Hash(static_cast<uint32_t>(puffs.size()), kWorldSeed), 79);
    const auto heads = [&](const Vec3& center, float size, int count, float lowest, float highest) {
        const float first = detail.Range(0.0f, 2.0f * kPiF);
        for (int k = 0; k < count; ++k) {
            const float angle = first + (static_cast<float>(k) + detail.Range(-0.3f, 0.3f)) * 2.0f * kPiF / static_cast<float>(count);
            const float reach = size * detail.Range(0.58f, 0.92f), head = std::max(size * detail.Range(0.44f, 0.74f), 95.0f);
            const float y = std::min(center.y + size * detail.Range(lowest, highest), top - head * 0.55f);
            puffs.push_back({{center.x + std::cos(angle) * reach, y, center.z + std::sin(angle) * reach}, {head, head * 0.84f, head}, base});
        }
    };
    const Vec3 origin{eastNorth.x, base, -eastNorth.y};
    const int bodies = 5 + static_cast<int>(radius / 210.0f);
    for (int i = 0; i < bodies; ++i) {
        const float angle = random.Range(0.0f, 2.0f * kPiF), spread = std::sqrt(random.Unit()) * radius * 0.72f;
        const float size = radius * random.Range(0.32f, 0.5f);
        const float rise = height * random.Range(0.16f, 0.3f);
        puffs.push_back({origin + Vec3{std::cos(angle) * spread, rise, std::sin(angle) * spread},
                         {size, std::min(size * 0.72f, height * 0.42f), size * random.Range(0.85f, 1.15f)}, base});
    }
    const int towers = 2 + static_cast<int>(radius / 330.0f);
    for (int i = 0; i < towers; ++i) {
        const float angle = random.Range(0.0f, 2.0f * kPiF), spread = std::sqrt(random.Unit()) * radius * 0.46f;
        Vec3 at = origin + Vec3{std::cos(angle) * spread, height * 0.3f, std::sin(angle) * spread};
        const float crown = base + height * (i == 0 ? 1.0f : random.Range(0.55f, 0.9f));
        float size = radius * random.Range(0.3f, 0.42f);
        while (at.y + size * 0.55f < crown) {
            puffs.push_back({at, {size, size * 0.86f, size}, base});
            heads(at, size, 3, -0.45f, 0.30f);
            at += Vec3{random.Range(-0.34f, 0.34f) * size, size * random.Range(0.42f, 0.62f), random.Range(-0.34f, 0.34f) * size};
            size *= random.Range(0.8f, 0.93f);
        }
        const Vec3 crest{at.x, std::min(at.y, crown - size * 0.6f), at.z};
        puffs.push_back({crest, {size, size * 0.8f, size}, base});
        heads(crest, size, 4, -0.15f, 0.42f);
    }
}

double Wrap(double v, double period) { return v - std::floor(v / period) * period; }

}  // namespace

void CloudField::Generate() {
    Random random(kWorldSeed, 77);
    std::vector<Puff> puffs;
    // Prominent banks named by the mission geography
    struct Hero { Vec2 center; float radius, base, top; };
    static constexpr Hero kHeroes[] = {
        {{-2750, 3650}, 980, 720, 1820},  {{-2450, 4700}, 1180, 700, 2080}, {{-3400, 5450}, 1300, 740, 2060}, {{-2150, 5750}, 760, 760, 1640},
        {{1700, 6250}, 1050, 830, 1960},  {{2450, 6950}, 1150, 800, 2090},  {{1350, 7350}, 880, 820, 1730},   {{2700, 5650}, 820, 790, 1680},
        {{-900, 8900}, 1300, 780, 2070},  {{650, 9900}, 1250, 800, 2050},
    };
    for (const Hero& hero : kHeroes) AddCumulus(puffs, hero.center, hero.radius, hero.base, hero.top, random);

    constexpr float kSpacing = 2048.0f;
    constexpr int kGrid = static_cast<int>(kPeriod / kSpacing);
    for (int gz = 0; gz < kGrid; ++gz) {
        for (int gx = 0; gx < kGrid; ++gx) {
            const Vec2 center{static_cast<float>(kMinX) + (static_cast<float>(gx) + random.Range(0.12f, 0.88f)) * kSpacing,
                              -(static_cast<float>(kMinZ) + (static_cast<float>(gz) + random.Range(0.12f, 0.88f)) * kSpacing)};
            const float radius = random.Range(430.0f, 1330.0f);
            const float base = random.Range(650.0f, 900.0f);
            const float top = std::clamp(base + radius * random.Range(0.75f, 1.25f), 1250.0f, 2100.0f);
            const float roll = random.Unit();
            // Keep the runway, the channel and the approach open.
            const float dx = std::max(std::abs(center.x) - 1150.0f, 0.0f);
            const float dy = std::max({-4600.0f - center.y, center.y - 7600.0f, 0.0f});
            const bool corridor = std::sqrt(dx * dx + dy * dy) < radius + 250.0f;
            bool nearHero = false;
            for (const Hero& hero : kHeroes) nearHero |= Length(center - hero.center) < (hero.radius + radius) * 0.85f;
            if (roll < 0.86f && !corridor && !nearHero) AddCumulus(puffs, center, radius, base, top, random);
        }
    }

    // Splat the puffs into a floating point grid with a smooth union.
    std::vector<float> field(static_cast<size_t>(kSize) * kSize * kLayers, 0.0f);
    ParallelFor(kLayers, 1, [&](int begin, int end) {
        for (int layer = begin; layer < end; ++layer) {
            const float y = static_cast<float>(kBottom + (layer + 0.5) * kLayer);
            float* slice = &field[static_cast<size_t>(layer) * kSize * kSize];
            for (const Puff& puff : puffs) {
                const float dy = (y - puff.center.y) / puff.radius.y;
                if (std::abs(dy) >= 1.0f || y < puff.base - 40.0f) continue;
                const float flat = SmoothStep(puff.base - 40.0f, puff.base + 70.0f, y);
                const int x0 = static_cast<int>(std::floor((puff.center.x - puff.radius.x - kMinX) / kCell));
                const int x1 = static_cast<int>(std::ceil((puff.center.x + puff.radius.x - kMinX) / kCell));
                const int z0 = static_cast<int>(std::floor((puff.center.z - puff.radius.z - kMinZ) / kCell));
                const int z1 = static_cast<int>(std::ceil((puff.center.z + puff.radius.z - kMinZ) / kCell));
                for (int iz = z0; iz <= z1; ++iz) {
                    const float dz = (static_cast<float>(kMinZ + (iz + 0.5) * kCell) - puff.center.z) / puff.radius.z;
                    float* row = slice + static_cast<size_t>(iz & (kSize - 1)) * kSize;
                    for (int ix = x0; ix <= x1; ++ix) {
                        const float dx = (static_cast<float>(kMinX + (ix + 0.5) * kCell) - puff.center.x) / puff.radius.x;
                        const float r2 = dx * dx + dy * dy + dz * dz;
                        if (r2 >= 1.0f) continue;
                        const float value = (1.0f - r2) * flat;
                        float& cell = row[ix & (kSize - 1)];
                        cell = cell + value - cell * value * 0.75f;
                    }
                }
            }
        }
    });

    // Sunlight has to reach the runway during the departure. Every cell is projected to the ground along
    // the sun direction and thinned out when its shadow would fall on the airfield.
    const Vec3 sun(geo::SunDirection());
    ParallelFor(kLayers, 1, [&](int begin, int end) {
        for (int layer = begin; layer < end; ++layer) {
            const float rise = (static_cast<float>(kBottom + (layer + 0.5) * kLayer) - static_cast<float>(geo::kRunwayAltitude)) / sun.y;
            for (int iz = 0; iz < kSize; ++iz) {
                const float z = static_cast<float>(kMinZ + (iz + 0.5) * kCell) - sun.z * rise;
                const float dz = std::max({-1450.0f - z, z - 1050.0f, 0.0f});
                if (dz > 700.0f) continue;
                float* row = &field[(static_cast<size_t>(layer) * kSize + static_cast<size_t>(iz)) * kSize];
                for (int ix = 0; ix < kSize; ++ix) {
                    const float dx = std::max(std::abs(static_cast<float>(kMinX + (ix + 0.5) * kCell) - sun.x * rise) - 380.0f, 0.0f);
                    row[ix] *= SmoothStep(60.0f, 700.0f, std::sqrt(dx * dx + dz * dz));
                }
            }
        }
    });

    voxels_.resize(field.size());
    for (size_t i = 0; i < field.size(); ++i) voxels_[i] = static_cast<uint8_t>(Saturate(field[i]) * 255.0f + 0.5f);

    // Conservative distance to the nearest occupied cell on a reduced grid.
    constexpr int step = kSize / kSkipSize, layerStep = kLayers / kSkipLayers;
    constexpr double cellX = kCell * step, cellY = kLayer * layerStep;
    std::vector<float> distance(static_cast<size_t>(kSkipSize) * kSkipSize * kSkipLayers, 1e9f);
    const auto index = [](int x, int y, int z) {
        return (static_cast<size_t>(y) * kSkipSize + static_cast<size_t>(z & (kSkipSize - 1))) * kSkipSize + static_cast<size_t>(x & (kSkipSize - 1));
    };
    for (int y = 0; y < kLayers; ++y) {
        for (int z = 0; z < kSize; ++z) {
            for (int x = 0; x < kSize; ++x) {
                if (voxels_[(static_cast<size_t>(y) * kSize + static_cast<size_t>(z)) * kSize + static_cast<size_t>(x)] > 0) {
                    distance[index(x / step, y / layerStep, z / step)] = 0.0f;
                }
            }
        }
    }
    const auto relax = [&](int x, int y, int z, int dx, int dy, int dz) {
        if (y + dy < 0 || y + dy >= kSkipLayers) return;
        const double length = std::sqrt(Square(dx * cellX) + Square(dy * cellY) + Square(dz * cellX));
        float& d = distance[index(x, y, z)];
        d = std::min(d, distance[index(x + dx, y + dy, z + dz)] + static_cast<float>(length));
    };
    for (int pass = 0; pass < 2; ++pass) {  // Two rounds settle the horizontal wrap-around.
        for (int y = 0; y < kSkipLayers; ++y) {
            for (int z = 0; z < kSkipSize; ++z) {
                for (int x = 0; x < kSkipSize; ++x) {
                    for (int dy = -1; dy <= 0; ++dy) {
                        for (int dz = -1; dz <= 1; ++dz) {
                            for (int dx = -1; dx <= 1; ++dx) {
                                if (dy < 0 || dz < 0 || (dz == 0 && dx < 0)) relax(x, y, z, dx, dy, dz);
                            }
                        }
                    }
                }
            }
        }
        for (int y = kSkipLayers - 1; y >= 0; --y) {
            for (int z = kSkipSize - 1; z >= 0; --z) {
                for (int x = kSkipSize - 1; x >= 0; --x) {
                    for (int dy = 0; dy <= 1; ++dy) {
                        for (int dz = -1; dz <= 1; ++dz) {
                            for (int dx = -1; dx <= 1; ++dx) {
                                if (dy > 0 || dz > 0 || (dz == 0 && dx > 0)) relax(x, y, z, dx, dy, dz);
                            }
                        }
                    }
                }
            }
        }
    }
    skip_.resize(distance.size());
    // Subtract one cell diagonal so that a step never lands inside a cloud.
    const double margin = std::sqrt(2.0 * cellX * cellX + cellY * cellY);
    for (size_t i = 0; i < distance.size(); ++i) {
        skip_[i] = static_cast<uint8_t>(Clamp((distance[i] - margin) / kSkipRange * 255.0, 0.0, 255.0));
    }
}

double CloudField::Density(const Vec3d& p, double time) const {
    if (voxels_.empty() || p.y <= kBottom || p.y >= kTop) return 0.0;
    const Vec3d q = p - geo::kWind * time;
    const double gx = Wrap((q.x - kMinX) / kCell - 0.5, kSize), gz = Wrap((q.z - kMinZ) / kCell - 0.5, kSize);
    const double gy = Clamp((q.y - kBottom) / kLayer - 0.5, 0.0, kLayers - 1.001);
    const int ix = static_cast<int>(gx) & (kSize - 1), iy = static_cast<int>(gy), iz = static_cast<int>(gz) & (kSize - 1);
    const double fx = gx - std::floor(gx), fy = gy - iy, fz = gz - std::floor(gz);
    const auto at = [&](int x, int y, int z) {
        return static_cast<double>(voxels_[(static_cast<size_t>(y) * kSize + static_cast<size_t>(z & (kSize - 1))) * kSize + static_cast<size_t>(x & (kSize - 1))]);
    };
    const auto plane = [&](int y) {
        return Lerp(Lerp(at(ix, y, iz), at(ix + 1, y, iz), fx), Lerp(at(ix, y, iz + 1), at(ix + 1, y, iz + 1), fx), fz);
    };
    const double shape = Lerp(plane(iy), plane(iy + 1), fy) / 255.0;
    return SmoothStep(0.12, 0.55, shape);
}

double CloudField::OpticalDepth(const Vec3d& a, const Vec3d& b, double time) const {
    if (std::max(a.y, b.y) <= kBottom || std::min(a.y, b.y) >= kTop) return 0.0;
    const double length = Distance(a, b);
    const int steps = std::clamp(static_cast<int>(length / 60.0) + 1, 1, 200);
    double sum = 0.0;
    for (int i = 0; i < steps; ++i) sum += Density(Lerp(a, b, (i + 0.5) / steps), time);
    return sum * length / steps * kExtinction;
}

double CloudField::Transmittance(const Vec3d& a, const Vec3d& b, double time) const { return std::exp(-OpticalDepth(a, b, time)); }

double CloudField::Coverage() const {
    size_t covered = 0;
    for (int z = 0; z < kSize; ++z) {
        for (int x = 0; x < kSize; ++x) {
            for (int y = 0; y < kLayers; ++y) {
                if (voxels_[(static_cast<size_t>(y) * kSize + static_cast<size_t>(z)) * kSize + static_cast<size_t>(x)] > 60) {
                    ++covered;
                    break;
                }
            }
        }
    }
    return static_cast<double>(covered) / (static_cast<double>(kSize) * kSize);
}

}  // namespace bw
