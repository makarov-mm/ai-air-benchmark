#include "ui/font.h"

#include <charconv>
#include <string>

#include "core/parallel.h"

namespace bw {
namespace {

// Every glyph is drawn with a round pen on a grid where capitals are ten units high.
//   M x y            start a new stroke
//   L x y            straight line
//   A cx cy r a b    arc from angle a to angle b in degrees, connected to the previous point
//   R x0 y0 x1 y1 r  closed rounded rectangle
//   P x y            dot
struct GlyphSource {
    char code;
    float width;
    const char* path;
};

constexpr GlyphSource kGlyphs[] = {
    {' ', 2.6f, ""},
    {'!', 0.6f, "M .3 10 L .3 3.4 P .3 .1"},
    {'"', 2.4f, "M .3 10 L .3 7.6 M 2.1 10 L 2.1 7.6"},
    {'#', 6.0f, "M 1.6 0 L 2.6 10 M 3.6 0 L 4.6 10 M .3 3.4 L 5.4 3.4 M .7 6.8 L 5.8 6.8"},
    {'$', 5.4f, "A 2.7 6.95 2.1 20 270 A 2.7 2.95 1.95 90 -160 M 2.7 10.6 L 2.7 -.6"},
    {'%', 7.4f, "R 0 6 2.6 10 1.3 R 4.8 0 7.4 4 1.3 M 6.2 10 L 1.2 0"},
    {'&', 6.6f, "M 6.4 0 L 1.2 7.0 A 2.7 8.1 1.85 210 -30 L .9 4.6 A 2.5 2.5 2.5 130 310 L 6.2 4.6"},
    {'\'', 0.6f, "M .3 10 L .3 7.6"},
    {'(', 2.4f, "M 2.2 11 L 1.2 9.4 A 6.2 5 6.2 146 214 L 2.2 -1"},
    {')', 2.4f, "M .2 11 L 1.2 9.4 A -3.8 5 6.2 34 -34 L .2 -1"},
    {'*', 4.2f, "M 2.1 9.8 L 2.1 5.6 M .3 8.8 L 3.9 6.6 M 3.9 8.8 L .3 6.6"},
    {'+', 4.8f, "M 0 4.6 L 4.8 4.6 M 2.4 7 L 2.4 2.2"},
    {',', 0.9f, "M .7 .2 L .2 -1.7"},
    {'-', 3.0f, "M 0 4.7 L 3.0 4.7"},
    {'.', 0.6f, "P .3 .1"},
    {'/', 4.2f, "M 0 -.6 L 4.2 10.6"},
    {'0', 5.4f, "R 0 0 5.4 10 2.7"},
    {'1', 5.4f, "M .9 7.8 L 3.0 10 L 3.0 0"},
    {'2', 5.4f, "A 2.65 7.35 2.6 168 -28 L .1 0 L 5.3 0"},
    {'3', 5.4f, "A 2.55 7.5 2.45 150 -90 M 1.7 5.05 L 2.6 5.05 A 2.6 2.55 2.55 90 -152"},
    {'4', 5.4f, "M 4.1 0 L 4.1 10 L .1 3.0 L 5.5 3.0"},
    {'5', 5.4f, "M 4.9 10 L .7 10 L .4 5.5 A 2.5 3.05 2.95 128 -146"},
    {'6', 5.4f, "R 0 0 5.4 5.9 2.7 M 0 3.2 L 0 6.8 A 2.95 7.05 2.95 180 48"},
    {'7', 5.4f, "M 0 10 L 5.3 10 L 1.9 0"},
    {'8', 5.4f, "R .35 5.2 5.05 10 2.35 R 0 0 5.4 5.2 2.5"},
    {'9', 5.4f, "R 0 4.1 5.4 10 2.7 M 5.4 6.8 L 5.4 3.2 A 2.45 2.95 2.95 0 -132"},
    {':', 0.6f, "P .3 6.4 P .3 1.2"},
    {';', 0.9f, "P .6 6.4 M .7 1.2 L .2 -.8"},
    {'<', 4.6f, "M 4.4 8 L .2 4.6 L 4.4 1.2"},
    {'=', 4.6f, "M 0 6.2 L 4.6 6.2 M 0 3.0 L 4.6 3.0"},
    {'>', 4.6f, "M .2 8 L 4.4 4.6 L .2 1.2"},
    {'?', 4.8f, "A 2.4 7.6 2.4 168 -40 L 2.4 4.4 L 2.4 3.2 P 2.4 .1"},
    {'@', 7.6f, "A 3.8 4.6 3.8 -40 300 R 2.2 2.8 5.2 6.4 1.4 M 5.2 6.4 L 5.4 3.0 L 7.2 3.4"},
    {'A', 6.2f, "M 0 0 L 3.1 10 L 6.2 0 M 1.05 3.2 L 5.15 3.2"},
    {'B', 5.6f, "M 0 5.25 L 0 10 L 3.0 10 A 3.0 7.63 2.37 90 -90 L 0 5.25 M 3.0 5.25 A 3.0 2.63 2.63 90 -90 L 0 0 L 0 5.25"},
    {'C', 5.6f, "A 2.8 7.2 2.8 8 180 L 0 2.8 A 2.8 2.8 2.8 180 352"},
    {'D', 5.8f, "M 0 0 L 0 10 L 2.8 10 A 2.8 7 3 90 0 L 5.8 3 A 2.8 3 3 0 -90 L 0 0"},
    {'E', 4.9f, "M 4.9 10 L 0 10 L 0 0 L 4.9 0 M 0 5.2 L 4.2 5.2"},
    {'F', 4.8f, "M 4.8 10 L 0 10 L 0 0 M 0 5.0 L 4.1 5.0"},
    {'G', 5.8f, "A 2.85 7.2 2.85 12 180 L 0 2.8 A 2.85 2.8 2.85 180 360 L 5.7 4.7 L 3.4 4.7"},
    {'H', 5.8f, "M 0 0 L 0 10 M 5.8 0 L 5.8 10 M 0 5.1 L 5.8 5.1"},
    {'I', 0.6f, "M .3 0 L .3 10"},
    {'J', 4.6f, "M 4.6 10 L 4.6 2.3 A 2.3 2.3 2.3 0 -170"},
    {'K', 5.6f, "M 0 0 L 0 10 M 5.3 10 L 0 3.7 M 1.9 5.95 L 5.6 0"},
    {'L', 4.7f, "M 0 10 L 0 0 L 4.7 0"},
    {'M', 7.2f, "M 0 0 L 0 10 L 3.6 3.4 L 7.2 10 L 7.2 0"},
    {'N', 6.0f, "M 0 0 L 0 10 L 6.0 0 L 6.0 10"},
    {'O', 6.0f, "R 0 0 6.0 10 2.9"},
    {'P', 5.4f, "M 0 0 L 0 10 L 2.8 10 A 2.8 7.25 2.75 90 -90 L 0 4.5"},
    {'Q', 6.0f, "R 0 0 6.0 10 2.9 M 3.7 2.3 L 6.4 -.7"},
    {'R', 5.6f, "M 0 0 L 0 10 L 2.8 10 A 2.8 7.25 2.75 90 -90 L 0 4.5 M 2.9 4.5 L 5.6 0"},
    {'S', 5.4f, "A 2.75 7.45 2.55 18 270 A 2.65 2.5 2.4 90 -162"},
    {'T', 5.6f, "M 0 10 L 5.6 10 M 2.8 10 L 2.8 0"},
    {'U', 5.8f, "M 0 10 L 0 2.9 A 2.9 2.9 2.9 180 360 L 5.8 10"},
    {'V', 6.0f, "M 0 10 L 3.0 0 L 6.0 10"},
    {'W', 8.6f, "M 0 10 L 2.1 0 L 4.3 7.8 L 6.5 0 L 8.6 10"},
    {'X', 5.8f, "M 0 0 L 5.8 10 M 0 10 L 5.8 0"},
    {'Y', 5.8f, "M 0 10 L 2.9 4.7 L 5.8 10 M 2.9 4.7 L 2.9 0"},
    {'Z', 5.4f, "M 0 10 L 5.4 10 L 0 0 L 5.4 0"},
    {'[', 2.0f, "M 2.0 11 L 0 11 L 0 -1 L 2.0 -1"},
    {'\\', 4.2f, "M 0 10.6 L 4.2 -.6"},
    {']', 2.0f, "M 0 11 L 2.0 11 L 2.0 -1 L 0 -1"},
    {'^', 2.8f, "R 0 7.2 2.8 10 1.4"},          // Used as the degree sign
    {'_', 5.0f, "M 0 -1 L 5.0 -1"},
    {'|', 0.6f, "M .3 11 L .3 -1"},
    {Font::kLongDash, 7.0f, "M 0 4.7 L 7.0 4.7"},
};

struct Segment { Vec2 a, b; };

std::vector<Segment> ParsePath(const char* path) {
    std::vector<Segment> out;
    const std::string text(path);
    size_t at = 0;
    const auto skip = [&] { while (at < text.size() && text[at] == ' ') ++at; };
    const auto number = [&] {
        skip();
        float value = 0.0f;
        const auto [end, code] = std::from_chars(text.data() + at, text.data() + text.size(), value);
        static_cast<void>(code);
        at = static_cast<size_t>(end - text.data());
        return value;
    };
    Vec2 pen;
    bool down = false;
    const auto arc = [&](Vec2 c, float r, float from, float to) {
        const int steps = std::max(4, static_cast<int>(std::abs(to - from) / 6.0f));
        for (int i = 0; i <= steps; ++i) {
            const float angle = Radians(Lerp(from, to, static_cast<float>(i) / static_cast<float>(steps)));
            const Vec2 p{c.x + std::cos(angle) * r, c.y + std::sin(angle) * r};
            if (down) out.push_back({pen, p});
            pen = p;
            down = true;
        }
    };
    for (skip(); at < text.size(); skip()) {
        const char command = text[at++];
        if (command == 'M') {
            pen.x = number();
            pen.y = number();
            down = true;
        } else if (command == 'L') {
            Vec2 p;
            p.x = number();
            p.y = number();
            out.push_back({pen, p});
            pen = p;
        } else if (command == 'P') {
            Vec2 p;
            p.x = number();
            p.y = number();
            out.push_back({p, p + Vec2{0.001f, 0.0f}});
            down = false;
        } else if (command == 'A') {
            Vec2 c;
            c.x = number();
            c.y = number();
            const float r = number(), from = number(), to = number();
            arc(c, r, from, to);
        } else if (command == 'R') {
            const float x0 = number(), y0 = number(), x1 = number(), y1 = number(), r = number();
            down = false;
            arc({x1 - r, y1 - r}, r, 0, 90);
            arc({x0 + r, y1 - r}, r, 90, 180);
            arc({x0 + r, y0 + r}, r, 180, 270);
            arc({x1 - r, y0 + r}, r, 270, 360);
            out.push_back({pen, {x1, y1 - r}});
            down = false;
        }
    }
    return out;
}

}  // namespace

size_t Font::Index(char c) {
    auto code = static_cast<unsigned char>(c);
    if (code >= 'a' && code <= 'z') code = static_cast<unsigned char>(code - 'a' + 'A');
    return code >= 32 && code < 128 ? static_cast<size_t>(code - 32) : static_cast<size_t>('?' - 32);
}

Font::Font() : atlas_(static_cast<size_t>(AtlasWidth()) * static_cast<size_t>(AtlasHeight()), 0) {
    constexpr float kPen = 0.66f, kSpacing = 2.05f;     // Half stroke width and gap between letters in glyph units
    constexpr float kScale = kCapTexels / 10.0f;
    ParallelFor(static_cast<int>(std::size(kGlyphs)), 4, [&](int begin, int end) {
        for (int g = begin; g < end; ++g) {
            const GlyphSource& source = kGlyphs[g];
            const size_t index = Index(source.code);
            glyphs_[index].advance = (source.width + kSpacing) * 0.1f;
            const std::vector<Segment> segments = ParsePath(source.path);
            const Vec2 cell = CellOrigin(index);
            for (int y = 0; y < kCellHeight; ++y) {
                for (int x = 0; x < kCellWidth; ++x) {
                    const Vec2 p{(static_cast<float>(x) + 0.5f - kMarginX) / kScale, (kBaseline - static_cast<float>(y) - 0.5f) / kScale};
                    float best = 1e9f;
                    for (const Segment& s : segments) {
                        const Vec2 d = s.b - s.a, q = p - s.a;
                        const float t = Saturate(Dot(q, d) / std::max(Dot(d, d), 1e-9f));
                        best = std::min(best, Length(q - d * t));
                    }
                    const float inside = (kPen - best) * kScale;
                    atlas_[(static_cast<size_t>(cell.y) + static_cast<size_t>(y)) * static_cast<size_t>(AtlasWidth()) + static_cast<size_t>(cell.x) + static_cast<size_t>(x)] =
                        static_cast<uint8_t>(Saturate(inside / kRange + 0.5f) * 255.0f + 0.5f);
                }
            }
        }
    });
}

float Font::Width(std::string_view text) const {
    float sum = 0.0f;
    for (size_t i = 0; i < text.size(); ++i) {
        const bool dash = text[i] == '-' && i > 0 && i + 1 < text.size() && text[i - 1] == ' ' && text[i + 1] == ' ';
        sum += Advance(dash ? kLongDash : text[i]);
    }
    return text.empty() ? 0.0f : sum - 0.205f;
}

}  // namespace bw
