// Parametric shapes the aircraft are assembled from: fuselage sections, airfoils and canopies.
#pragma once

#include <vector>

#include "render/aircraft_model.h"

namespace bw::shape {

inline float SignedPower(float v, float e) { return v < 0.0f ? -std::pow(-v, e) : std::pow(v, e); }

/// Cross section of a fuselage or nacelle: widest height, half width, heights above and below, squareness.
struct Station {
    float z{}, center{}, width{}, up{}, down{}, power{2.0f};
};

/// Smooth body defined by a few cross sections.
class Body {
public:
    explicit Body(std::vector<Station> stations, float offsetX = 0.0f) : stations_(std::move(stations)), offsetX_(offsetX) {}
    Station At(float z) const;
    /// Surface point. The angle runs from -90 degrees (bottom) over the right side to the top and back down on the left.
    Vec3 Point(float z, float angle, float inset = 0.0f) const;
    /// Height of the upper surface at a lateral distance from the axis.
    float Top(float z, float x) const;
    /// Angle at which the upper surface reaches a lateral distance.
    float AngleAt(float z, float x) const;
    std::vector<Vec3> Outline(float z, int count, float inset = 0.0f) const;
    float OffsetX() const { return offsetX_; }
    float First() const { return stations_.front().z; }
    float Last() const { return stations_.back().z; }

private:
    std::vector<Station> stations_;
    float offsetX_;
};

struct FoilKey {
    float s{};                          ///< Distance from the root along the span
    float lead{}, trail{};              ///< Edges along the body z axis
    float offset{};                     ///< Displacement along the thickness direction, used for dihedral
    float thickness{0.12f}, camber{};
};

/// Tapered lifting surface with real thickness and shaped tips.
struct Foil {
    Vec3 root;
    Vec3 span{1, 0, 0}, thick{0, 1, 0};
    std::vector<FoilKey> keys;
    float tipBegin{}, tipEnd{}, tipPower{2.0f};

    FoilKey At(float s) const;
    /// `side` is +1 for the surface facing the thickness direction and -1 for the opposite one.
    Vec3 Point(float s, float c, float side, float inset = 0.0f) const;
    std::vector<Vec3> Outline(float s, int count, float inset = 0.0f) const;
    /// True when the regular grid order of EmitFoil faces inward.
    bool Mirrored() const { return Dot(Cross(span, Vec3{0, 0, -1}), thick) < 0.0f; }
};

struct ControlCut {
    float s0{}, s1{}, hinge{};
    uint8_t part{};
};
struct SkinHole { float s0{}, s1{}, c0{}, c1{}; };

/// Main surface with coves for the control surfaces and openings in the lower skin.
void EmitFoil(ModelBuilder& b, const Foil& foil, float s0, float s1, const EmitStyle& style, const std::string& chart, const std::vector<ControlCut>& cuts,
              const std::vector<SkinHole>& holes, bool capEnd);
/// Separate aileron, flap, elevator or rudder. Returns its hinge.
Hinge EmitControl(ModelBuilder& b, const Foil& foil, const ControlCut& cut, const EmitStyle& style, const std::string& chart);
/// Closed door cut from the lower skin.
void EmitSkinPanel(ModelBuilder& b, const Foil& foil, const SkinHole& hole, float thickness, const EmitStyle& style, const std::string& chart);
/// Dark compartment behind an opening in the lower skin.
void EmitWell(ModelBuilder& b, const Foil& foil, const SkinHole& hole, uint8_t part, const std::string& chart);

struct Opening { float z0{}, z1{}, halfWidth{}; };
void EmitBody(ModelBuilder& b, const Body& body, float z0, float z1, int rows, int columns, const EmitStyle& style, const std::string& chart, const Opening* opening = nullptr);
/// Curved transition between the upper wing surface and the fuselage side.
void EmitFillet(ModelBuilder& b, const Foil& foil, const Body& body, float reach, float rise, const EmitStyle& style, const std::string& chart);

/// Torn skin, recessed bulkhead and broken spars at a structural break.
void EmitBreak(ModelBuilder& b, const std::vector<Vec3>& outline, const Vec3& outward, uint8_t part, float scale, uint32_t seed, const std::vector<Vec3>& spars);

struct CanopyKey { float z{}, width{}, top{}; };
struct Canopy {
    const Body* body{};
    std::vector<CanopyKey> keys;
    float power{2.2f};
    int facets{};               ///< Greater than zero selects flat panels
    float bulge{0.05f};

    CanopyKey At(float z) const;
    Vec3 Point(float z, float a, float offset) const;   ///< `a` in [0, 1] from the right sill over the top to the left sill
};
void EmitGlass(ModelBuilder& glass, const Canopy& canopy, int rows, int columns, const EmitStyle& style, const std::string& chart);
/// Metal strip that follows the canopy surface.
void EmitFrame(ModelBuilder& b, const Canopy& canopy, float z0, float z1, float a0, float a1, uint8_t part);
/// Thin longitudinal frame from one canopy station to another at a constant position across the section.
void EmitPost(ModelBuilder& b, const Canopy& canopy, float z0, float z1, float a, float width, uint8_t part);

}  // namespace bw::shape
