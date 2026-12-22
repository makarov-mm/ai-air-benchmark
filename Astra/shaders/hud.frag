#version 460
layout(location=2) in vec3 albedo;
layout(location=3) in vec4 m;
layout(location=0) out vec4 outputColor;
void main(){outputColor=vec4(albedo,m.z);}
