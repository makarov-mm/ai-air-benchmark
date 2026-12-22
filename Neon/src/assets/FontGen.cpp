#include "FontGen.h"
#include "../core/Math.h"
#include <cmath>
#include <algorithm>
#include <vector>

namespace bw {

namespace {

// Stroke segment in normalized glyph coordinates [0..1] x [0..1] (y=0 top, y=1 bottom)
struct StrokeSeg {
    float x0, y0, x1, y1;
};

float DistPointToSegment(float px, float py, float ax, float ay, float bx, float by) noexcept {
    float abx = bx - ax, aby = by - ay;
    float apx = px - ax, apy = py - ay;
    float len2 = abx * abx + aby * aby;
    float t = (len2 > 1e-6f) ? Saturate((apx * abx + apy * aby) / len2) : 0.0f;
    float dx = ax + abx * t - px;
    float dy = ay + aby * t - py;
    return std::sqrt(dx * dx + dy * dy);
}

// Helper to append a polyline or oval arc as smooth segments
void AddPoly(std::vector<StrokeSeg>& s, std::initializer_list<std::pair<float, float>> pts) {
    auto it = pts.begin();
    if (it == pts.end()) return;
    auto prev = *it++;
    for (; it != pts.end(); ++it) {
        s.push_back({prev.first, prev.second, it->first, it->second});
        prev = *it;
    }
}

void AddArc(std::vector<StrokeSeg>& s, float cx, float cy, float rx, float ry, float a0Deg, float a1Deg, int steps = 10) {
    float prevX = cx + std::cos(a0Deg * kDegToRad) * rx;
    float prevY = cy + std::sin(a0Deg * kDegToRad) * ry;
    for (int i = 1; i <= steps; ++i) {
        float a = Lerp(a0Deg, a1Deg, static_cast<float>(i) / static_cast<float>(steps)) * kDegToRad;
        float x = cx + std::cos(a) * rx;
        float y = cy + std::sin(a) * ry;
        s.push_back({prevX, prevY, x, y});
        prevX = x;
        prevY = y;
    }
}

void BuildGlyphStrokes(char ch, std::vector<StrokeSeg>& s) {
    s.clear();
    // Map lowercase to slightly smaller clean small-caps / aviation typography or crisp lowercase
    // Actually let's build full distinct uppercase, digits, symbols, AND clean lowercase!
    const float L = 0.20f, R = 0.80f, M = 0.50f;
    const float T = 0.14f, B = 0.86f, H = 0.50f;

    switch (ch) {
        // Digits 0-9 (clean aviation tabular figures)
        case '0':
            AddArc(s, M, 0.34f, 0.28f, 0.20f, 180, 360, 8);
            AddArc(s, M, 0.66f, 0.28f, 0.20f, 0, 180, 8);
            AddPoly(s, {{L + 0.02f, 0.34f}, {L + 0.02f, 0.66f}});
            AddPoly(s, {{R - 0.02f, 0.34f}, {R - 0.02f, 0.66f}});
            AddPoly(s, {{0.30f, 0.72f}, {0.70f, 0.28f}}); // Crisp aviation slash inside 0
            break;
        case '1':
            AddPoly(s, {{0.34f, 0.26f}, {M, T}, {M, B}});
            AddPoly(s, {{0.30f, B}, {0.72f, B}});
            break;
        case '2':
            AddArc(s, M, 0.32f, 0.27f, 0.18f, 195, 360, 8);
            AddPoly(s, {{0.77f, 0.32f}, {0.76f, 0.42f}, {0.22f, B}, {0.78f, B}});
            break;
        case '3':
            AddArc(s, M, 0.31f, 0.26f, 0.17f, 200, 445, 9);
            AddArc(s, M, 0.67f, 0.28f, 0.19f, 270, 520, 9);
            break;
        case '4':
            AddPoly(s, {{0.66f, B}, {0.66f, T}, {0.20f, 0.62f}, {0.80f, 0.62f}});
            break;
        case '5':
            AddPoly(s, {{0.76f, T}, {0.26f, T}, {0.24f, 0.46f}, {0.52f, 0.44f}});
            AddArc(s, M, 0.65f, 0.28f, 0.21f, 270, 515, 10);
            break;
        case '6':
            AddArc(s, M, 0.35f, 0.27f, 0.21f, 180, 340, 8);
            AddPoly(s, {{0.23f, 0.35f}, {0.23f, 0.65f}});
            AddArc(s, M, 0.65f, 0.27f, 0.21f, 0, 360, 12);
            break;
        case '7':
            AddPoly(s, {{0.22f, T}, {0.78f, T}, {0.42f, B}});
            break;
        case '8':
            AddArc(s, M, 0.31f, 0.25f, 0.17f, 0, 360, 12);
            AddArc(s, M, 0.67f, 0.28f, 0.19f, 0, 360, 12);
            break;
        case '9':
            AddArc(s, M, 0.35f, 0.27f, 0.21f, 0, 360, 12);
            AddPoly(s, {{0.77f, 0.35f}, {0.77f, 0.65f}});
            AddArc(s, M, 0.65f, 0.27f, 0.21f, 0, 160, 8);
            break;

        // Uppercase A-Z
        case 'A':
            AddPoly(s, {{0.18f, B}, {M, T}, {0.82f, B}});
            AddPoly(s, {{0.30f, 0.62f}, {0.70f, 0.62f}});
            break;
        case 'B':
            AddPoly(s, {{0.24f, B}, {0.24f, T}, {0.56f, T}});
            AddArc(s, 0.56f, 0.31f, 0.20f, 0.17f, 270, 450, 8);
            AddPoly(s, {{0.56f, 0.48f}, {0.24f, 0.48f}});
            AddArc(s, 0.57f, 0.67f, 0.22f, 0.19f, 270, 450, 8);
            AddPoly(s, {{0.57f, B}, {0.24f, B}});
            break;
        case 'C':
            AddArc(s, 0.54f, 0.35f, 0.30f, 0.21f, 180, 330, 8);
            AddPoly(s, {{0.24f, 0.35f}, {0.24f, 0.65f}});
            AddArc(s, 0.54f, 0.65f, 0.30f, 0.21f, 30, 180, 8);
            break;
        case 'D':
            AddPoly(s, {{0.24f, B}, {0.24f, T}, {0.48f, T}});
            AddArc(s, 0.48f, H, 0.31f, 0.36f, 270, 450, 10);
            AddPoly(s, {{0.48f, B}, {0.24f, B}});
            break;
        case 'E':
            AddPoly(s, {{0.76f, T}, {0.24f, T}, {0.24f, B}, {0.78f, B}});
            AddPoly(s, {{0.24f, 0.49f}, {0.68f, 0.49f}});
            break;
        case 'F':
            AddPoly(s, {{0.76f, T}, {0.24f, T}, {0.24f, B}});
            AddPoly(s, {{0.24f, 0.49f}, {0.68f, 0.49f}});
            break;
        case 'G':
            AddArc(s, 0.53f, 0.35f, 0.30f, 0.21f, 180, 335, 8);
            AddPoly(s, {{0.23f, 0.35f}, {0.23f, 0.65f}});
            AddArc(s, 0.53f, 0.65f, 0.28f, 0.21f, 0, 180, 8);
            AddPoly(s, {{0.81f, 0.65f}, {0.81f, 0.52f}, {0.54f, 0.52f}});
            break;
        case 'H':
            AddPoly(s, {{0.23f, T}, {0.23f, B}});
            AddPoly(s, {{0.77f, T}, {0.77f, B}});
            AddPoly(s, {{0.23f, H}, {0.77f, H}});
            break;
        case 'I':
            AddPoly(s, {{M, T}, {M, B}});
            AddPoly(s, {{0.34f, T}, {0.66f, T}});
            AddPoly(s, {{0.34f, B}, {0.66f, B}});
            break;
        case 'J':
            AddPoly(s, {{0.70f, T}, {0.70f, 0.66f}});
            AddArc(s, 0.47f, 0.66f, 0.23f, 0.20f, 0, 175, 8);
            AddPoly(s, {{0.46f, T}, {0.76f, T}});
            break;
        case 'K':
            AddPoly(s, {{0.24f, T}, {0.24f, B}});
            AddPoly(s, {{0.78f, T}, {0.26f, 0.54f}});
            AddPoly(s, {{0.42f, 0.45f}, {0.80f, B}});
            break;
        case 'L':
            AddPoly(s, {{0.25f, T}, {0.25f, B}, {0.78f, B}});
            break;
        case 'M':
            AddPoly(s, {{0.18f, B}, {0.18f, T}, {M, 0.58f}, {0.82f, T}, {0.82f, B}});
            break;
        case 'N':
            AddPoly(s, {{0.23f, B}, {0.23f, T}, {0.77f, B}, {0.77f, T}});
            break;
        case 'O':
            AddArc(s, M, 0.35f, 0.29f, 0.21f, 180, 360, 8);
            AddArc(s, M, 0.65f, 0.29f, 0.21f, 0, 180, 8);
            AddPoly(s, {{0.21f, 0.35f}, {0.21f, 0.65f}});
            AddPoly(s, {{0.79f, 0.35f}, {0.79f, 0.65f}});
            break;
        case 'P':
            AddPoly(s, {{0.24f, B}, {0.24f, T}, {0.56f, T}});
            AddArc(s, 0.56f, 0.33f, 0.23f, 0.19f, 270, 450, 8);
            AddPoly(s, {{0.56f, 0.52f}, {0.24f, 0.52f}});
            break;
        case 'Q':
            AddArc(s, M, 0.35f, 0.29f, 0.21f, 180, 360, 8);
            AddArc(s, M, 0.65f, 0.29f, 0.21f, 0, 180, 8);
            AddPoly(s, {{0.21f, 0.35f}, {0.21f, 0.65f}});
            AddPoly(s, {{0.79f, 0.35f}, {0.79f, 0.65f}});
            AddPoly(s, {{0.56f, 0.66f}, {0.84f, 0.90f}});
            break;
        case 'R':
            AddPoly(s, {{0.24f, B}, {0.24f, T}, {0.56f, T}});
            AddArc(s, 0.56f, 0.32f, 0.22f, 0.18f, 270, 450, 8);
            AddPoly(s, {{0.56f, 0.50f}, {0.24f, 0.50f}});
            AddPoly(s, {{0.50f, 0.50f}, {0.80f, B}});
            break;
        case 'S':
            AddArc(s, M, 0.31f, 0.26f, 0.17f, 110, 345, 9);
            AddArc(s, M, 0.68f, 0.27f, 0.18f, -70, 165, 9);
            break;
        case 'T':
            AddPoly(s, {{0.18f, T}, {0.82f, T}});
            AddPoly(s, {{M, T}, {M, B}});
            break;
        case 'U':
            AddPoly(s, {{0.23f, T}, {0.23f, 0.64f}});
            AddArc(s, M, 0.64f, 0.27f, 0.22f, 0, 180, 8);
            AddPoly(s, {{0.77f, 0.64f}, {0.77f, T}});
            break;
        case 'V':
            AddPoly(s, {{0.20f, T}, {M, B}, {0.80f, T}});
            break;
        case 'W':
            AddPoly(s, {{0.14f, T}, {0.32f, B}, {M, 0.42f}, {0.68f, B}, {0.86f, T}});
            break;
        case 'X':
            AddPoly(s, {{0.22f, T}, {0.78f, B}});
            AddPoly(s, {{0.78f, T}, {0.22f, B}});
            break;
        case 'Y':
            AddPoly(s, {{0.20f, T}, {M, 0.50f}, {0.80f, T}});
            AddPoly(s, {{M, 0.50f}, {M, B}});
            break;
        case 'Z':
            AddPoly(s, {{0.22f, T}, {0.78f, T}, {0.22f, B}, {0.78f, B}});
            break;

        // Punctuation & symbols
        case '.': AddPoly(s, {{0.48f, 0.82f}, {0.52f, 0.82f}}); break;
        case ',': AddPoly(s, {{0.52f, 0.80f}, {0.44f, 0.94f}}); break;
        case ':':
            AddPoly(s, {{0.48f, 0.38f}, {0.52f, 0.38f}});
            AddPoly(s, {{0.48f, 0.78f}, {0.52f, 0.78f}});
            break;
        case ';':
            AddPoly(s, {{0.48f, 0.38f}, {0.52f, 0.38f}});
            AddPoly(s, {{0.52f, 0.78f}, {0.44f, 0.92f}});
            break;
        case '-': AddPoly(s, {{0.26f, H}, {0.74f, H}}); break;
        case '_': AddPoly(s, {{0.18f, 0.88f}, {0.82f, 0.88f}}); break;
        case '+':
            AddPoly(s, {{0.24f, H}, {0.76f, H}});
            AddPoly(s, {{M, 0.24f}, {M, 0.76f}});
            break;
        case '=':
            AddPoly(s, {{0.24f, 0.40f}, {0.76f, 0.40f}});
            AddPoly(s, {{0.24f, 0.60f}, {0.76f, 0.60f}});
            break;
        case '/': AddPoly(s, {{0.72f, T}, {0.28f, B}}); break;
        case '\\': AddPoly(s, {{0.28f, T}, {0.72f, B}}); break;
        case '|': AddPoly(s, {{M, 0.10f}, {M, 0.90f}}); break;
        case '!':
            AddPoly(s, {{M, T}, {M, 0.64f}});
            AddPoly(s, {{M, 0.82f}, {M + 0.01f, 0.84f}});
            break;
        case '?':
            AddArc(s, M, 0.30f, 0.22f, 0.16f, 190, 440, 8);
            AddPoly(s, {{M, 0.46f}, {M, 0.64f}});
            AddPoly(s, {{M, 0.82f}, {M + 0.01f, 0.84f}});
            break;
        case '%':
            AddPoly(s, {{0.76f, T}, {0.24f, B}});
            AddArc(s, 0.30f, 0.26f, 0.11f, 0.11f, 0, 360, 8);
            AddArc(s, 0.70f, 0.74f, 0.11f, 0.11f, 0, 360, 8);
            break;
        case '(': AddArc(s, 0.66f, H, 0.26f, 0.38f, 115, 245, 8); break;
        case ')': AddArc(s, 0.34f, H, 0.26f, 0.38f, -65, 65, 8); break;
        case '[': AddPoly(s, {{0.62f, T}, {0.38f, T}, {0.38f, B}, {0.62f, B}}); break;
        case ']': AddPoly(s, {{0.38f, T}, {0.62f, T}, {0.62f, B}, {0.38f, B}}); break;
        case '<': AddPoly(s, {{0.70f, 0.24f}, {0.28f, H}, {0.70f, 0.76f}}); break;
        case '>': AddPoly(s, {{0.30f, 0.24f}, {0.72f, H}, {0.30f, 0.76f}}); break;
        case '\'': AddPoly(s, {{M, 0.14f}, {0.46f, 0.32f}}); break;
        case '"':
            AddPoly(s, {{0.38f, 0.14f}, {0.36f, 0.30f}});
            AddPoly(s, {{0.62f, 0.14f}, {0.60f, 0.30f}});
            break;
        case '*':
            AddPoly(s, {{M, 0.20f}, {M, 0.56f}});
            AddPoly(s, {{0.32f, 0.28f}, {0.68f, 0.48f}});
            AddPoly(s, {{0.68f, 0.28f}, {0.32f, 0.48f}});
            break;
        case '^': // Degree / caret symbol
            AddArc(s, M, 0.26f, 0.12f, 0.12f, 0, 360, 8);
            break;
        case ' ': break;
        default:
            // Lowercase a-z rendered as crisp aviation small-caps (78% cap height, clean & unmistakable)
            if (ch >= 'a' && ch <= 'z') {
                BuildGlyphStrokes(static_cast<char>(ch - 'a' + 'A'), s);
                for (auto& seg : s) {
                    seg.y0 = 0.26f + (seg.y0 - T) * 0.83f;
                    seg.y1 = 0.26f + (seg.y1 - T) * 0.83f;
                }
            }
            break;
    }
}

} // namespace

FontAtlas GenerateAviationFontAtlas() {
    FontAtlas atlas;
    atlas.width = 512;
    atlas.height = 256;
    atlas.rgba.assign(static_cast<size_t>(atlas.width * atlas.height * 4), 0u);

    // 16 columns x 6 rows = 96 cells covering ASCII 32..127 (each cell 32 x 42 px)
    constexpr int cols = 16;
    constexpr int cellW = 32;
    constexpr int cellH = 42;
    constexpr float strokeRadius = 0.068f;
    constexpr float aaWidth = 0.028f;

    std::vector<StrokeSeg> segs;
    for (int code = 32; code < 127; ++code) {
        int idx = code - 32;
        int cx = (idx % cols) * cellW;
        int cy = (idx / cols) * cellH;

        BuildGlyphStrokes(static_cast<char>(code), segs);

        for (int py = 0; py < cellH; ++py) {
            float ny = (static_cast<float>(py) + 0.5f) / static_cast<float>(cellH);
            for (int px = 0; px < cellW; ++px) {
                float nx = (static_cast<float>(px) + 0.5f) / static_cast<float>(cellW);
                float minD = 10.0f;
                for (const auto& sg : segs) {
                    float d = DistPointToSegment(nx, ny, sg.x0, sg.y0, sg.x1, sg.y1);
                    if (d < minD) minD = d;
                }
                float alpha = 1.0f - SmoothStep(strokeRadius - aaWidth * 0.5f, strokeRadius + aaWidth * 0.5f, minD);
                uint8_t a8 = static_cast<uint8_t>(Clamp(alpha * 255.0f + 0.5f, 0.0f, 255.0f));
                size_t off = (static_cast<size_t>(cy + py) * static_cast<size_t>(atlas.width) + static_cast<size_t>(cx + px)) * 4u;
                atlas.rgba[off + 0] = 255u;
                atlas.rgba[off + 1] = 255u;
                atlas.rgba[off + 2] = 255u;
                atlas.rgba[off + 3] = a8;
            }
        }

        GlyphInfo& g = atlas.glyphs[static_cast<size_t>(code)];
        g.u0 = static_cast<float>(cx) / static_cast<float>(atlas.width);
        g.v0 = static_cast<float>(cy) / static_cast<float>(atlas.height);
        g.u1 = static_cast<float>(cx + cellW) / static_cast<float>(atlas.width);
        g.v1 = static_cast<float>(cy + cellH) / static_cast<float>(atlas.height);
        if (code == 'I' || code == '1' || code == '.' || code == ':' || code == '|' || code == '!') {
            g.advance = 0.44f;
        } else if (code == 'M' || code == 'W') {
            g.advance = 0.72f;
        } else if (code == ' ') {
            g.advance = 0.48f;
        } else {
            g.advance = 0.60f;
        }
    }

    return atlas;
}

} // namespace bw
