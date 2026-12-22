// Deterministic archipelago elevation shared by physics, AI, navigation and rendering.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

#include "core/math.h"

namespace bw {

class Terrain {
public:
    // Fine grid around the playable area
    static constexpr int kFineCells = 4096;
    static constexpr double kFineCell = 6.0;
    static constexpr double kFineMinX = -12288.0;
    static constexpr double kFineMinZ = -15788.0;
    // Coarse grid for the outer scenery
    static constexpr int kCoarseCells = 2048;
    static constexpr double kCoarseCell = 48.0;
    static constexpr double kCoarseMinX = -49152.0;
    static constexpr double kCoarseMinZ = -52652.0;
    // Helper maps for rendering, covering the fine grid at 12 m per texel
    static constexpr int kHelperSize = 2048;
    static constexpr float kShoreRange = 255.0f;  ///< Largest encoded distance to the shoreline in meters.

    /// Computes the elevation grids. Rendering additionally needs the surface maps.
    void Generate(bool withSurfaceMaps);

    /// Ground elevation above sea level. Negative values lie below the water.
    double Height(double x, double z) const;
    double Height(const Vec3d& p) const { return Height(p.x, p.z); }
    /// Elevation of the ground or the calm sea, whichever is higher.
    double SurfaceHeight(double x, double z) const { return std::max(Height(x, z), 0.0); }
    Vec3d Normal(double x, double z) const;
    bool IsWater(double x, double z) const { return Height(x, z) <= 0.0; }

    /// First intersection of a segment with the ground or the sea. Returns false when the segment is clear.
    bool IntersectSegment(const Vec3d& a, const Vec3d& b, double& t) const;
    /// True when no terrain blocks the view between two points.
    bool LineOfSight(const Vec3d& a, const Vec3d& b) const;
    /// Highest surface along a straight ground track.
    double MaxHeightAlong(const Vec3d& a, const Vec3d& b, int samples) const;

    float ForestDensity(double x, double z) const { return SampleSurface(x, z, 0); }
    float FieldMask(double x, double z) const { return SampleSurface(x, z, 1); }

    const std::vector<float>& FineHeights() const { return fine_; }
    const std::vector<float>& CoarseHeights() const { return coarse_; }
    /// RGBA8: forest density, field mask, signed road distance (0.5 = edge, 8 m range), settlement.
    const std::vector<uint32_t>& FineSurface() const { return fineSurface_; }
    const std::vector<uint32_t>& CoarseSurface() const { return coarseSurface_; }
    /// Highest altitude that lies in the shadow of distant terrain for the fixed sun.
    const std::vector<float>& ShadowHeights() const { return shadowHeights_; }
    /// Distance to the nearest shoreline in meters, 0 to kShoreRange.
    const std::vector<uint8_t>& ShoreDistance() const { return shoreDistance_; }

private:
    float SampleSurface(double x, double z, int channel) const;
    void RaiseBreakwaters();
    void BuildSurfaceMaps();
    void BuildShadowHeights();
    void BuildShoreDistance();

    std::vector<float> fine_, coarse_, shadowHeights_;
    std::vector<uint32_t> fineSurface_, coarseSurface_;
    std::vector<uint8_t> shoreDistance_;
};

}  // namespace bw
