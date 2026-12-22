// BREAKWATER - procedural aircraft models: geometry, moving parts, levels of detail and painted surfaces
// for the Kestrel K-1, the Viper V-3 and the Manta M-2. All three are original designs built by code.
#pragma once

#include <cstdint>
#include <vector>

#include "render/mesh.h"
#include "sim/flight.h"
#include "sim/sim.h"

namespace bw {

constexpr int kMaxModelParts = 48;
constexpr int kModelLods = 3;

enum class PartRole : uint8_t {
    Fixed, AileronL, AileronR, FlapL, FlapR, Elevator, Rudder, Propeller, GearLeg, Wheel, TailLeg, TailWheel, GearDoor, Rocket
};

enum class PartShow : uint8_t { Always, WhenDetached, WhenAttached, WhenEngineDead };

struct ModelPart {
    PartRole role = PartRole::Fixed;
    Component component = CompFuselage; // losing this component removes the part from the airframe
    PartShow show = PartShow::Always;
    Component showComponent = CompFuselage;
    Vec3 pivot;                 // a point on the hinge line or rotation axis (body frame)
    Vec3 axis{1.0f, 0.0f, 0.0f};
    float travel = 0.0f;        // radians at full deflection (or full retraction)
    int index = 0;              // engine, wheel or rocket rail index; side for doors
    int parent = -1;            // part whose motion this part follows (wheels follow their leg)
    float extra = 0.0f;         // role specific (leg: oleo shortening when retracted)
};

struct ModelLod {
    uint32_t firstIndex[CompCount] = {};   // opaque geometry grouped by component
    uint32_t indexCount[CompCount] = {};
    uint32_t opaqueFirst = 0, opaqueCount = 0;
    uint32_t glassFirst = 0, glassCount = 0;
    uint32_t diskFirst = 0, diskCount = 0; // translucent propeller disks
    uint32_t triangles = 0;
};

struct AircraftModel {
    AircraftType type = AircraftType::Kestrel;
    std::vector<ModelPart> parts;
    ModelLod lods[kModelLods];
    float radius = 8.0f;
    int diskPart[2] = {-1, -1};
    Vec3 wingRootL, wingRootR;  // break positions used for detached sections
    Vec3 navLights[3];          // left (red), right (green), tail (white)
};

struct PaintAtlas {
    int size = 0;
    std::vector<uint8_t> albedo;  // RGBA8: base color, alpha = metalness
    std::vector<uint8_t> normal;  // RGBA8: tangent space normal xy, roughness, ambient occlusion
};

// Builds the three levels of detail of one aircraft into 'mesh' (appended) and paints its atlas.
void buildAircraftModel(AircraftType type, int atlasSize, AircraftModel& model, MeshData& mesh, PaintAtlas& atlas);

// Part transforms in the body frame for a live aircraft (hidden parts receive a zero matrix).
void aircraftPartMatrices(const AircraftModel& model, const Aircraft& a, float presentationTime, Mat4 out[kMaxModelParts]);
// Part transforms for a detached section: parts of the section are fixed in place, all others are hidden.
void debrisPartMatrices(const AircraftModel& model, DebrisKind kind, uint32_t detachedMask, Mat4 out[kMaxModelParts]);

// Generic meshes shared by all types (built into the scenery vertex format).
void buildDebrisPanel(MeshData& mesh);
void buildRocketMesh(MeshData& mesh);

} // namespace bw
