#pragma once
#include "sim.h"
#include "render.h"

struct Interface{
 bool pause=false,help=false,clean=false,diagnostics=false,cowling=false,rear=false;
 int selected=0;
};
struct View {
 Camera camera{};
 bool reset=true,previousRear=false,previousCockpit=false;
 float distance=15,bank=0,exposure=.84f;
 Q attitude{},damped{};
 V velocity{};
 void update(const Game& game,const Interface& ui,float aspect,float dt,float alpha,float time);
 void geometry(Mesh& mesh,const Game& game,const Interface& ui,float alpha);
};
void drawHud(Mesh& mesh,const Game& game,const Camera& cam,const Interface& ui,const Stats& stats,int w,int h);
void stage(Game& game,float time);
