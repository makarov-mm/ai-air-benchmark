// Draws the aircraft, their detached sections, rockets, glazing and propeller disks.
#pragma once

#include <array>
#include <vector>

#include "render/aircraft_model.h"
#include "render/scene.h"
#include "render/view.h"

namespace bw {

class AircraftRenderer {
public:
    void Initialize(Gpu& gpu, VkSampleCountFlagBits samples, int assetScale);
    void Shutdown(Gpu& gpu);

    /// Computes the part matrices of everything visible in this frame.
    void Prepare(Gpu& gpu, const SceneView& scene, float pixelsPerRadian);
    void DrawOpaque(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const;
    void DrawShadow(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view) const;

    /// Glazing and propeller disks, ordered from far to near.
    struct Translucent {
        float distance{};
        int instance{-1};           ///< Glazing of an instance
        int disk{-1};               ///< Propeller disk
    };
    const std::vector<Translucent>& Translucents() const { return translucents_; }
    void DrawTranslucent(Gpu& gpu, VkCommandBuffer cmd, const RenderView& view, const Translucent& item) const;

    const AircraftModel& Model(AircraftType type) const { return types_[static_cast<size_t>(type)].model; }

private:
    struct Type {
        AircraftModel model;
        GpuBuffer vertices, indices;
        GpuImage albedo, surface;
    };
    struct Instance {
        VkDeviceAddress data{};
        AircraftType type{};
        int lod{};
        Vec3 center;
        float radius{};
        bool glass{};
        bool shadow{true};
    };
    struct Disk {
        Vec3 center, right, up, tip;
        float radius{}, opacity{}, phase{}, speed{};
    };
    void Bake(Gpu& gpu, Type& type);

    std::array<Type, kAircraftTypeCount> types_;
    std::vector<Instance> instances_;
    std::vector<Disk> disks_;
    std::vector<Translucent> translucents_;
    VkPipeline opaque_{}, depth_{}, glassBack_{}, glassFront_{}, disk_{};
};

}  // namespace bw
