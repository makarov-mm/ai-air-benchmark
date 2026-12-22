#pragma once
#include "math3.h"
// Horizontally advected cumulus banks. Radii describe the base footprint.
inline float weather(float x,float y){
 static constexpr V banks[]={{-2870,3900,2150},{-2850,6200,1700},{1920,6380,1900},{3400,5800,1500},{-900,9750,2200},{-7300,-100,2800},{-4900,-4400,1900},{5700,80,2700},{3000,-3500,1900},{-900,-7200,3200},{8700,5400,2500},{6850,10000,3200},{-7300,9100,2900},{-10300,4100,2400},{-4300,13700,2500},{2800,14000,2700},{-12500,11500,3600},{11800,12300,3100},{13200,-500,3100}};
 float w=0;
 for(V b:banks){float dx=x-b.x,dy=y-b.y;w=std::max(w,1-(dx*dx+dy*dy*1.35f)/(b.z*b.z));}
 return sat(w+.09f*sinf(x*.007f+y*.001f)*sinf(y*.008f)+.12f*sinf(x*.003f-y*.004f));
}
inline float cloudDensity(V p,float time){
 p.y+=3*time;
 float h=(p.z-700)/1200;
 return sat(std::min(h*8,weather(p.x,p.y)-h-.11f)*3);
}
