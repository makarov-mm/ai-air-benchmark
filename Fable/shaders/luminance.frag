#version 450
// BREAKWATER - average scene luminance (geometric mean, center weighted), blended over time by the blend state.
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0) uniform sampler2D uScene;
layout(push_constant) uniform Push { vec4 params; } pc; // x blend factor, y frame counter
void main() {
    const int N = 12;
    float sum = 0.0, wsum = 0.0;
    float jx = fract(pc.params.y * 0.618), jy = fract(pc.params.y * 0.381);
    for (int j = 0; j < N; ++j) {
        for (int i = 0; i < N; ++i) {
            vec2 uv = (vec2(float(i) + jx, float(j) + jy)) / float(N);
            float l = dot(textureLod(uScene, uv, 0.0).rgb, vec3(0.2126, 0.7152, 0.0722));
            float w = 1.0 - 0.6 * smoothstep(0.2, 0.7, length(uv - 0.5));
            sum += log(clamp(l, 1e-3, 64.0)) * w;
            wsum += w;
        }
    }
    float avg = exp(sum / wsum);
    outColor = vec4(avg, avg, avg, pc.params.x);
}
