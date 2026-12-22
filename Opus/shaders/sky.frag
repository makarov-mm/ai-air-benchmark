// Sky dome with the solar disk. Drawn behind all geometry.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "lighting.glsl"
layout(push_constant, scalar) uniform Push { FrameData frame; } pc;
layout(location = 0) in vec2 inUv;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    vec3 direction = viewRay(f, inUv);
    vec3 color = skyRadiance(f, direction);
    if (direction.y < 0.0) color = hazeColor(f, direction);
    float cosine = dot(direction, f.sunDirection);
    float angle = acos(clamp(cosine, -1.0, 1.0));
    float edge = max(fwidth(angle), 1e-4);
    float disk = smoothstep(f.sunAngularRadius + edge, f.sunAngularRadius - edge, angle);
    float limb = sqrt(max(1.0 - square(angle / f.sunAngularRadius) * 0.75, 0.0));
    if (f.simple == 0u) color += f.sunColor * disk * limb * 260.0;
    outColor = vec4(color, 1.0);
}
