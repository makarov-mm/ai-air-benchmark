#version 460
#include "base.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 result;
layout(binding=5) uniform sampler2D hdr;
layout(binding=7) uniform sampler2D clouds;
void main(){
 float l=0.;
 for(int i=0;i<96;i++){
 vec2 p=vec2((i%12+.5)/12.,(i/12+.5)/8.);
 vec4 cloud=textureLod(clouds,p,0.);
 vec3 col=textureLod(hdr,p,0.).rgb*cloud.a+cloud.rgb;
 l+=log2(.03+dot(col,vec3(.21,.72,.07)));
 }
 float exposure=clamp(exp2((log2(.39)-l/96.)*.19),.83,1.22);
 result=vec4(vec3(exposure),c.light.x);
}
