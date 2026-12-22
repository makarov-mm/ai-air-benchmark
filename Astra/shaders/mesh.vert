#version 460
#include "base.glsl"
layout(location=0) in vec3 vertex;
layout(location=4) in vec3 offset;
layout(location=1) in vec3 n;
layout(location=2) in vec3 color;
layout(location=3) in vec4 material;
layout(location=0) out vec3 pos;
layout(location=1) out vec3 normal;
layout(location=2) out vec3 albedo;
layout(location=3) out vec4 m;
void main(){
 vec3 p=vertex+offset;
 pos=p;normal=n;albedo=color;m=material;
 vec3 v=p-c.eye;
 if(c.mode==8.)gl_Position=vec4(p.xy,.5,1);
 else if(c.mode==2.)gl_Position=vec4(lightSpace(p,c.radius,c.quality),1.);
 else gl_Position=vec4(dot(v,c.right)/c.tx,-dot(v,c.up)/c.ty,nearZ,dot(v,c.dir));
}
