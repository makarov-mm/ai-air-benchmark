// Three-dimensional cumulus density shared by the renderer and the AI visibility checks.
#pragma once

#include <cstdint>
#include <vector>

#include "core/math.h"

namespace bw {

class CloudField {
public:
    // The field repeats horizontally with this period, so clouds continue to the horizon.
    static constexpr int kSize = 512;             ///< Cells along x and z.
    static constexpr int kLayers = 32;            ///< Cells along the altitude axis.
    static constexpr double kCell = 80.0;         ///< Horizontal cell size in meters.
    static constexpr double kLayer = 60.0;        ///< Vertical cell size in meters.
    static constexpr double kPeriod = kSize * kCell;
    static constexpr double kMinX = -kPeriod * 0.5;
    static constexpr double kMinZ = -kPeriod * 0.5 - 3500.0;
    static constexpr double kBottom = 480.0;
    static constexpr double kTop = kBottom + kLayers * kLayer;
    static constexpr double kExtinction = 0.034;  ///< Peak extinction per meter.
    // Reduced grid with the distance to the nearest cloud, used to skip empty air
    static constexpr int kSkipSize = 128;
    static constexpr int kSkipLayers = 8;
    static constexpr double kSkipRange = 2550.0;  ///< Largest encoded distance in meters.

    void Generate();

    /// Normalized density in [0, 1] at a world position. Clouds drift with the wind.
    double Density(const Vec3d& p, double time) const;
    /// Optical depth between two points through the coarse field.
    double OpticalDepth(const Vec3d& a, const Vec3d& b, double time) const;
    /// Fraction of light that travels between two points without scattering.
    double Transmittance(const Vec3d& a, const Vec3d& b, double time) const;
    /// Fraction of the sky covered by cloud when seen from directly below.
    double Coverage() const;

    const std::vector<uint8_t>& Voxels() const { return voxels_; }
    const std::vector<uint8_t>& SkipDistances() const { return skip_; }

private:
    std::vector<uint8_t> voxels_;
    std::vector<uint8_t> skip_;
};

}  // namespace bw
