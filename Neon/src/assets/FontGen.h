#pragma once

#include <cstdint>
#include <vector>
#include <array>

namespace bw {

struct GlyphInfo {
    float u0 = 0.0f, v0 = 0.0f, u1 = 0.0f, v1 = 0.0f;
    float advance = 0.62f; // Normalized advance relative to line height
};

struct FontAtlas {
    int width = 512;
    int height = 256;
    std::vector<uint8_t> rgba; // White RGB + crisp smooth alpha
    std::array<GlyphInfo, 128> glyphs{};
};

// Generates an original crisp aviation HUD font atlas (ASCII 32..126) using
// procedural anti-aliased stroke segments & arcs — zero external font files!
FontAtlas GenerateAviationFontAtlas();

} // namespace bw
