#pragma once
#include "mesh.h"
#include <string>
struct Camera {
 V eye{}; float time=0;
 V right=X; float tx=.8f;
 V up=Z; float ty=.45f;
 V dir=Y; float mode=0;
 V focus{}; float quality=1;
 V flash{}; float intensity=0;
 V wheel{}; float exposure=1;
 V light{}; float radius=0;
 V project(V a) const{
  V d=a-eye;float z=dot(d,dir),k=1/std::max(.01f,fabsf(z));return {dot(d,right)*k/tx,-dot(d,up)*k/ty,z};
 }
};
static_assert(sizeof(Camera)==128);
struct Options{
 int width=1600,height=900,shadow=2,cloud=2,reflection=2;
 bool uncapped=false,benchmark=false,captures=false,record=false;
 std::wstring replay,folder;
};
struct Stats {
 float fps=0,cpu=0,gpu=-1;
 int steps=0,dropped=0,draws=0,triangles=0,errors=0;
 std::string device,present;
};
struct Renderer {
 Stats stats;
 int width=0,height=0;
 bool dirty=false,refresh=true;
 void init(void* window, const Options& o);
 void resize();
 bool draw(Camera cam,const Mesh& dynamic,const Mesh& hud,const std::wstring& save=L"");
 void shutdown();
};
