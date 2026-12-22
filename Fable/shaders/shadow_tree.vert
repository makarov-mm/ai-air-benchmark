#version 450
// BREAKWATER - shadow caster: instanced trees. The matrix maps world space to shadow clip space.
layout(location = 0) in vec3 inPos;
layout(location = 5) in vec4 inInstance;
layout(location = 6) in vec4 inInstance2;
layout(push_constant) uniform Push { mat4 mvp; vec4 params; } pc;
void main() {
    float s = inInstance2.x, c = inInstance2.y;
    vec3 p = inPos * inInstance.w;
    p = vec3(p.x * c + p.z * s, p.y, -p.x * s + p.z * c);
    gl_Position = pc.mvp * vec4(inInstance.xyz + p, 1.0);
}
