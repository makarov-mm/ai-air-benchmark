#include "ui/canvas.h"

#include <algorithm>

namespace bw {
namespace {
enum ShapeType : uint32_t { kGlyph, kPanel, kLine, kArc, kTriangle };
}

uint32_t Canvas::Pack(Ink ink) {
    const auto pack = [](float v) { return static_cast<uint32_t>(std::lround(Saturate(v) * 255.0f)); };
    return pack(ink.r) | (pack(ink.g) << 8) | (pack(ink.b) << 16) | (pack(ink.a) << 24);
}

float Canvas::Text(float x, float y, float size, std::string_view text, Ink ink, Align align, float shadow) {
    const float width = TextWidth(text, size);
    if (align == Align::Center) x -= width * 0.5f;
    if (align == Align::Right) x -= width;
    const float scale = size / Font::kCapTexels;
    for (size_t i = 0; i < text.size(); ++i) {
        // A hyphen between spaces is set as a long dash.
        const bool dash = text[i] == '-' && i > 0 && i + 1 < text.size() && text[i - 1] == ' ' && text[i + 1] == ' ';
        const char c = dash ? Font::kLongDash : text[i];
        if (c != ' ') {
            const Vec2 cell = Font::CellOrigin(Font::Index(c));
            HudShape s;
            const float left = x - Font::kMarginX * scale, top = y - Font::kBaseline * scale;
            s.bounds = {left, top, left + Font::kCellWidth * scale, top + Font::kCellHeight * scale};
            s.a = {cell.x / static_cast<float>(Font::AtlasWidth()), cell.y / static_cast<float>(Font::AtlasHeight()), (cell.x + Font::kCellWidth) / static_cast<float>(Font::AtlasWidth()),
                   (cell.y + Font::kCellHeight) / static_cast<float>(Font::AtlasHeight())};
            s.fill = Pack(ink);
            s.stroke = Pack({0.0f, 0.0f, 0.0f, shadow * ink.a});
            s.type = kGlyph;
            s.width = Font::kRange * scale;
            shapes_.push_back(s);
        }
        x += font_.Advance(c) * size;
    }
    return width;
}

float Canvas::Paragraph(float x, float y, float size, float maxWidth, float leading, std::string_view text, Ink ink, Align align) {
    size_t begin = 0;
    while (begin < text.size()) {
        size_t end = begin, fit = std::string_view::npos;
        while (end < text.size()) {
            const size_t next = std::min(text.find(' ', end), text.size());
            if (TextWidth(text.substr(begin, next - begin), size) > maxWidth && fit != std::string_view::npos) break;
            fit = next;
            end = next + 1;
        }
        Text(x, y, size, text.substr(begin, fit - begin), ink, align);
        begin = fit + 1;
        y += leading;
    }
    return y;
}

void Canvas::Panel(float x, float y, float w, float h, float radius, Ink fill, Ink border, float borderWidth) {
    HudShape s;
    s.bounds = {x - 1.5f, y - 1.5f, x + w + 1.5f, y + h + 1.5f};
    s.a = {x + w * 0.5f, y + h * 0.5f, w * 0.5f, h * 0.5f};
    s.b = {radius, 0, 0, 0};
    s.fill = Pack(fill);
    s.stroke = Pack(border);
    s.type = kPanel;
    s.width = borderWidth;
    shapes_.push_back(s);
}

void Canvas::Line(Vec2 a, Vec2 b, float width, Ink ink) {
    HudShape s;
    const float pad = width * 0.5f + 2.5f;
    s.bounds = {std::min(a.x, b.x) - pad, std::min(a.y, b.y) - pad, std::max(a.x, b.x) + pad, std::max(a.y, b.y) + pad};
    s.a = {a.x, a.y, b.x, b.y};
    s.fill = Pack(ink);
    s.type = kLine;
    s.width = width;
    shapes_.push_back(s);
}

void Canvas::Polyline(std::initializer_list<Vec2> points, float width, Ink ink, bool closed) {
    const Vec2* p = points.begin();
    for (size_t i = 0; i + 1 < points.size(); ++i) Line(p[i], p[i + 1], width, ink);
    if (closed && points.size() > 2) Line(p[points.size() - 1], p[0], width, ink);
}

void Canvas::Arc(Vec2 center, float radius, float width, float from, float to, Ink ink) {
    HudShape s;
    const float pad = radius + width * 0.5f + 2.5f;
    s.bounds = {center.x - pad, center.y - pad, center.x + pad, center.y + pad};
    s.a = {center.x, center.y, radius, 0.0f};
    s.b = {0.5f * (from + to), 0.5f * (to - from), 0, 0};
    s.fill = Pack(ink);
    s.type = kArc;
    s.width = width;
    shapes_.push_back(s);
}

void Canvas::Circle(Vec2 center, float radius, float width, Ink ink) { Arc(center, radius, width, -kPiF, kPiF, ink); }
void Canvas::Disk(Vec2 center, float radius, Ink ink) { Arc(center, radius * 0.5f, radius, -kPiF, kPiF, ink); }

void Canvas::Triangle(Vec2 a, Vec2 b, Vec2 c, Ink ink) {
    if (Cross(b - a, c - a) < 0.0f) std::swap(b, c);
    HudShape s;
    s.bounds = {std::min({a.x, b.x, c.x}) - 1.5f, std::min({a.y, b.y, c.y}) - 1.5f, std::max({a.x, b.x, c.x}) + 1.5f, std::max({a.y, b.y, c.y}) + 1.5f};
    s.a = {a.x, a.y, b.x, b.y};
    s.b = {c.x, c.y, 0, 0};
    s.fill = Pack(ink);
    s.type = kTriangle;
    shapes_.push_back(s);
}

}  // namespace bw
