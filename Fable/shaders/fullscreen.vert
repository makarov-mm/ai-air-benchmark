#version 450
// BREAKWATER - full screen triangle.
layout(location = 0) out vec2 vUv;
void main() {
    vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));
    vUv = p;
    // Depth 0 is the far plane with reversed Z.
    gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
}
