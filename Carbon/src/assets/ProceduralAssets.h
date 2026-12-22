#pragma once

#include <vector>
#include <array>
#include <cstdint>
#include "core/Math.h"
#include "core/World.h"
#include "core/FlightModel.h"

namespace bw {

struct MeshVertex {
    Vec3 pos{};
    Vec3 normal{0.0f, 1.0f, 0.0f};
    Vec4 tangent{1.0f, 0.0f, 0.0f, 1.0f};
    Vec2 uv{};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // Linear base color multiplier
    // pbr.x = metallic, pbr.y = roughness, pbr.z = atlasBlend (1=sample atlas, 0=pure vertex color), pbr.w = ao
    Vec4 pbr{0.0f, 0.5f, 0.0f, 1.0f};
};

struct MeshData {
    std::vector<MeshVertex> vertices;
    std::vector<uint32_t> indices;
    AABB bounds{};
    float boundingRadius = 1.0f;

    void Clear() {
        vertices.clear();
        indices.clear();
        bounds = AABB{};
        boundingRadius = 1.0f;
    }
    void FinalizeBoundsAndTangents();
};

struct HingedPart {
    MeshData mesh;
    Vec3 pivotLocal{};
    Vec3 axisLocal{1.0f, 0.0f, 0.0f};
};

struct ArticulatedAircraftModel {
    AircraftType type = AircraftType::KestrelK1;

    // Main airframe & damage variants
    MeshData fuselageCore;          // Fuselage, cowling, exhausts, cockpit interior, pilot, wing roots, mast, wire
    MeshData leftWingIntact;
    MeshData leftWingStump;         // Exposed spar, broken ribs, torn skin, dark interior
    MeshData rightWingIntact;
    MeshData rightWingStump;
    MeshData tailIntact;
    MeshData tailStump;

    // Control surfaces rotating around exact local hinges
    HingedPart leftAileron;
    HingedPart rightAileron;
    HingedPart leftFlap;
    HingedPart rightFlap;
    HingedPart elevator;
    HingedPart rudder;

    // Retractable landing gear, doors & rotating wheels
    HingedPart leftGearStrut;
    HingedPart rightGearStrut;
    HingedPart tailGearStrut;
    HingedPart leftGearDoor;
    HingedPart rightGearDoor;
    HingedPart leftWheel;
    HingedPart rightWheel;
    HingedPart tailWheel;

    // Propeller(s): 1 for Kestrel/Viper, 2 independent positions for Manta
    int numProps = 1;
    std::array<Vec3, 2> propHubLocal{};
    MeshData propSpinner;
    MeshData propBladesLowRpm;      // Individual twisted blades with painted tips
    MeshData propBlurDiskHighRpm;   // Translucent swept propeller disk + faint tip ring

    // Curved transparent canopy glazing (rendered in transparent pass with cubemap reflections)
    MeshData canopyGlass;

    // Kestrel underwing rocket rails & removable rockets
    MeshData rocketRail;
    MeshData rocketBody;

    // Distance LODs
    MeshData lod1Mesh;              // 250 - 900 m
    MeshData lod2Mesh;              // > 900 m
};

struct RgbaImage {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> pixels; // RGBA8
};

struct ProceduralTextureSet {
    // 2048x2048 procedural atlas:
    // Quadrant (0,0)-(0.5,0.5): Kestrel K-1 brushed aluminum, navy spine, red band, yellow nose, "07", compass star emblem, rivets
    // Quadrant (0.5,0)-(1.0,0.5): Viper V-3 dark olive/gray, orange nose, diagonal white tail stripes, orange diamond emblem
    // Quadrant (0,0.5)-(0.5,1.0): Manta M-2 blue-gray maritime camo, orange rings, white chevrons, orange diamond emblem
    // Quadrant (0.5,0.5)-(1.0,1.0): Runway asphalt + "36"/"18" markings + tire streaks + building facade/roof details
    RgbaImage albedoSrgb;
    RgbaImage normalLinear;
    RgbaImage metallicRoughnessAo; // R=metallic, G=roughness, B=AO, A=255
};

struct AllProceduralAssets {
    std::array<ArticulatedAircraftModel, 3> aircraft; // Index by static_cast<size_t>(AircraftType)

    // Debris & weapon meshes
    std::array<MeshData, 3> detachedWingMesh;
    std::array<MeshData, 3> detachedTailMesh;
    MeshData debrisCowlingPanel;
    MeshData debrisPropBlade;
    MeshData debrisEngineBlock;
    MeshData debrisMetalShard;
    MeshData activeRocketMesh;
    MeshData tracerBoltMesh;

    // World & Scenery meshes
    MeshData terrainMesh;
    MeshData runwayOverlayMesh;
    MeshData oceanGridMesh;
    MeshData windsockPoleMesh;
    MeshData windsockConeMesh; // Animated by wind in vertex shader
    MeshData treeMesh;
    std::array<MeshData, 16> sceneryMeshes; // Indexed by SceneryKind

    ProceduralTextureSet textures;
};

// Geometry helper primitives shared across generators
namespace geom {

void AppendBox(
    MeshData& dst,
    const Vec3& center,
    const Vec3& halfExtents,
    const Vec4& color,
    const Vec4& pbr,
    const Quat& rot = Quat::Identity(),
    const Vec2& uvMin = {0.0f, 0.0f},
    const Vec2& uvMax = {0.0f, 0.0f});

void AppendCylinder(
    MeshData& dst,
    const Vec3& p0,
    const Vec3& p1,
    float r0,
    float r1,
    int slices,
    const Vec4& color,
    const Vec4& pbr,
    bool capStart = true,
    bool capEnd = true);

struct LoftSection {
    float z = 0.0f;
    float centerY = 0.0f;
    float halfWidth = 0.5f;
    float topHeight = 0.5f;
    float bottomDepth = 0.5f;
    float roundness = 1.0f; // 1.0 = ellipse, <1 = fuller boxier corners, >1 = pinched
};

// Loft a multi-station fuselage with automatic UV mapping into a target atlas UV rect!
void AppendLoftedFuselage(
    MeshData& dst,
    const LoftSection* sections,
    int numSections,
    int radialSegments,
    const Vec4& baseColor,
    const Vec4& pbr,
    const Vec2& atlasUvMin,
    const Vec2& atlasUvMax,
    bool capFront = true,
    bool capBack = true);

// Build a cambered NACA-style 3D airfoil wing panel with real thickness, rounded leading edge,
// razor trailing edge, taper, sweep, dihedral, and rounded or clipped wingtip!
void AppendAirfoilWing(
    MeshData& dst,
    const Vec3& rootChordLeadPos,
    float rootChord,
    float rootThicknessFrac,
    const Vec3& tipChordLeadPos,
    float tipChord,
    float tipThicknessFrac,
    float camberFrac,
    bool roundedTip,
    int spanSegments,
    int profileSegments,
    const Vec4& topColor,
    const Vec4& bottomColor,
    const Vec4& pbr,
    const Vec2& atlasUvMin,
    const Vec2& atlasUvMax);

} // namespace geom

void GenerateProceduralTextureSet(ProceduralTextureSet& outTextures);
void GenerateAircraftModel(AircraftType type, ArticulatedAircraftModel& outModel, MeshData& outDetachedWing, MeshData& outDetachedTail);
void GenerateWorldAndSceneryMeshes(const World& world, AllProceduralAssets& outAssets);
void GenerateAllProceduralAssets(const World& world, AllProceduralAssets& outAssets);

} // namespace bw
