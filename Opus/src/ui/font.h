// Original stroke font of the instrument panels, converted into a signed distance atlas at startup.
#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

#include "core/math.h"

namespace bw {

class Font {
public:
    static constexpr int kCellWidth = 64, kCellHeight = 80;    ///< Texels per glyph
    static constexpr int kColumns = 16, kRows = 6;
    static constexpr float kCapTexels = 48.0f;                 ///< Height of a capital letter in the atlas
    static constexpr float kRange = 10.0f;                     ///< Texels between full and no coverage
    static constexpr float kMarginX = 11.0f, kBaseline = 64.0f;
    static constexpr char kLongDash = '\x7F';

    Font();

    /// Advance in units of the cap height.
    float Advance(char c) const { return glyphs_[Index(c)].advance; }
    float Width(std::string_view text) const;
    static size_t Index(char c);
    static Vec2 CellOrigin(size_t index) {
        return {static_cast<float>(index % kColumns) * kCellWidth, static_cast<float>(index / kColumns) * kCellHeight};
    }
    static constexpr int AtlasWidth() { return kCellWidth * kColumns; }
    static constexpr int AtlasHeight() { return kCellHeight * kRows; }
    const std::vector<uint8_t>& Atlas() const { return atlas_; }

private:
    struct Glyph { float advance{}; };
    std::array<Glyph, 96> glyphs_{};
    std::vector<uint8_t> atlas_;
};

}  // namespace bw
