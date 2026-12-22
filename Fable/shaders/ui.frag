#version 450
// BREAKWATER - 2D interface shading: anti-aliased shapes and signed distance field text with a dark outline.
layout(location = 0) in vec2 vUv;
layout(location = 1) in vec4 vColor;
layout(location = 2) in vec2 vMode;
layout(location = 0) out vec4 outColor;
layout(set = 0, binding = 0) uniform sampler2D uFont;
void main() {
    if (vMode.x < 0.5) {
        // Shape: vUv.x is the distance from the center line and vUv.y the half width, both in pixels.
        float coverage = clamp(vUv.y - abs(vUv.x) + 0.5, 0.0, 1.0);
        outColor = vec4(vColor.rgb, vColor.a * coverage);
    } else {
        float d = texture(uFont, vUv).r;
        float w = max(fwidth(d) * 0.75, 0.01);
        float threshold = vMode.y;
        float fill = smoothstep(threshold - w, threshold + w, d);
        float halo = smoothstep(threshold - 0.21 - w, threshold - 0.21 + w * 2.0, d);
        // Glyph color over a dark halo (straight alpha output).
        float cover = max(fill, halo * 0.6);
        vec3 rgb = vColor.rgb * (fill / max(cover, 1e-4));
        outColor = vec4(rgb, cover * vColor.a);
    }
}
