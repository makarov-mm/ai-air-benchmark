// BREAKWATER - 2D draw list implementation.
#include "render/ui.h"

#include <cstdarg>
#include <cstdio>

#include "render/font.h"

namespace bw {

void UiDraw::line(float x0, float y0, float x1, float y1, float thickness, uint32_t color) {
    float dx = x1 - x0, dy = y1 - y0;
    float len = std::sqrt(dx * dx + dy * dy);
    if (len < 1e-4f) return;
    float hw = thickness * 0.5f;
    float ext = hw + 1.0f; // one pixel of feathering on each side
    float nx = -dy / len * ext, ny = dx / len * ext;
    float tx = dx / len * 0.5f, ty = dy / len * 0.5f;
    x0 -= tx; y0 -= ty; x1 += tx; y1 += ty;
    push(x0 + nx, y0 + ny, ext, hw, color, 0.0f, 0.0f);
    push(x0 - nx, y0 - ny, -ext, hw, color, 0.0f, 0.0f);
    push(x1 - nx, y1 - ny, -ext, hw, color, 0.0f, 0.0f);
    push(x0 + nx, y0 + ny, ext, hw, color, 0.0f, 0.0f);
    push(x1 - nx, y1 - ny, -ext, hw, color, 0.0f, 0.0f);
    push(x1 + nx, y1 + ny, ext, hw, color, 0.0f, 0.0f);
}

void UiDraw::polyline(const Vec2* pts, int count, float thickness, uint32_t color, bool closed) {
    for (int i = 0; i + 1 < count; ++i) line(pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y, thickness, color);
    if (closed && count > 2) line(pts[count - 1].x, pts[count - 1].y, pts[0].x, pts[0].y, thickness, color);
}

void UiDraw::quad(Vec2 a, Vec2 b, Vec2 c, Vec2 d, uint32_t color) {
    push(a.x, a.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
    push(b.x, b.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
    push(c.x, c.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
    push(a.x, a.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
    push(c.x, c.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
    push(d.x, d.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
}

void UiDraw::rect(float x0, float y0, float x1, float y1, uint32_t color) {
    quad({x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}, color);
}

void UiDraw::rectOutline(float x0, float y0, float x1, float y1, float thickness, uint32_t color) {
    line(x0, y0, x1, y0, thickness, color);
    line(x1, y0, x1, y1, thickness, color);
    line(x1, y1, x0, y1, thickness, color);
    line(x0, y1, x0, y0, thickness, color);
}

void UiDraw::triangle(Vec2 a, Vec2 b, Vec2 c, uint32_t color) {
    push(a.x, a.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
    push(b.x, b.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
    push(c.x, c.y, 0.0f, 1e4f, color, 0.0f, 0.0f);
}

void UiDraw::arc(float cx, float cy, float radius, float a0, float a1, float thickness, uint32_t color, int segments) {
    float px = cx + std::cos(a0) * radius, py = cy + std::sin(a0) * radius;
    for (int i = 1; i <= segments; ++i) {
        float a = a0 + (a1 - a0) * static_cast<float>(i) / static_cast<float>(segments);
        float x = cx + std::cos(a) * radius, y = cy + std::sin(a) * radius;
        line(px, py, x, y, thickness, color);
        px = x; py = y;
    }
}

void UiDraw::circle(float cx, float cy, float radius, float thickness, uint32_t color, int segments) {
    arc(cx, cy, radius, 0.0f, kTwoPi, thickness, color, segments);
}

void UiDraw::disc(float cx, float cy, float radius, uint32_t color, int segments) {
    // Fan with a feathered rim: the shape coordinate carries the distance from the rim.
    for (int i = 0; i < segments; ++i) {
        float a0 = kTwoPi * static_cast<float>(i) / static_cast<float>(segments);
        float a1 = kTwoPi * static_cast<float>(i + 1) / static_cast<float>(segments);
        float r = radius + 1.0f;
        push(cx, cy, 0.0f, radius, color, 0.0f, 0.0f);
        push(cx + std::cos(a0) * r, cy + std::sin(a0) * r, r, radius, color, 0.0f, 0.0f);
        push(cx + std::cos(a1) * r, cy + std::sin(a1) * r, r, radius, color, 0.0f, 0.0f);
    }
}

float UiDraw::textWidth(float size, const char* str) { return fontTextWidth(str) * size / kFontCapHeight; }

float UiDraw::text(float x, float y, float size, uint32_t color, Align align, const char* str, float weight) {
    float unit = size / kFontCapHeight;
    float w = fontTextWidth(str) * unit;
    if (align == Align::Center) x -= w * 0.5f;
    else if (align == Align::Right) x -= w;
    const char* p = str;
    float pen = x;
    float threshold = 0.5f - weight;
    for (;;) {
        int g = fontNextGlyph(p);
        if (g < 0) break;
        float adv = fontAdvance(g);
        if (g != 0) {
            // Quad covering the glyph cell region with a margin for the stroke and its outline.
            float gx0 = -1.2f, gx1 = minf(adv + 0.2f, 6.4f), gyTop = 9.4f, gyBottom = -0.9f;
            float uv[4];
            fontAtlasRect(g, gx0, gyTop, gx1, gyBottom, uv);
            float sx0 = pen + gx0 * unit, sx1 = pen + gx1 * unit;
            float sy0 = y - (gyTop - kFontBaseline) * unit, sy1 = y - (gyBottom - kFontBaseline) * unit;
            push(sx0, sy0, uv[0], uv[1], color, 1.0f, threshold);
            push(sx1, sy0, uv[2], uv[1], color, 1.0f, threshold);
            push(sx1, sy1, uv[2], uv[3], color, 1.0f, threshold);
            push(sx0, sy0, uv[0], uv[1], color, 1.0f, threshold);
            push(sx1, sy1, uv[2], uv[3], color, 1.0f, threshold);
            push(sx0, sy1, uv[0], uv[3], color, 1.0f, threshold);
        }
        pen += adv * unit;
    }
    return w;
}

float UiDraw::textf(float x, float y, float size, uint32_t color, Align align, const char* fmt, ...) {
    char buf[512];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);
    return text(x, y, size, color, align, buf);
}

} // namespace bw
