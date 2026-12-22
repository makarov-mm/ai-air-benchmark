#version 460
#include "base.glsl"
layout(location=0) in vec2 uv;
layout(location=0) out vec4 outColor;
void main(){
 vec3 d=normalize(aim(uv));vec3 col=sky(d);
 if(c.mode==1.&&d.z>.01){
 vec2 p=c.eye.xy+d.xy*(1100.-c.eye.z)/d.z;
 col=mix(col,vec3(1.25,1.23,1.21),smoothstep(.13,.74,weather(p)));
 }
 outColor=vec4(col,1);
}
