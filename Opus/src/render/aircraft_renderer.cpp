#include "render/aircraft_renderer.h"

#include <algorithm>
#include <cstring>

#include "core/parallel.h"
#include "render/terrain_renderer.h"

namespace bw {
namespace {

/// Rigid motion p -> q * p + t.
struct Motion {
    Quat q;
    Vec3 t;
    Vec3 Apply(const Vec3& p) const { return q.Rotate(p) + t; }
    static Motion About(const Vec3& pivot, const Vec3& axis, float angle) {
        const Quat r = Quat::AxisAngle(axis, angle);
        return {r, pivot - r.Rotate(pivot)};
    }
    static Motion Shift(const Vec3& offset) { return {{}, offset}; }
    /// Applies `first` and then this motion.
    Motion operator*(const Motion& first) const { return {q * first.q, q.Rotate(first.t) + t}; }
};

struct PartMatrix { Vec3 x, y, z, offset; };
struct MarkData { Vec3 position; float radius; Vec3 normal; uint32_t kind; };
struct InstanceData {
    PartMatrix parts[PartCount];
    Vec3 center;
    float bladeFade;
    uint32_t albedo, surface, type, markCount;
    float exhaustHeat, lights, fade, unused;
    MarkData marks[kMaxMarks];
};
static_assert(PartCount == 50 && kMaxMarks == 72, "Keep shaders/aircraft_common.glsl in sync");

using PartMask = uint64_t;
constexpr PartMask Bit(int part) { return PartMask{1} << part; }

constexpr PartMask kGearLeft = Bit(PartStrutL) | Bit(PartOleoL) | Bit(PartWheelL) | Bit(PartLegDoorL);
constexpr PartMask kGearRight = Bit(PartStrutR) | Bit(PartOleoR) | Bit(PartWheelR) | Bit(PartLegDoorR);
constexpr PartMask kWingLeft = Bit(PartWingL) | Bit(PartAileronL) | Bit(PartFlapL);
constexpr PartMask kWingRight = Bit(PartWingR) | Bit(PartAileronR) | Bit(PartFlapR);
constexpr PartMask kTail = Bit(PartTail) | Bit(PartElevator) | Bit(PartRudderL) | Bit(PartRudderR) | Bit(PartTailStrut) | Bit(PartTailWheel) | Bit(PartTailDoorL) | Bit(PartTailDoorR);
constexpr PartMask kRocketsLeft = Bit(PartRocket0) | Bit(PartRocket0 + 2) | Bit(PartRocket0 + 4) | Bit(PartRocket0 + 6);
constexpr PartMask kRocketsRight = kRocketsLeft << 1;
constexpr PartMask kBreaks = Bit(PartStubWingL) | Bit(PartStubWingR) | Bit(PartStubTail) | Bit(PartStubNose) | Bit(PartTornWingL) | Bit(PartTornWingR) | Bit(PartTornTail) | Bit(PartTornNose) |
                             Bit(PartStubEngineL) | Bit(PartStubEngineR);
constexpr PartMask kAll = (PartMask{1} << PartCount) - 1;

/// Parts of an aircraft that are still attached.
PartMask AttachedParts(const AircraftSpec& spec, const std::array<bool, kPartCount>& lost) {
    PartMask mask = kAll & ~kBreaks;
    const bool manta = spec.type == AircraftType::Manta;
    if (lost[Index(Part::WingLeft)]) mask = (mask & ~(kWingLeft | kRocketsLeft | (manta ? 0 : kGearLeft))) | Bit(PartStubWingL);
    if (lost[Index(Part::WingRight)]) mask = (mask & ~(kWingRight | kRocketsRight | (manta ? 0 : kGearRight))) | Bit(PartStubWingR);
    if (lost[Index(Part::Tail)]) mask = (mask & ~kTail) | Bit(PartStubTail);
    if (manta) {
        if (lost[Index(Part::EngineLeft)]) mask = (mask & ~(Bit(PartEngineL) | Bit(PartPropL))) | Bit(PartStubEngineL);
        if (lost[Index(Part::EngineRight)]) mask = (mask & ~(Bit(PartEngineR) | Bit(PartPropR))) | Bit(PartStubEngineR);
    }
    return mask;
}

/// Parts that belong to a detached section.
PartMask SectionParts(const AircraftSpec& spec, Section section, const std::array<bool, kPartCount>& lost) {
    const bool manta = spec.type == AircraftType::Manta;
    switch (section) {
    case Section::WingLeft: return kWingLeft | kRocketsLeft | Bit(PartTornWingL) | (manta ? 0 : kGearLeft);
    case Section::WingRight: return kWingRight | kRocketsRight | Bit(PartTornWingR) | (manta ? 0 : kGearRight);
    case Section::Tail: return kTail | Bit(PartTornTail);
    case Section::Nose: return Bit(PartNose) | Bit(PartTornNose);
    case Section::Propeller: return Bit(PartPropL);
    case Section::PropellerRight: return Bit(PartPropR);
    case Section::Canopy: return Bit(PartCanopy);
    case Section::EngineLeft: return Bit(PartEngineL);
    case Section::EngineRight: return Bit(PartEngineR);
    case Section::Center: {
        PartMask mask = Bit(PartBody) | Bit(PartInnerDoorL) | Bit(PartInnerDoorR) | Bit(PartStubTail) | Bit(PartStubNose) | Bit(PartStubWingL) | Bit(PartStubWingR);
        if (manta) mask |= Bit(PartStubEngineL) | Bit(PartStubEngineR) | kGearLeft | kGearRight;
        static_cast<void>(lost);
        return mask;
    }
    default: return 0;
    }
}

/// Motions of all parts relative to the parked airframe.
void PoseParts(const AircraftModel& model, const AircraftView& view, std::array<Motion, PartCount>& out) {
    out.fill({});
    const auto hinge = [&](int part, float degrees) {
        const Hinge& h = model.hinges[static_cast<size_t>(part)];
        out[static_cast<size_t>(part)] = Motion::About(h.pivot, h.axis, Radians(degrees));
    };
    hinge(PartAileronL, 21.0f * view.aileron);
    hinge(PartAileronR, -21.0f * view.aileron);
    hinge(PartFlapL, 38.0f * view.flap);
    hinge(PartFlapR, 38.0f * view.flap);
    hinge(PartElevator, -24.0f * view.elevator);
    hinge(PartRudderL, 25.0f * view.rudder);
    hinge(PartRudderR, 25.0f * view.rudder);
    // Seen from behind the propellers turn clockwise, on the Manta the right one is mirrored.
    hinge(PartPropL, -Degrees(view.propAngle[0]));
    hinge(PartPropR, Degrees(view.propAngle[1]));

    const float travel = view.gear, fold = 1.0f - SmoothStep(0.14f, 0.86f, travel);
    const float door = SmoothStep(0.0f, 0.14f, travel) * (1.0f - SmoothStep(0.86f, 1.0f, travel));
    for (int side = 0; side < 2; ++side) {
        const AircraftModel::GearLeg& gear = model.gear[static_cast<size_t>(side)];
        const Motion leg = Motion::About(gear.pivot, gear.axis, gear.angle * fold);
        const Motion slide = Motion::Shift(gear.slide * view.compression[static_cast<size_t>(side)]);
        out[static_cast<size_t>(PartStrutL + side)] = leg;
        out[static_cast<size_t>(PartLegDoorL + side)] = leg;
        out[static_cast<size_t>(PartOleoL + side)] = leg * slide;
        out[static_cast<size_t>(PartWheelL + side)] = leg * slide * Motion::About(gear.wheel, {1, 0, 0}, -view.wheelSpin[static_cast<size_t>(side)]);
        out[static_cast<size_t>(PartInnerDoorL + side)] = Motion::About(gear.innerDoor.pivot, gear.innerDoor.axis, gear.innerDoorAngle * door);
    }
    const AircraftModel::GearLeg& tail = model.gear[2];
    const Motion stem = Motion::About(tail.pivot, tail.axis, tail.angle * fold) * Motion::About(tail.pivot, {0, 1, 0}, view.tailwheelSteer) * Motion::Shift(tail.slide * view.compression[2]);
    out[PartTailStrut] = stem;
    out[PartTailWheel] = stem * Motion::About(tail.wheel, {1, 0, 0}, -view.wheelSpin[2]);
    // The tail doors stay open while the wheel is down.
    const float tailDoor = 82.0f * SmoothStep(0.0f, 0.14f, travel);
    hinge(PartTailDoorL, -tailDoor);
    hinge(PartTailDoorR, tailDoor);
}

}  // namespace

void AircraftRenderer::Initialize(Gpu& gpu, VkSampleCountFlagBits samples, int assetScale) {
    constexpr int kTextureSize[] = {4096, 2048, 2048};
    ParallelFor(kAircraftTypeCount, 1, [&](int begin, int end) {
        for (int i = begin; i < end; ++i) types_[static_cast<size_t>(i)].model = BuildAircraftModel(static_cast<AircraftType>(i), std::max(kTextureSize[i] / assetScale, 256));
    });
    for (Type& type : types_) Bake(gpu, type);

    GraphicsPipelineDesc desc;
    desc.name = "aircraft";
    desc.vertex = "aircraft.vert";
    desc.fragment = "aircraft.frag";
    desc.colors = {kHdrFormat};
    desc.depth = kDepthFormat;
    desc.samples = samples;
    desc.alphaToCoverage = samples != VK_SAMPLE_COUNT_1_BIT;
    opaque_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "aircraft glass";
    desc.fragment = "aircraft_glass.frag";
    desc.alphaToCoverage = false;
    desc.depthWrite = false;
    desc.blend = Blend::Premultiplied;
    desc.cull = VK_CULL_MODE_FRONT_BIT;
    desc.constants = {1};
    glassBack_ = gpu.CreateGraphicsPipeline(desc);
    desc.cull = VK_CULL_MODE_BACK_BIT;
    desc.constants = {0};
    glassFront_ = gpu.CreateGraphicsPipeline(desc);
    desc.name = "propeller disk";
    desc.vertex = "prop_disk.vert";
    desc.fragment = "prop_disk.frag";
    desc.cull = VK_CULL_MODE_NONE;
    desc.constants = {};
    disk_ = gpu.CreateGraphicsPipeline(desc);

    GraphicsPipelineDesc shadow;
    shadow.name = "aircraft shadow";
    shadow.vertex = "aircraft_depth.vert";
    shadow.depth = kDepthFormat;
    shadow.cull = VK_CULL_MODE_NONE;
    shadow.depthBias = true;
    shadow.depthClamp = true;
    depth_ = gpu.CreateGraphicsPipeline(shadow);
}

void AircraftRenderer::Shutdown(Gpu& gpu) {
    for (Type& type : types_) {
        gpu.DestroyBuffer(type.vertices);
        gpu.DestroyBuffer(type.indices);
        gpu.DestroyImage(type.albedo);
        gpu.DestroyImage(type.surface);
    }
    for (const VkPipeline pipeline : {opaque_, depth_, glassBack_, glassFront_, disk_}) gpu.DestroyPipeline(pipeline);
}

void AircraftRenderer::Bake(Gpu& gpu, Type& type) {
    AircraftModel& model = type.model;
    type.vertices = gpu.CreateStaticBuffer("aircraft vertices", std::span<const ModelVertex>(model.vertices), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT);
    type.indices = gpu.CreateStaticBuffer("aircraft indices", std::span<const uint32_t>(model.indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT);
    const auto size = static_cast<uint32_t>(model.textureSize);

    ImageDesc desc;
    desc.width = desc.height = size;
    desc.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    desc.name = "painted color";
    desc.format = VK_FORMAT_R16G16B16A16_SFLOAT;
    GpuImage color = gpu.CreateImage(desc);
    desc.name = "painted surface";
    desc.format = VK_FORMAT_R8G8B8A8_UNORM;
    GpuImage surface = gpu.CreateImage(desc);
    desc.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    desc.name = "extended color";
    GpuImage outColor = gpu.CreateImage(desc);
    desc.name = "extended surface";
    GpuImage outSurface = gpu.CreateImage(desc);
    desc.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    desc.mips = MipCount(size);
    desc.name = "aircraft surface";
    type.surface = gpu.CreateImage(desc);
    desc.name = "aircraft color";
    desc.format = VK_FORMAT_R8G8B8A8_SRGB;
    type.albedo = gpu.CreateImage(desc);

    GraphicsPipelineDesc paint;
    paint.name = "aircraft painting";
    paint.vertex = "aircraft_bake.vert";
    paint.fragment = "aircraft_bake.frag";
    paint.colors = {color.desc.format, surface.desc.format};
    paint.cull = VK_CULL_MODE_NONE;
    const VkPipeline painting = gpu.CreateGraphicsPipeline(paint);
    const VkPipeline dilate = gpu.CreateComputePipeline("dilate.comp");
    constexpr VkPipelineStageFlags2 kOutput = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT, kCompute = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT;
    gpu.Immediate([&](VkCommandBuffer cmd) {
        gpu.BindGlobals(cmd);
        std::array<VkRenderingAttachmentInfo, 2> targets{};
        for (size_t i = 0; i < 2; ++i) {
            GpuImage& image = i == 0 ? color : surface;
            Gpu::Transition(cmd, image, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, kOutput, VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT, true);
            targets[i] = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
            targets[i].imageView = image.view;
            targets[i].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
            targets[i].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
            targets[i].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        }
        VkRenderingInfo info{VK_STRUCTURE_TYPE_RENDERING_INFO};
        info.renderArea = {{0, 0}, {size, size}};
        info.layerCount = 1;
        info.colorAttachmentCount = 2;
        info.pColorAttachments = targets.data();
        vkCmdBeginRendering(cmd, &info);
        const VkViewport viewport{0, 0, static_cast<float>(size), static_cast<float>(size), 0, 1};
        const VkRect2D scissor{{0, 0}, {size, size}};
        vkCmdSetViewport(cmd, 0, 1, &viewport);
        vkCmdSetScissor(cmd, 0, 1, &scissor);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, painting);
        vkCmdBindIndexBuffer(cmd, type.indices.handle, 0, VK_INDEX_TYPE_UINT32);
        const struct { VkDeviceAddress vertices; uint32_t type; float size; } push{type.vertices.address, static_cast<uint32_t>(model.type), static_cast<float>(size)};
        gpu.Push(cmd, push);
        // Coarser levels share the layout, the finest one is painted last and wins.
        for (int level = kModelLods - 1; level >= 0; --level) {
            const AircraftModel::Range& range = model.lods[static_cast<size_t>(level)].opaque;
            vkCmdDrawIndexed(cmd, range.count, 1, range.first, 0, 0);
        }
        vkCmdEndRendering(cmd);

        for (GpuImage* image : {&color, &surface}) Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, kCompute, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        for (GpuImage* image : {&outColor, &outSurface}) Gpu::Transition(cmd, *image, VK_IMAGE_LAYOUT_GENERAL, kCompute, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, true);
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, dilate);
        const struct { uint32_t size, color, surface, outColor, outSurface; int32_t range; } extend{size, color.sampled, surface.sampled, outColor.storage[0], outSurface.storage[0], 5};
        gpu.Push(cmd, extend);
        vkCmdDispatch(cmd, (size + 7) / 8, (size + 7) / 8, 1);

        for (const auto& [from, to] : {std::pair{&outColor, &type.albedo}, std::pair{&outSurface, &type.surface}}) {
            Gpu::Transition(cmd, *from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            Gpu::Transition(cmd, *to, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true);
            VkImageCopy copy{};
            copy.srcSubresource = copy.dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};
            copy.extent = {size, size, 1};
            vkCmdCopyImage(cmd, from->handle, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to->handle, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &copy);
            gpu.GenerateMips(cmd, *to);
            Gpu::Transition(cmd, *to, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
        }
    });
    gpu.DestroyPipeline(painting);
    gpu.DestroyPipeline(dilate);
    for (GpuImage* image : {&color, &surface, &outColor, &outSurface}) gpu.DestroyImage(*image);
    model.vertices = {};
    model.indices = {};
}

void AircraftRenderer::Prepare(Gpu& gpu, const SceneView& scene, float pixelsPerRadian) {
    instances_.clear();
    disks_.clear();
    translucents_.clear();
    std::array<Motion, PartCount> motions;

    const auto add = [&](const AircraftSpec& spec, const Vec3d& position, const Quat& orientation, const Vec3& pivot, PartMask mask, const DamageMark* marks, int markCount, float radius,
                         float bladeFade, float heat, float fade, int forcedLod) {
        const Gpu::Upload upload = gpu.Allocate(sizeof(InstanceData));
        auto& data = *static_cast<InstanceData*>(upload.data);
        const Type& type = types_[static_cast<size_t>(spec.type)];
        const Motion body{orientation, Vec3(position - scene.camera.position) - orientation.Rotate(pivot)};
        for (int i = 0; i < PartCount; ++i) {
            if ((mask & Bit(i)) == 0) {
                data.parts[i] = {};
                continue;
            }
            const Motion m = body * motions[static_cast<size_t>(i)];
            data.parts[i] = {m.q.Rotate({1, 0, 0}), m.q.Rotate({0, 1, 0}), m.q.Rotate({0, 0, 1}), m.t};
        }
        data.center = Vec3(position - scene.camera.position);
        data.bladeFade = bladeFade;
        data.albedo = type.albedo.sampled;
        data.surface = type.surface.sampled;
        data.type = static_cast<uint32_t>(spec.type);
        data.exhaustHeat = heat;
        data.lights = 1.0f;
        data.fade = fade;
        const int count = std::min(markCount, kMaxMarks);
        data.markCount = static_cast<uint32_t>(marks != nullptr ? count : 0);
        for (uint32_t i = 0; i < data.markCount; ++i) {
            const DamageMark& m = marks[i];
            data.marks[i] = {m.position, m.radius, m.normal, static_cast<uint32_t>(m.kind) | (static_cast<uint32_t>(m.part) << 8)};
        }
        Instance instance;
        instance.data = upload.address;
        instance.type = spec.type;
        instance.center = data.center;
        instance.radius = radius;
        const float distance = std::max(Length(instance.center), 1.0f), pixels = radius * 2.0f / distance * pixelsPerRadian;
        instance.lod = forcedLod >= 0 ? forcedLod : (pixels > 190.0f ? 0 : (pixels > 60.0f ? 1 : 2));
        instance.glass = (mask & Bit(PartCanopy)) != 0;
        instances_.push_back(instance);
        if (instance.glass && pixels > 24.0f) translucents_.push_back({distance, static_cast<int>(instances_.size()) - 1, -1});
    };

    for (const AircraftView& view : scene.aircraft) {
        const AircraftModel& model = types_[static_cast<size_t>(view.spec->type)].model;
        PoseParts(model, view, motions);
        PartMask mask = AttachedParts(*view.spec, view.lost);
        for (size_t i = 0; i < view.rockets.size(); ++i) {
            if (!view.rockets[i]) mask &= ~Bit(static_cast<int>(PartRocket0 + i));
        }
        // Individual blades dissolve into the disk between idle and cruise speed.
        float fade = 1.0f;
        for (int e = 0; e < view.spec->engines; ++e) fade = std::min(fade, 1.0f - SmoothStep(520.0f, 1150.0f, view.propRpm[static_cast<size_t>(e)]));
        if (view.spec->engines == 2) fade = std::max(1.0f - SmoothStep(520.0f, 1150.0f, view.propRpm[0]), 1.0f - SmoothStep(520.0f, 1150.0f, view.propRpm[1]));
        const float heat = Saturate(view.propRpm[0] / static_cast<float>(view.spec->maxRpm));
        add(*view.spec, view.position, view.orientation, {}, mask, view.marks, view.markCount, static_cast<float>(view.spec->boundingRadius), fade, heat, 1.0f, -1);
        for (int e = 0; e < view.spec->engines; ++e) {
            if (view.spec->type == AircraftType::Manta && view.lost[Index(e == 0 ? Part::EngineLeft : Part::EngineRight)]) continue;
            const float rpm = view.propRpm[static_cast<size_t>(e)], opacity = SmoothStep(480.0f, 1250.0f, rpm);
            if (opacity <= 0.0f) continue;
            Disk disk;
            const Vec3 hub(view.spec->propeller[static_cast<size_t>(e)]);
            disk.center = Vec3(view.position - scene.camera.position) + view.orientation.Rotate(hub);
            disk.right = view.orientation.Right();
            disk.up = view.orientation.Up();
            disk.radius = static_cast<float>(view.spec->propDiameter * 0.5);
            disk.opacity = opacity * (scene.cowlingView && view.id == kPlayer ? 0.42f : 1.0f);
            // The visible streaks turn slowly in the real direction and never appear to run backwards.
            disk.phase = static_cast<float>(std::fmod(scene.time * 7.5, 2.0 * kPi)) * (e == 0 ? 1.0f : -1.0f);
            disk.speed = rpm;
            disk.tip = view.spec->type == AircraftType::Kestrel ? Vec3{0.76f, 0.42f, 0.02f} : (view.spec->type == AircraftType::Viper ? Vec3{0.7f, 0.7f, 0.66f} : Vec3{0.74f, 0.2f, 0.02f});
            disks_.push_back(disk);
            translucents_.push_back({Length(disk.center), -1, static_cast<int>(disks_.size()) - 1});
        }
    }

    // Detached sections reuse the mesh of their aircraft with every other part hidden.
    for (const DebrisView& piece : scene.debris) {
        if (piece.spec == nullptr) continue;
        const PartMask mask = SectionParts(*piece.spec, piece.section, piece.lost);
        if (mask == 0) continue;
        AircraftView rest;
        rest.spec = piece.spec;
        rest.gear = 0.0f;
        PoseParts(types_[static_cast<size_t>(piece.spec->type)].model, rest, motions);
        add(*piece.spec, piece.position, piece.orientation, piece.pivot, mask & ~(kRocketsLeft | kRocketsRight), piece.marks, piece.markCount, Length(piece.half) + 0.5f, 1.0f, 0.0f, piece.fade, -1);
    }
    for (const RocketView& rocket : scene.rockets) {
        motions.fill({});
        const AircraftSpec& spec = SpecOf(AircraftType::Kestrel);
        add(spec, rocket.position, rocket.orientation, Vec3(spec.rocketRails[0]), Bit(PartRocket0), nullptr, 0, 0.7f, 0.0f, 0.0f, 1.0f, 1);
    }
    std::sort(translucents_.begin(), translucents_.end(), [](const Translucent& a, const Translucent& b) { return a.distance > b.distance; });
}

void AircraftRenderer::DrawOpaque(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, opaque_);
    for (const Instance& instance : instances_) {
        if (!view.frustum.Sphere(instance.center, instance.radius)) continue;
        const Type& type = types_[static_cast<size_t>(instance.type)];
        const AircraftModel::Range& range = type.model.lods[static_cast<size_t>(instance.lod)].opaque;
        vkCmdBindIndexBuffer(cmd, type.indices.handle, 0, VK_INDEX_TYPE_UINT32);
        const struct { VkDeviceAddress frame, vertices, aircraft; } push{view.frame, type.vertices.address, instance.data};
        gpu.Push(cmd, push);
        vkCmdDrawIndexed(cmd, range.count, 1, range.first, 0, 0);
        if (view.statistics) view.statistics->Add(range.count / 3);
    }
}

