// Canopy glazing: sky reflection, sun glint and a faint tint over the visible interior.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "aircraft_common.glsl"
#include "lighting.glsl"
#include "cloud_fog.glsl"
#include "noise.glsl"
layout(constant_id = 0) const uint BACK_FACES = 0u;
layout(push_constant, scalar) uniform Push { FrameData frame; Vertices vertices; Aircraft aircraft; } pc;
layout(location = 0) in vec3 inRelative;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inUv;
layout(location = 3) in vec3 inBody;
layout(location = 4) flat in uint inData;
layout(location = 5) in vec3 inBodyNormal;
layout(location = 0) out vec4 outColor;

void main() {
    FrameData f = pc.frame;
    vec3 view = normalize(-inRelative), n = normalize(inNormal);
    if (BACK_FACES != 0u) n = -n;
    float nv = max(dot(n, view), 0.02), fresnel = 0.04 + 0.96 * pow(1.0 - nv, 5.0);
    vec3 r = reflect(-view, n);
    // Slight waviness and fine scratches
    float scratch = valueNoise(inBody.zy * vec2(9.0, 160.0)) * valueNoise(inBody.zx * vec2(150.0, 11.0));
    float sunlight = cloudShadow(f, f.camera + inRelative) * ridgeShadow(f, f.camera + inRelative);
    vec3 h = normalize(view + f.sunDirection);
    float nh = saturate(dot(n, h)), a = 0.0065;
    vec3 glint = f.sunColor * sunlight * min(fresnel * distributionGgx(nh, a) * 0.25, 40.0) * step(0.0, dot(n, f.sunDirection));
    vec3 reflection = ambientSpecular(f, r, 0.03) * fresnel;
    float film = 0.035 + 0.05 * scratch;
    vec3 veil = (f.sunColor * sunlight * saturate(dot(n, f.sunDirection)) / PI + ambientDiffuse(f, n)) * vec3(0.55, 0.62, 0.60) * film;
    float scale = BACK_FACES != 0u ? 0.55 : 1.0;
    vec3 color = (glint + reflection) * scale + veil * scale;
    float alpha = saturate(fresnel * scale + film * scale + 0.05);
    float visible = cloudVisibility(f, inRelative) * pc.aircraft.fade;
    vec3 t = hazeTransmittance(f, inRelative);
    outColor = vec4((color * t + hazeColor(f, -view) * (1.0 - t) * alpha) * visible, alpha * visible);
}
