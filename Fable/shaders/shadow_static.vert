#version 450
// BREAKWATER - shadow caster: scenery vertex format. The matrix maps object space to shadow clip space.
layout(location = 0) in vec3 inPos;
layout(push_constant) uniform Push { mat4 mvp; vec4 params; } pc;
void main() {
    vec3 p = inPos;
    if (pc.params.x > 0.5) {
        float k = p.z * 0.035;
        p.x += sin(p.z * 3.1 - pc.params.y * 7.0) * k;
        p.y += sin(p.z * 2.3 - pc.params.y * 5.3 + 1.3) * k;
    }
    gl_Position = pc.mvp * vec4(p, 1.0);
}
