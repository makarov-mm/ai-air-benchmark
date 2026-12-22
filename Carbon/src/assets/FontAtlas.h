#pragma once

#include <array>
#include <vector>
#include <string_view>
#include <cstdint>
#include "core/Math.h"

namespace bw {

struct GlyphMetrics {
    float u0 = 0.0f;
    float v0 = 0.0f;
    float u1 = 0.0f;
    float v1 = 0.0f;
    float widthPx = 0.0f;
    float heightPx = 0.0f;
    float advancePx = 0.0f;
};

// Custom procedural English vector-rasterized font atlas (ASCII 32..126).
// Zero external font files or OS GDI dependencies; rendered directly through Vulkan!
class FontAtlas {
public:
    static constexpr int kAtlasWidth = 512;
    static constexpr int kAtlasHeight = 512;
    static constexpr int kFirstChar = 32;
    static constexpr int kLastChar = 126;
    static constexpr int kGlyphCount = kLastChar - kFirstChar + 1;
    static constexpr float kBaseCapHeightPx = 28.0f;

    FontAtlas();
    void Generate();

    const std::vector<uint8_t>& GetRgbaPixels() const { return m_rgbaPixels; }
    const GlyphMetrics& GetGlyph(char c) const;
    float MeasureTextWidth(std::string_view text, float pixelHeight) const;

private:
    std::vector<uint8_t> m_rgbaPixels;
    std::array<GlyphMetrics, kGlyphCount> m_glyphs{};
};

} // namespace bw
