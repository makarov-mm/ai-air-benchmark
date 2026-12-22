#version 450

layout(location = 0) out vec2 outUV;

void main() {
    vec2 pos[3] = vec2[](vec2(-1.0, -1.0), vec2(3.0, -1.0), vec2(-1.0, 3.0));
    vec2 p = pos[gl_VertexIndex];
    gl_Position = vec4(p, 0.0, 1.0);
    // Vulkan NDC: (-1,-1) is top-left => UV (0, 0), (+1,+1) is bottom-right => UV (1, 1)
    outUV = p * 0.5 + 0.5;
}
