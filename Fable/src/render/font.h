// BREAKWATER - original stroke font. Every glyph is a set of polylines on a small grid; the glyphs are
// rasterized into a signed distance atlas for the GPU and can be evaluated directly on the CPU.
//
// Glyph units: the baseline is y = 2, capital letters reach y = 8 (cap height 6), lower case
// letters reach y = 6 and descenders go down to y = 0. Most glyphs are 4 units wide.
#pragma once

#include <cstdint>
#include <vector>

namespace bw {

constexpr int kFontGlyphCount = 97;      // ASCII 32..126, em dash, degree sign
constexpr int kFontGlyphEmDash = 95;
constexpr int kFontGlyphDegree = 96;
constexpr int kFontCellW = 48, kFontCellH = 64;
constexpr int kFontAtlasW = 1024, kFontAtlasH = 512;
constexpr float kFontCapHeight = 6.0f;
constexpr float kFontBaseline = 2.0f;
constexpr float kFontCellOriginX = -1.5f; // glyph x at the left edge of a cell
constexpr float kFontCellTopY = 9.6667f;  // glyph y at the top edge of a cell
constexpr float kFontPixelsPerUnit = 6.0f;
constexpr float kFontStrokeHalfWidth = 0.42f;
constexpr float kFontDistanceRange = 1.0f; // glyph units mapped to half of the 8-bit range

// Decodes the next glyph of a UTF-8 string and advances the pointer. Unknown characters map to '?'.
int fontNextGlyph(const char*& text);
// Horizontal advance of a glyph in glyph units.
float fontAdvance(int glyph);
// Width of a text in glyph units.
float fontTextWidth(const char* text);
// Distance from a point (glyph units) to the strokes of a glyph (center lines).
float fontDistance(int glyph, float x, float y);
// Atlas coordinates (u0, v0, u1, v1) of a rectangle given in glyph units (x0, yTop) .. (x1, yBottom).
void fontAtlasRect(int glyph, float x0, float yTop, float x1, float yBottom, float uv[4]);
// Builds the 8-bit signed distance atlas (kFontAtlasW x kFontAtlasH).
void fontBuildAtlas(std::vector<uint8_t>& pixels);

} // namespace bw
