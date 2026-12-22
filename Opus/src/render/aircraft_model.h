// The three aircraft designs: geometry, moving parts and texture layout.
#pragma once

#include <array>
#include <vector>

#include "render/model_builder.h"
#include "sim/aircraft_spec.h"

namespace bw {

/// Rigidly moving pieces of an aircraft. Vertices are stored in body coordinates of the parked aircraft.
enum ModelPart : uint8_t {
    PartBody, PartNose, PartTail, PartWingL, PartWingR,
    PartAileronL, PartAileronR, PartFlapL, PartFlapR, PartElevator, PartRudderL, PartRudderR,
    PartPropL, PartPropR,
    PartStrutL, PartStrutR, PartOleoL, PartOleoR, PartWheelL, PartWheelR, PartLegDoorL, PartLegDoorR, PartInnerDoorL, PartInnerDoorR,
    PartTailStrut, PartTailWheel,
    PartRocket0, PartRocket7 = PartRocket0 + 7,
    PartCanopy, PartCowl, PartEngineL, PartEngineR,
    PartStubWingL, PartStubWingR, PartStubTail, PartStubNose,       ///< Broken structure on the remaining airframe
    PartTornWingL, PartTornWingR, PartTornTail, PartTornNose,       ///< Broken structure on the detached section
    PartStubEngineL, PartStubEngineR,
    PartTailDoorL, PartTailDoorR,
    PartCount
};
inline constexpr int kModelLods = 3;

struct Hinge {
    Vec3 pivot;
    Vec3 axis{1, 0, 0};
};

struct AircraftModel {
    struct Range { uint32_t first{}, count{}; };
    struct Lod { Range opaque, glass; };
    struct GearLeg {
        Vec3 pivot;             ///< Retraction hinge
        Vec3 axis;              ///< Positive rotation by `angle` retracts the leg
        float angle{};
        Vec3 slide;             ///< Direction in which the oleo compresses
        Vec3 wheel;             ///< Axle center with the strut extended
        float radius{};
        Hinge innerDoor;
        float innerDoorAngle{};
    };

    AircraftType type{};
    std::vector<ModelVertex> vertices;
    std::vector<uint32_t> indices;
    std::array<Lod, kModelLods> lods{};
    std::array<Hinge, PartCount> hinges{};
    std::array<GearLeg, 3> gear{};
    std::vector<Vec3> exhausts;
    std::array<Vec3, 3> navigationLights{};     ///< Left, right, tail
    int textureSize{};
    float propRadius{};
    int engines{1};
};

AircraftModel BuildAircraftModel(AircraftType type, int textureSize);

}  // namespace bw
