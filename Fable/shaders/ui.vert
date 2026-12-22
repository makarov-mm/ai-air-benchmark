#version 450
// BREAKWATER - 2D interface geometry (HUD, menus, diagnostics).
layout(location = 0) in vec2 inPos;
layout(location = 1) in vec2 inUv;
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec2 inMode;
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vColor;
layout(location = 2) out vec2 vMode;
layout(push_constant) uniform Push { vec4 scale; } pc;
void main() {
    vUv = inUv;
    vColor = inColor;
    vMode = inMode;
    gl_Position = vec4(inPos * pc.scale.xy - 1.0, 0.0, 1.0);
}
