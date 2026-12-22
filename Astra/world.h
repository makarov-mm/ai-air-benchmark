#pragma once
#include "mesh.h"

// Coordinates and heights are in metres. Below the tideline, terrain is negative.
float terrain(float x,float y);
bool obstacle(V a,V b,float radius,float& t);
void initObstacles();
struct Cell {
    V center;
    float radius;
    Mesh high,low;
};
extern std::vector<Cell> cells;
// Translation-only instances. Each set has one local-space mesh and a world
// bounding sphere containing every copy. Instance offsets are in metres.
struct Instances {
    Mesh geometry;
    V center;
    float radius;
    std::vector<V> positions;
};
extern std::vector<Instances> instances;
void buildWorld();
void windsock(Mesh& mesh,float time);
