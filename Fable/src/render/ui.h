// BREAKWATER - immediate mode 2D drawing for the HUD, menus and diagnostics. Everything is turned into
// triangles for the Vulkan UI pipeline; text uses the signed distance font atlas.
#pragma once

#include <cstdint>
#include <vector>

#include "core/math.h"

namespace bw {

struct UiVertex {
    float x, y;       // pixels, origin at the top left
    float u, v;       // text: atlas coordinates; shapes: (distance from the center line, half width) in pixels
    uint32_t color;   // RGBA8, straight alpha, linear color
    float mode;       // 0 = shape, 1 = text
    float param;      // text: distance threshold (0.5 = regular weight)
};

inline uint32_t rgba(float r, float g, float b, float a = 1.0f) {
    auto c = [](float v) { return static_cast<uint32_t>(clampf(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return c(r) | (c(g) << 8) | (c(b) << 16) | (c(a) << 24);
}
inline uint32_t withAlpha(uint32_t color, float a) {
    uint32_t base = (color >> 24) & 0xFFu;
    uint32_t na = static_cast<uint32_t>(clampf(static_cast<float>(base) * a, 0.0f, 255.0f));
    return (color & 0x00FFFFFFu) | (na << 24);
}

enum class Align { Left, Center, Right };

class UiDraw {
public:
    std::vector<UiVertex> verts;
    float width = 1280.0f, height = 720.0f;

    void begin(float w, float h) { verts.clear(); width = w; height = h; }
    // Anti-aliased line with the given thickness.
    void line(float x0, float y0, float x1, float y1, float thickness, uint32_t color);
    void polyline(const Vec2* pts, int count, float thickness, uint32_t color, bool closed);
    void rect(float x0, float y0, float x1, float y1, uint32_t color);
    void rectOutline(float x0, float y0, float x1, float y1, float thickness, uint32_t color);
    void triangle(Vec2 a, Vec2 b, Vec2 c, uint32_t color);
    void quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, uint32_t color);
    void circle(float cx, float cy, float radius, float thickness, uint32_t color, int segments = 48);
    void disc(float cx, float cy, float radius, uint32_t color, int segments = 32);
    void arc(float cx, float cy, float radius, float a0, float a1, float thickness, uint32_t color, int segments = 32);
    // Text; 'size' is the capital letter height in pixels and (x, y) is the left end of the baseline
    // (or its center / right end depending on the alignment). Returns the width in pixels.
    float text(float x, float y, float size, uint32_t color, Align align, const char* str, float weight = 0.0f);
    float textf(float x, float y, float size, uint32_t color, Align align, const char* fmt, ...);
    static float textWidth(float size, const char* str);

private:
    void push(float x, float y, float u, float v, uint32_t color, float mode, float param) {
        verts.push_back({x, y, u, v, color, mode, param});
    }
};

} // namespace bw
