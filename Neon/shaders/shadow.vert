#version 450

layout(location = 0) in vec3 inPos;

layout(push_constant) uniform ShadowPC {
    mat4 lightViewProjModel;
} pc;

void main() {
    gl_Position = pc.lightViewProjModel * vec4(inPos, 1.0);
}
