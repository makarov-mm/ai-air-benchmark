// Vertex and instance layout of the aircraft, shared by the painting, depth and lighting passes.
#ifndef AIRCRAFT_COMMON_GLSL
#define AIRCRAFT_COMMON_GLSL

struct ModelVertex { vec3 position; uint normal; vec2 uv; uint data; vec2 panel; };
layout(buffer_reference, scalar, buffer_reference_align = 4) readonly buffer Vertices { ModelVertex v[]; };

const int PART_COUNT = 50;
struct PartMatrix { vec3 x, y, z, offset; };        // Body space to camera-relative world space
struct DamageMark { vec3 position; float radius; vec3 normal; uint kind; };
layout(buffer_reference, scalar, buffer_reference_align = 16) readonly buffer Aircraft {
    PartMatrix parts[PART_COUNT];
    vec3 center;            // Relative to the camera
    float bladeFade;        // 1 = individual blades, 0 = fully blurred
    uint albedo;
    uint surface;
    uint type;
    uint markCount;
    float exhaustHeat;
    float lights;
    float fade;
    float unused;
    DamageMark marks[72];
};

// Finishes, identical to enum class Finish
const uint SKIN = 0, SPINNER = 1, COWL_RING = 2, STEEL = 3, CHROME = 4, RUBBER = 5, INTERIOR = 6, ENGINE = 7, EXHAUST = 8, COCKPIT = 9, CLOTH = 10, LEATHER = 11, BLADE = 12,
           BLADE_TIP = 13, TORN = 14, ROCKET_BODY = 15, ROCKET_HEAD = 16, LIGHT_RED = 17, LIGHT_GREEN = 18, LIGHT_WHITE = 19, HUB = 20, PANEL = 21, HARNESS = 22, FRAME = 23,
           BARREL = 24, GLAZING = 25, FACE = 26;
// Layouts, identical to enum class Layout
const uint LAYOUT_PLAIN = 0, LAYOUT_FUSELAGE = 1, LAYOUT_WING = 2, LAYOUT_TAIL = 3, LAYOUT_FIN = 4, LAYOUT_NACELLE = 5, LAYOUT_COWLING = 6;

vec3 unpackNormal(uint v) {
    vec2 e = vec2(float(int(v << 16) >> 16), float(int(v) >> 16)) / 32767.0;
    vec3 n = vec3(e, 1.0 - abs(e.x) - abs(e.y));
    if (n.z < 0.0) n.xy = (1.0 - abs(n.yx)) * vec2(n.x >= 0.0 ? 1.0 : -1.0, n.y >= 0.0 ? 1.0 : -1.0);
    return normalize(n);
}

#endif
