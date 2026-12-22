#version 450
// BREAKWATER - lens flare shapes: glow, streak, disc and ring.
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vColor;
layout(location = 0) out vec4 outColor;
void main() {
    float r = length(vUv);
    float kind = vColor.a;
    float i = 0.0;
    if (kind < 0.5) {
        i = exp(-r * r * 6.0) * (1.0 - smoothstep(0.7, 1.0, r)) + exp(-r * r * 90.0) * 1.5;
    } else if (kind < 1.5) {
        i = exp(-abs(vUv.y) * 7.0) * pow(max(1.0 - abs(vUv.x), 0.0), 2.5) * (1.0 - smoothstep(0.8, 1.0, abs(vUv.y)));
    } else if (kind < 2.5) {
        i = (1.0 - smoothstep(0.75, 0.95, r)) * (0.55 + 0.45 * r * r);
    } else {
        i = smoothstep(0.55, 0.85, r) * (1.0 - smoothstep(0.88, 0.98, r));
    }
    outColor = vec4(vColor.rgb * i, 0.0);
}
