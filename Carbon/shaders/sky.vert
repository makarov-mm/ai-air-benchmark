#version 450

layout(location = 0) out vec2 outUv;

void main() {
    vec2 pos = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    outUv = pos;
    // Output at z = 0.0 (far plane in Reversed-Z)
    gl_Position = vec4(pos * 2.0 - 1.0, 0.0, 1.0);
}
