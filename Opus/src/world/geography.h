// Fixed geography of the Harbor Patrol mission. Positions follow the design document:
// (east, north, altitude) in meters with the origin at sea level below the runway midpoint.
#pragma once

#include <span>
#include <vector>

#include "core/math.h"

namespace bw::geo {

// Home airfield
inline constexpr double kRunwayLength = 1600.0;
inline constexpr double kRunwayHalfLength = kRunwayLength * 0.5;
inline constexpr double kRunwayWidth = 44.0;
inline constexpr double kRunwayHalfWidth = kRunwayWidth * 0.5;
inline constexpr double kRunwayAltitude = 18.0;
inline constexpr double kPlayerStartNorth = -690.0;
inline constexpr double kNorthShore = 1150.0;

// Landmarks
inline constexpr Vec3d kLighthouse = FromEna(1150.0, 1450.0, 62.0);
inline constexpr Vec3d kHarborCenter = FromEna(-1500.0, 2600.0, 0.0);
inline constexpr Vec3d kNorthIslandCenter = FromEna(350.0, 6300.0, 0.0);
inline constexpr double kRidgeAltitude = 420.0;
inline constexpr Vec3d kChannelMarker = FromEna(0.0, 3200.0, 550.0);
inline constexpr Vec3d kApproachMarker = FromEna(0.0, -kRunwayHalfLength - 2500.0, kRunwayAltitude + 160.0);

// Playable volume
inline constexpr Vec2d kPatrolCenterEastNorth{0.0, 3500.0};
inline constexpr double kPatrolRadius = 12000.0;
inline constexpr double kPatrolCeiling = 4000.0;
inline constexpr double kPatrolLateralWarning = 1000.0;
inline constexpr double kPatrolCeilingWarning = 300.0;

// Fixed late afternoon light and a gentle northerly breeze
inline constexpr double kSunAzimuth = Radians(285.0);
inline constexpr double kSunElevation = Radians(22.0);
inline constexpr Vec3d kWind{0.0, 0.0, 3.0};  ///< Air moves toward the south (+z).

/// Unit vector from the ground toward the sun.
inline Vec3d SunDirection() {
    return {std::sin(kSunAzimuth) * std::cos(kSunElevation), std::sin(kSunElevation),
            -std::cos(kSunAzimuth) * std::cos(kSunElevation)};
}

/// True when a point lies above the runway rectangle.
inline bool OnRunway(const Vec3d& p, double margin = 0.0) {
    return std::abs(p.x) <= kRunwayHalfWidth + margin && std::abs(p.z) <= kRunwayHalfLength + margin;
}

/// Smooth road or path centerline in (east, north).
struct Road {
    std::vector<Vec2> points;
    float width{};
    bool paved{};
};
const std::vector<Road>& Roads();

/// Catmull-Rom interpolation through control points with roughly constant spacing.
std::vector<Vec2> SampleSpline(std::span<const Vec2> control, bool closed, float spacing);

/// Shortest distance from a point to a polyline. Optionally returns the normalized position along it.
float DistanceToPolyline(std::span<const Vec2> line, Vec2 p, float* along = nullptr);

// Harbor structures in (east, north)
std::span<const Vec2> NorthBreakwater();
std::span<const Vec2> SouthBreakwater();
inline constexpr float kBreakwaterCrest = 3.4f;
inline constexpr float kQuayAltitude = 3.2f;
inline constexpr float kQuayEdgeEast = -1806.0f;

// Village and farmland on North Island
inline constexpr Vec2 kVillageCenter{-420.0f, 5640.0f};

/// Warped grid that defines field parcels. Identical formulas exist in shaders/terrain_common.glsl.
Vec2 FieldGrid(Vec2 eastNorth);
/// Inverse of FieldGrid.
Vec2 FieldGridInverse(Vec2 grid);

}  // namespace bw::geo
