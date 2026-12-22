#include "render/model_builder.h"

#include <algorithm>
#include <array>

#include "core/random.h"

namespace bw {
namespace {
// Triangles of a grid cell with the corners (row, column), (row, column + 1), (row + 1, column), (row + 1, column + 1).
// The regular order faces along the cross product of the row and column directions.
constexpr std::array<int, 6> kRegular{0, 2, 1, 1, 2, 3}, kFlipped{0, 1, 2, 1, 3, 2};
}  // namespace

uint32_t PackNormal(const Vec3& n) {
    const float sum = std::abs(n.x) + std::abs(n.y) + std::abs(n.z);
    Vec2 p = sum > 1e-9f ? Vec2{n.x / sum, n.y / sum} : Vec2{0.0f, 1.0f};
    if (n.z < 0.0f) p = {(1.0f - std::abs(p.y)) * (p.x >= 0.0f ? 1.0f : -1.0f), (1.0f - std::abs(p.x)) * (p.y >= 0.0f ? 1.0f : -1.0f)};
    const auto pack = [](float v) { return static_cast<uint32_t>(static_cast<uint16_t>(static_cast<int16_t>(std::lround(Clamp(v, -1.0f, 1.0f) * 32767.0f)))); };
    return pack(p.x) | (pack(p.y) << 16);
}

uint16_t ModelBuilder::ChartIndex(const std::string& name, float width, float height, float density) {
    charts_.try_emplace(name, Chart{std::max(width, 0.01f), std::max(height, 0.01f), density});
    for (size_t i = 0; i < chartNames_.size(); ++i) {
        if (chartNames_[i] == name) return static_cast<uint16_t>(i);
    }
    chartNames_.push_back(name);
    return static_cast<uint16_t>(chartNames_.size() - 1);
}

uint32_t ModelBuilder::AddVertex(const Vec3& position, const Vec3& normal, Vec2 uv, const EmitStyle& style, Vec2 panel, uint16_t chart) {
    ModelVertex v;
    v.position = position;
    v.normal = PackNormal(normal);
    v.uv = uv;
    v.data = static_cast<uint32_t>(style.part) | (static_cast<uint32_t>(style.finish) << 8) | (static_cast<uint32_t>(Saturate(style.occlusion) * 255.0f) << 16) |
             (static_cast<uint32_t>(style.layout) << 24);
    v.panel = panel;
    vertices.push_back(v);
    vertexChart_.push_back(chart);
    return static_cast<uint32_t>(vertices.size() - 1);
}

void ModelBuilder::Emit(const Grid& g, const EmitStyle& style, const std::string& chartName) {
    // Chart size from the largest arc lengths in both directions
    float length = 0.0f, girth = 0.0f;
    std::vector<float> rowPosition(static_cast<size_t>(g.rows)), columnPosition(static_cast<size_t>(g.columns));
    for (int c = 0; c < g.columns; ++c) {
        float sum = 0.0f;
        for (int r = 1; r < g.rows; ++r) {
            sum += Distance(g.At(r, c), g.At(r - 1, c));
            rowPosition[static_cast<size_t>(r)] = std::max(rowPosition[static_cast<size_t>(r)], sum);
        }
        length = std::max(length, sum);
    }
    for (int r = 0; r < g.rows; ++r) {
        float sum = 0.0f;
        for (int c = 1; c < g.columns; ++c) {
            sum += Distance(g.At(r, c), g.At(r, c - 1));
            columnPosition[static_cast<size_t>(c)] = std::max(columnPosition[static_cast<size_t>(c)], sum);
        }
        girth = std::max(girth, sum);
    }
    const uint16_t chart = ChartIndex(chartName, girth, length, style.density);
    const auto uvAt = [&](int r, int c) {
        return Vec2{girth > 0 ? columnPosition[static_cast<size_t>(c)] / girth : 0.0f, length > 0 ? rowPosition[static_cast<size_t>(r)] / length : 0.0f};
    };

    const auto normalAt = [&](int r, int c) {
        Vec3 sum;
        // Area weighted average of the adjacent cells
        for (const int dr : {-1, 0}) {
            for (const int dc : {-1, 0}) {
                int r0 = r + dr, c0 = c + dc;
                if (r0 < 0 || r0 + 1 >= g.rows) continue;
                if (c0 < 0) {
                    if (!style.closed) continue;
                    c0 = g.columns - 2;
                }
                if (c0 + 1 >= g.columns) {
                    if (!style.closed) continue;
                    c0 = 0;
                }
                const Vec3 d0 = g.At(r0 + 1, c0 + 1) - g.At(r0, c0), d1 = g.At(r0 + 1, c0) - g.At(r0, c0 + 1);
                sum += Cross(d1, d0);
            }
        }
        return Normalize(style.flip ? -sum : sum, Vec3{0, 1, 0});
    };

    if (style.flat) {
        for (int r = 0; r + 1 < g.rows; ++r) {
            for (int c = 0; c + 1 < g.columns; ++c) {
                if (style.skip && style.skip(r, c)) continue;
                const Vec3 d0 = g.At(r + 1, c + 1) - g.At(r, c), d1 = g.At(r + 1, c) - g.At(r, c + 1);
                Vec3 n = Normalize(Cross(d1, d0), Vec3{0, 1, 0});
                if (style.flip) n = -n;
                uint32_t v[4];
                int i = 0;
                for (const auto& [rr, cc] : {std::pair{r, c}, std::pair{r, c + 1}, std::pair{r + 1, c}, std::pair{r + 1, c + 1}}) {
                    v[i++] = AddVertex(g.At(rr, cc), n, uvAt(rr, cc), style, g.panel[static_cast<size_t>(rr * g.columns + cc)], chart);
                }
                for (const int k : style.flip ? kFlipped : kRegular) indices.push_back(v[k]);
            }
        }
        return;
    }

    std::vector<uint32_t> index(static_cast<size_t>(g.rows * g.columns), UINT32_MAX);
    const auto vertexAt = [&](int r, int c) {
        uint32_t& i = index[static_cast<size_t>(r * g.columns + c)];
        if (i == UINT32_MAX) i = AddVertex(g.At(r, c), normalAt(r, c), uvAt(r, c), style, g.panel[static_cast<size_t>(r * g.columns + c)], chart);
        return i;
    };
    for (int r = 0; r + 1 < g.rows; ++r) {
        for (int c = 0; c + 1 < g.columns; ++c) {
            if (style.skip && style.skip(r, c)) continue;
            const uint32_t v[4] = {vertexAt(r, c), vertexAt(r, c + 1), vertexAt(r + 1, c), vertexAt(r + 1, c + 1)};
            const Vec3 &p0 = g.At(r, c), &p1 = g.At(r, c + 1), &p2 = g.At(r + 1, c), &p3 = g.At(r + 1, c + 1);
            // Collapsed cells at poles and pointed tips keep only the triangle with area.
            const bool first = LengthSq(Cross(p1 - p0, p2 - p0)) > 1e-14f, second = LengthSq(Cross(p1 - p3, p2 - p3)) > 1e-14f;
            const std::array<int, 6>& order = style.flip ? kFlipped : kRegular;
            if (first) indices.insert(indices.end(), {v[order[0]], v[order[1]], v[order[2]]});
            if (second) indices.insert(indices.end(), {v[order[3]], v[order[4]], v[order[5]]});
        }
    }
}

void ModelBuilder::Tube(const std::vector<Vec3>& path, const std::vector<float>& radius, int sides, const EmitStyle& style, const std::string& chart, bool capStart, bool capEnd) {
    const int n = static_cast<int>(path.size());
    // Rings with zero radius close the ends.
    std::vector<Vec3> centers;
    std::vector<float> radii;
    if (capStart) { centers.push_back(path[0]); radii.push_back(0.0f); centers.push_back(path[0]); radii.push_back(radius[0]); }
    for (int i = 0; i < n; ++i) { centers.push_back(path[static_cast<size_t>(i)]); radii.push_back(radius[static_cast<size_t>(i)]); }
    if (capEnd) { centers.push_back(path.back()); radii.push_back(radius.back()); centers.push_back(path.back()); radii.push_back(0.0f); }
    const int rows = static_cast<int>(centers.size());
    Grid g(rows, sides + 1);
    Vec3 u = AnyPerpendicular(Normalize(path[1] - path[0], Vec3{0, 0, 1}));
    float along = 0.0f;
    for (int r = 0; r < rows; ++r) {
        const int i = Clamp(r - (capStart ? 2 : 0), 0, n - 1);
        const Vec3 direction = Normalize(path[static_cast<size_t>(std::min(i + 1, n - 1))] - path[static_cast<size_t>(std::max(i - 1, 0))], Vec3{0, 0, 1});
        u = Normalize(u - direction * Dot(u, direction), AnyPerpendicular(direction));
        const Vec3 v = Cross(direction, u);
        if (r > 0) along += Distance(centers[static_cast<size_t>(r)], centers[static_cast<size_t>(r) - 1]);
        for (int c = 0; c <= sides; ++c) {
            const float a = 2.0f * kPiF * static_cast<float>(c) / static_cast<float>(sides);
            g.At(r, c) = centers[static_cast<size_t>(r)] + (u * std::cos(a) + v * std::sin(a)) * radii[static_cast<size_t>(r)];
            g.Panel(r, c) = {along, a * radii[static_cast<size_t>(r)]};
        }
    }
    EmitStyle s = style;
    s.closed = true;
    s.flip = !style.flip;
    // Separate normals at the caps so that the rims stay crisp
    const auto split = [&](int from, int to, const std::string& name) {
        Grid part(to - from + 1, sides + 1);
        for (int r = from; r <= to; ++r) {
            for (int c = 0; c <= sides; ++c) {
                part.At(r - from, c) = g.At(r, c);
                part.Panel(r - from, c) = g.Panel(r, c);
            }
        }
        Emit(part, s, name);
    };
    const int first = capStart ? 2 : 0, last = rows - 1 - (capEnd ? 2 : 0);
    split(first, last, chart);
    if (capStart) split(0, 1, chart + " start");
    if (capEnd) split(rows - 2, rows - 1, chart + " end");
}

void ModelBuilder::Box(const Vec3& center, const Vec3& half, const Quat& q, const EmitStyle& style, const std::string& chart) {
    const Vec3 axis[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
    const float extent[3] = {half.x, half.y, half.z};
    for (int i = 0; i < 3; ++i) {
        for (const float side : {-1.0f, 1.0f}) {
            const int j = (i + 1) % 3, k = (i + 2) % 3;
            Grid g(2, 2);
            for (int r = 0; r < 2; ++r) {
                for (int c = 0; c < 2; ++c) {
                    const float a = r == 0 ? -1.0f : 1.0f, b = c == 0 ? -1.0f : 1.0f;
                    g.At(r, c) = center + q.Rotate(axis[i] * (extent[i] * side) + axis[j] * (extent[j] * b) + axis[k] * (extent[k] * a));
                    g.Panel(r, c) = {extent[j] * b, extent[k] * a};
                }
            }
            EmitStyle s = style;
            s.flip = side > 0.0f ? !style.flip : style.flip;
            Emit(g, s, chart + (side < 0.0f ? "-" : "+") + static_cast<char>('x' + i));
        }
    }
}

void ModelBuilder::Ellipsoid(const Vec3& center, const Vec3& radius, const Quat& q, const EmitStyle& style, const std::string& chart) {
    const int rows = Steps(12, 5), columns = Steps(18, 7);
    Grid g(rows + 1, columns + 1);
    for (int r = 0; r <= rows; ++r) {
        const float a = kPiF * static_cast<float>(r) / static_cast<float>(rows);
        for (int c = 0; c <= columns; ++c) {
            const float b = 2.0f * kPiF * static_cast<float>(c) / static_cast<float>(columns);
            const Vec3 d{std::sin(a) * std::cos(b), std::cos(a), std::sin(a) * std::sin(b)};
            g.At(r, c) = center + q.Rotate(d * radius);
            g.Panel(r, c) = {b * radius.x, a * radius.y};
        }
    }
    EmitStyle s = style;
    s.closed = true;
    s.flip = !style.flip;
    Emit(g, s, chart);
}

void ModelBuilder::Cap(const std::vector<Vec3>& outline, const Vec3& center, const Vec3& normal, const EmitStyle& style, const std::string& chart) {
    const int n = static_cast<int>(outline.size());
    Grid g(2, n + 1);
    for (int c = 0; c <= n; ++c) {
        g.At(0, c) = center;
        g.At(1, c) = outline[static_cast<size_t>(c % n)];
        g.Panel(1, c) = {static_cast<float>(c) * 0.05f, 0.1f};
    }
    const Vec3 winding = Cross(outline[1] - center, outline[0] - center);
    EmitStyle s = style;
    s.flat = true;
    s.flip = Dot(winding, normal) > 0.0f ? !style.flip : style.flip;
    Emit(g, s, chart);
}

void ModelBuilder::TornEdge(const std::vector<Vec3>& outline, const Vec3& outward, const Vec3& center, float length, const EmitStyle& style, uint32_t seed) {
    Random random(seed, 5);
    const int n = static_cast<int>(outline.size());
    float reach = random.Range(0.2f, 1.0f), curl = random.Range(-0.5f, 0.8f);
    for (int i = 0; i < n; ++i) {
        const Vec3 &a = outline[static_cast<size_t>(i)], &b = outline[static_cast<size_t>((i + 1) % n)];
        if (Distance(a, b) < 1e-4f) continue;
        const float nextReach = random.Range(0.0f, 1.0f) < 0.35f ? random.Range(0.02f, 0.2f) : random.Range(0.35f, 1.0f), nextCurl = random.Range(-0.7f, 0.9f);
        const Vec3 na = Normalize(a - center, outward), nb = Normalize(b - center, outward);
        Grid g(3, 2);
        const auto point = [&](const Vec3& p, const Vec3& normal, float r, float bend, float t) {
            return p + outward * (length * r * t) + normal * (length * r * bend * t * t * 0.6f);
        };
        for (int row = 0; row < 3; ++row) {
            const float t = static_cast<float>(row) * 0.5f;
            g.At(row, 0) = point(a, na, reach, curl, t);
            g.At(row, 1) = point(b, nb, nextReach, nextCurl, t);
            g.Panel(row, 0) = {static_cast<float>(i) * 0.04f, t * length};
            g.Panel(row, 1) = {static_cast<float>(i + 1) * 0.04f, t * length};
        }
        for (const bool flip : {false, true}) {
            EmitStyle s = style;
            s.flat = true;
            s.flip = flip;
            Emit(g, s, "torn metal");
        }
        reach = nextReach;
        curl = nextCurl;
    }
}

void ModelBuilder::Pack(ChartMap& charts, int textureSize) {
    std::vector<Chart*> order;
    float area = 0.0f;
    for (auto& [name, chart] : charts) {
        chart.rotated = chart.height > chart.width;
        order.push_back(&chart);
        area += chart.width * chart.height * chart.density * chart.density;
    }
    const auto extent = [](const Chart& c, float scale, bool vertical) {
        const float along = vertical ? (c.rotated ? c.width : c.height) : (c.rotated ? c.height : c.width);
        return std::max(along * c.density * scale, 3.0f);
    };
    std::sort(order.begin(), order.end(), [&](const Chart* a, const Chart* b) { return extent(*a, 1000.0f, true) > extent(*b, 1000.0f, true); });
    constexpr float kPadding = 6.0f;
    const float size = static_cast<float>(textureSize);
    // Shrink the scale until all shelves fit.
    float scale = std::sqrt(size * size / std::max(area, 1e-6f));
    for (int attempt = 0; attempt < 400; ++attempt, scale *= 0.985f) {
        float x = kPadding, y = kPadding, shelf = 0.0f;
        bool fits = true;
        for (Chart* chart : order) {
            const float w = extent(*chart, scale, false), h = extent(*chart, scale, true);
            if (w > size - 2.0f * kPadding) {
                fits = false;
                break;
            }
            if (x + w + kPadding > size) {
                x = kPadding;
                y += shelf + kPadding;
                shelf = 0.0f;
            }
            if (y + h + kPadding > size) {
                fits = false;
                break;
            }
            chart->x = x / size;
            chart->y = y / size;
            chart->scaleX = w / size;
            chart->scaleY = h / size;
            x += w + kPadding;
            shelf = std::max(shelf, h);
        }
        if (fits) return;
    }
}

void ModelBuilder::ApplyCharts() {
    for (size_t i = 0; i < vertices.size(); ++i) {
        const Chart& c = charts_.at(chartNames_[vertexChart_[i]]);
        Vec2 uv = vertices[i].uv;
        if (c.rotated) uv = {uv.y, uv.x};
        vertices[i].uv = {c.x + uv.x * c.scaleX, c.y + uv.y * c.scaleY};
    }
}

}  // namespace bw
