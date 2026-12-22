#pragma once
#include "sim.h"
#include "mesh.h"

// Output is in body axes. A nonnegative part selects the corresponding loose section.
void aircraft(Mesh& mesh, const Plane& p, int lod, int part = -1, bool cockpit = false);