void AircraftRenderer::DrawShadow(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const {
    vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, depth_);
    for (const Instance& instance : instances_) {
        if (!view.frustum.Sphere(instance.center, instance.radius)) continue;
        const Type& type = types_[static_cast<size_t>(instance.type)];
        const int lod = std::max(instance.lod, view.cascade == 0 ? 0 : view.cascade);
        const AircraftModel::Range& range = type.model.lods[static_cast<size_t>(std::min(lod, kModelLods - 1))].opaque;
        vkCmdBindIndexBuffer(cmd, type.indices.handle, 0, VK_INDEX_TYPE_UINT32);
        const struct { VkDeviceAddress frame, vertices, aircraft; uint32_t cascade; } push{view.frame, type.vertices.address, instance.data, static_cast<uint32_t>(view.cascade)};
        gpu.Push(cmd, push);
        vkCmdDrawIndexed(cmd, range.count, 1, range.first, 0, 0);
        if (view.statistics) view.statistics->Add(range.count / 3);
    }
}

void AircraftRenderer::DrawTranslucent(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view, const Translucent& item) const {
    if (item.disk >= 0) {
        const Disk& d = disks_[static_cast<size_t>(item.disk)];
        if (!view.frustum.Sphere(d.center, d.radius)) return;
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, disk_);
        const struct { VkDeviceAddress frame; Vec3 center; float radius; Vec3 right; float opacity; Vec3 up; float phase; Vec3 tip; float speed; } push{
            view.frame, d.center, d.radius, d.right, d.opacity, d.up, d.phase, d.tip, d.speed};
        gpu.Push(cmd, push);
        vkCmdDraw(cmd, 48 * 3, 1, 0, 0);
        if (view.statistics) view.statistics->Add(48);
        return;
    }
    const Instance& instance = instances_[static_cast<size_t>(item.instance)];
    if (!view.frustum.Sphere(instance.center, instance.radius)) return;
    const Type& type = types_[static_cast<size_t>(instance.type)];
    const AircraftModel::Range& range = type.model.lods[static_cast<size_t>(instance.lod)].glass;
    vkCmdBindIndexBuffer(cmd, type.indices.handle, 0, VK_INDEX_TYPE_UINT32);
    const struct { VkDeviceAddress frame, vertices, aircraft; } push{view.frame, type.vertices.address, instance.data};
    for (const VkPipeline pipeline : {glassBack_, glassFront_}) {
        vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
        gpu.Push(cmd, push);
        vkCmdDrawIndexed(cmd, range.count, 1, range.first, 0, 0);
        if (view.statistics) view.statistics->Add(range.count / 3);
    }
}

}  // namespace bw
