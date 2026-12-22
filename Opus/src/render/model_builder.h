// Procedural mesh construction for the aircraft: lofted grids, wings with thickness, tubes and torn edges.
#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/math.h"

namespace bw {

/// Surface finish understood by shaders/aircraft_paint.glsl.
enum class Finish : uint8_t {
    Skin, Spinner, CowlRing, Steel, Chrome, Rubber, Interior, Engine, Exhaust, Cockpit, Cloth, Leather, Blade, BladeTip, Torn, RocketBody, RocketHead,
    LightRed, LightGreen, LightWhite, Hub, Panel, Harness, Frame, Barrel, Glazing, Face, Count
};

/// Tells the paint shader how the unrolled coordinates of a surface are laid out.
enum class Layout : uint8_t { Plain, Fuselage, Wing, Tail, Fin, Nacelle, Cowling };

struct ModelVertex {
    Vec3 position;
    uint32_t normal{};       ///< Octahedral, two signed 16-bit values
    Vec2 uv;
    uint32_t data{};         ///< Part, finish, occlusion and layout, 8 bits each
    Vec2 panel;              ///< Unrolled surface coordinates in meters, used while painting
};
static_assert(sizeof(ModelVertex) == 36);

uint32_t PackNormal(const Vec3& n);

/// Rectangular grid of surface points. Rows follow the length of the shape, columns its cross section.
struct Grid {
    int rows{}, columns{};
    std::vector<Vec3> points;
    std::vector<Vec2> panel;
    Grid(int r, int c) : rows(r), columns(c), points(static_cast<size_t>(r * c)), panel(static_cast<size_t>(r * c)) {}
    Vec3& At(int r, int c) { return points[static_cast<size_t>(r * columns + c)]; }
    const Vec3& At(int r, int c) const { return points[static_cast<size_t>(r * columns + c)]; }
    Vec2& Panel(int r, int c) { return panel[static_cast<size_t>(r * columns + c)]; }
};

struct EmitStyle {
    uint8_t part{};
    Finish finish{Finish::Skin};
    Layout layout{Layout::Plain};
    bool flip{};                 ///< Reverses the winding
    bool closed{};               ///< The last column repeats the first one, normals are averaged across the seam
    bool flat{};                 ///< Faceted shading
    float occlusion{1.0f};
    float density{1.0f};         ///< Relative texture resolution
    std::function<bool(int row, int column)> skip;    ///< Leaves out single cells
};

class ModelBuilder {
public:
    /// `charts` keeps the texture layout and is shared by all levels of detail of one aircraft.
    struct Chart {
        float width{}, height{};       ///< Size in meters
        float density{1.0f};
        float x{}, y{}, scaleX{}, scaleY{};
        bool rotated{};
    };
    using ChartMap = std::map<std::string, Chart>;

    ModelBuilder(ChartMap& charts, float detail) : charts_(charts), detail_(detail) {}

    /// Number of subdivisions for the current level of detail.
    int Steps(int full, int minimum = 2) const { return std::max(static_cast<int>(static_cast<float>(full) * detail_ + 0.5f), minimum); }
    float Detail() const { return detail_; }

    void Emit(const Grid& grid, const EmitStyle& style, const std::string& chart);
    /// Surface of revolution or tube along a path with one radius per point.
    void Tube(const std::vector<Vec3>& path, const std::vector<float>& radius, int sides, const EmitStyle& style, const std::string& chart, bool capStart = true, bool capEnd = true);
    void Box(const Vec3& center, const Vec3& half, const Quat& orientation, const EmitStyle& style, const std::string& chart);
    void Ellipsoid(const Vec3& center, const Vec3& radius, const Quat& orientation, const EmitStyle& style, const std::string& chart);
    /// Fan that closes a planar outline.
    void Cap(const std::vector<Vec3>& outline, const Vec3& center, const Vec3& normal, const EmitStyle& style, const std::string& chart);
    /// Jagged strips of bent skin that follow an outline.
    void TornEdge(const std::vector<Vec3>& outline, const Vec3& outward, const Vec3& center, float length, const EmitStyle& style, uint32_t seed);

    /// Assigns texture space to all charts. Call once after the most detailed level was built.
    static void Pack(ChartMap& charts, int textureSize);
    /// Rewrites the chart-local coordinates of all vertices into texture coordinates.
    void ApplyCharts();

    std::vector<ModelVertex> vertices;
    std::vector<uint32_t> indices;

private:
    uint32_t AddVertex(const Vec3& position, const Vec3& normal, Vec2 uv, const EmitStyle& style, Vec2 panel, uint16_t chart);

    ChartMap& charts_;
    float detail_;
    std::vector<uint16_t> vertexChart_;
    std::vector<std::string> chartNames_;
    uint16_t ChartIndex(const std::string& name, float width, float height, float density);
};

}  // namespace bw
