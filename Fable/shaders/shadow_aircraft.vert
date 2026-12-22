#version 450
// BREAKWATER - shadow caster: aircraft parts. Part matrices are camera relative; the push constant maps
// camera relative space to shadow clip space.
layout(location = 0) in vec3 inPos;
layout(location = 4) in uint inPart;
layout(set = 0, binding = 0, std140) uniform Parts { mat4 m[48]; vec4 info; vec4 info2; } parts;
layout(push_constant) uniform Push { mat4 mvp; vec4 params; } pc;
void main() {
    vec4 r = parts.m[inPart] * vec4(inPos, 1.0);
    gl_Position = r.w > 0.5 ? pc.mvp * vec4(r.xyz, 1.0) : vec4(0.0, 0.0, 0.0, 1.0);
}
