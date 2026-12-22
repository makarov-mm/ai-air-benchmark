// Evaluates the paint scheme for every texel of an aircraft texture.
#version 460
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
#include "aircraft_common.glsl"
#include "aircraft_paint.glsl"
layout(push_constant, scalar) uniform Push { Vertices vertices; uint type; float size; } pc;
layout(location = 0) in vec3 inPosition;
layout(location = 1) in vec3 inNormal;
layout(location = 2) in vec2 inPanel;
layout(location = 3) flat in uint inData;
layout(location = 0) out vec4 outAlbedo;
layout(location = 1) out vec4 outSurface;

void main() {
    PaintInput p;
    p.type = pc.type;
    p.finish = (inData >> 8) & 255u;
    p.layout_ = inData >> 24;
    p.position = inPosition;
    p.normal = normalize(inNormal);
    p.panel = inPanel;
    vec3 dx = dFdx(inPosition), dy = dFdy(inPosition);
    vec2 texel = max(vec2(length(dx), length(dy)), vec2(1e-5));
    p.texel = max(texel.x, texel.y);
    Paint o = paintSurface(p);
    vec2 slope = vec2(0.0);
    if (p.finish == SKIN && p.layout_ != LAYOUT_PLAIN) {
        // Relief gradients along both texture axes
        PaintInput px = p, py = p;
        px.panel += dFdx(inPanel);
        px.position += dx;
        py.panel += dFdy(inPanel);
        py.position += dy;
        float h = reliefAt(p);
        slope = vec2(reliefAt(px) - h, reliefAt(py) - h) / texel;
        // Thin sheets between the frames are never perfectly flat.
        Seams s = seamsAt(p);
        float bulge = (p.type == KESTREL ? 0.0065 : 0.0045);
        slope += vec2(noise3(vec3(p.panel * 5.2, unit(s.id) * 9.0), 83u), noise3(vec3(p.panel * 5.2, 30.0 + unit(s.id) * 9.0), 89u)) * bulge;
        slope += (vec2(unit(hash(s.id + 11u)), unit(hash(s.id + 17u))) - 0.5) * bulge * 0.9;
    }
    vec3 n = normalize(vec3(-slope, 1.0));
    outAlbedo = vec4(o.albedo, float((inData >> 16) & 255u) / 255.0 * o.occlusion);
    outSurface = vec4(n.xy * 0.5 + 0.5, clamp(o.roughness, 0.04, 1.0), o.metallic);
}
