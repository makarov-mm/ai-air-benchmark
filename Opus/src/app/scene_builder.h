// Translates interpolated simulation state into the renderer's scene description.
#pragma once

#include "render/scene.h"
#include "sim/simulation.h"

namespace bw {

/// Pose and moving parts of one aircraft between the previous and the current tick.
AircraftView ViewOf(const Aircraft& aircraft, double alpha);

/// Adds aircraft, debris sections and rockets.
void AddSimulation(SceneView& scene, const Simulation& simulation, double alpha);

}  // namespace bw
