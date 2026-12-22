// Resolution independent two-dimensional drawing list for the HUD and the menus.
#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "ui/font.h"

namespace bw {

/// Display color with straight alpha.
struct Ink {
    float r{1}, g{1}, b{1}, a{1};
    constexpr Ink Fade(float factor) const { return {r, g, b, a * factor}; }
};

enum class Align : uint8_t { Left, Center, Right };

/// One shape for shaders/hud.frag. All coordinates are pixels.
struct HudShape {
    Vec4 bounds;
    Vec4 a, b;
    uint32_t fill{}, stroke{};
    uint32_t type{};
    float width{};
};
static_assert(sizeof(HudShape) == 64);

class Canvas {
public:
    explicit Canvas(const Font& font) : font_(font) {}

    void Begin(float width, float height) {
        width_ = width;
        height_ = height;
        shapes_.clear();
    }
    float Width() const { return width_; }
    float Height() const { return height_; }

    /// Draws one line of text. `y` is the baseline, `size` the height of capital letters. Returns the width.
    float Text(float x, float y, float size, std::string_view text, Ink ink, Align align = Align::Left, float shadow = 0.55f);
    float TextWidth(std::string_view text, float size) const { return font_.Width(text) * size; }
    /// Breaks text at spaces and returns the baseline after the last line.
    float Paragraph(float x, float y, float size, float maxWidth, float leading, std::string_view text, Ink ink, Align align = Align::Left);

    void Panel(float x, float y, float w, float h, float radius, Ink fill, Ink border = {0, 0, 0, 0}, float borderWidth = 1.0f);
    void Line(Vec2 a, Vec2 b, float width, Ink ink);
    void Polyline(std::initializer_list<Vec2> points, float width, Ink ink, bool closed = false);
    void Circle(Vec2 center, float radius, float width, Ink ink);
    void Disk(Vec2 center, float radius, Ink ink);
    /// Arc between two angles, clockwise from the top.
    void Arc(Vec2 center, float radius, float width, float from, float to, Ink ink);
    void Triangle(Vec2 a, Vec2 b, Vec2 c, Ink ink);

    const std::vector<HudShape>& Shapes() const { return shapes_; }

private:
    static uint32_t Pack(Ink ink);
    const Font& font_;
    float width_{1}, height_{1};
    std::vector<HudShape> shapes_;
};

}  // namespace bw
