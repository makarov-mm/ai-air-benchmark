#ifndef HUD_COMMON_GLSL
#define HUD_COMMON_GLSL
struct HudShape { vec4 bounds, a, b; uint fill, stroke, type; float width; };
layout(buffer_reference, scalar, buffer_reference_align = 16) readonly buffer Shapes { HudShape v[]; };
#endif
