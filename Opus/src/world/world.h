// Immutable environment shared by the simulation and the renderer.
#pragma once

#include "world/clouds.h"
#include "world/geography.h"
#include "world/scenery.h"
#include "world/terrain.h"

namespace bw {

struct World {
    Terrain terrain;
    CloudField clouds;
    Scenery scenery;

    void Generate() {
        terrain.Generate(true);
        clouds.Generate();
        scenery.Generate(terrain);
    }
};

}  // namespace bw
