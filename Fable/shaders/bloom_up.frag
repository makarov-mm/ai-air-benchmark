#version 450
// BREAKWATER - bloom upsample: tent filter of the lower level, added to the level above.
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0) uniform sampler2D uSrc;
layout(push_constant) uniform Push { vec4 params; } pc; // xy source texel size
void main() {
    vec2 t = pc.params.xy;
    vec3 s = texture(uSrc, vUv).rgb * 4.0;
    s += (texture(uSrc, vUv + vec2(t.x, 0.0)).rgb + texture(uSrc, vUv - vec2(t.x, 0.0)).rgb + texture(uSrc, vUv + vec2(0.0, t.y)).rgb + texture(uSrc, vUv - vec2(0.0, t.y)).rgb) * 2.0;
    s += texture(uSrc, vUv + t).rgb + texture(uSrc, vUv - t).rgb + texture(uSrc, vUv + vec2(t.x, -t.y)).rgb + texture(uSrc, vUv + vec2(-t.x, t.y)).rgb;
    outColor = vec4(s / 16.0, 1.0);
}
