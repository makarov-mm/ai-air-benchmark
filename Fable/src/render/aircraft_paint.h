// BREAKWATER - aircraft paint: atlas layout and baking of the liveries, markings, panel lines and weathering.
#pragma once

#include <cstdint>
#include <vector>

#include "render/aircraft_models.h"
#include "render/mesh.h"

namespace bw {

enum class PaintKind : uint8_t { Fuselage, Wing, Aileron, Stabilizer, Elevator, Fin, Rudder, Nacelle, Blade, Glass, Structure };

constexpr int kSwatchSize = 8;

struct PaintPatch {
    SurfaceFn fn;            // body space surface
    PaintKind kind = PaintKind::Fuselage;
    float lengthS = 1.0f, lengthT = 1.0f; // physical size along both parameters (meters)
    bool flip = false;       // the outward normal is opposite to dP/ds x dP/dt
    int px = 0, py = 0, pw = 1, ph = 1;   // atlas rectangle in texels
};

struct PaintSwatch {
    Vec3 color;
    float roughness = 0.5f, metal = 0.0f, emissive = 0.0f;
    uint64_t key = 0;
    int px = 0, py = 0;
};

// Assigns atlas rectangles to all patches and swatches (uniform texel density, shelf packing).
void layoutPaintAtlas(std::vector<PaintPatch>& patches, std::vector<PaintSwatch>& swatches, int atlasSize);
// Paints the atlas of one aircraft type.
void bakePaintAtlas(AircraftType type, const std::vector<PaintPatch>& patches, const std::vector<PaintSwatch>& swatches, int atlasSize, PaintAtlas& atlas);

} // namespace bw
