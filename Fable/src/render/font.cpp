// BREAKWATER - original stroke font data and distance field generation.
#include "render/font.h"

#include <cmath>
#include <cstring>

#include "core/math.h"
#include "core/util.h"

namespace bw {
namespace {

// Each glyph: strokes separated by spaces, each stroke a list of points written as two digits "xy".
const char* const kGlyphs[kFontGlyphCount] = {
    /*   */ "",
    /* ! */ "2824 2222",
    /* " */ "1816 3836",
    /* # */ "1812 3832 0646 0444",
    /* $ */ "473818070615354443321203 2921",
    /* % */ "0248 0718271607 2334433223",
    /* & */ "42161728373603122244",
    /* ' */ "2826",
    /* ( */ "28171322",
    /* ) */ "18272312",
    /* * */ "2327 0446 0644",
    /* + */ "0545 2327",
    /* , */ "1201",
    /* - */ "0545",
    /* . */ "1222231312 1223",
    /* / */ "0248",
    /* 0 */ "123243473818070312 1337",
    /* 1 */ "072822 0242",
    /* 2 */ "07183847450242",
    /* 3 */ "0718384746354443321203 3515",
    /* 4 */ "3832 380444",
    /* 5 */ "480805354443321203",
    /* 6 */ "38180703123243443505",
    /* 7 */ "084822",
    /* 8 */ "183847463515060718 1504031232434435",
    /* 9 */ "12324347381807061545",
    /* : */ "1313 1616",
    /* ; */ "1616 1201",
    /* < */ "370533",
    /* > */ "073503",
    /* = */ "0646 0444",
    /* ? */ "0718384746352524 2222",
    /* @ */ "4232120307183847443424253545",
    /* A */ "0206284642 0444",
    /* B */ "02083847463505 3544433202",
    /* C */ "4738180703123243",
    /* D */ "02083847433202",
    /* E */ "48080242 0535",
    /* F */ "480802 0535",
    /* G */ "47381807031232434525",
    /* H */ "0802 4842 0545",
    /* I */ "1838 2822 1232",
    /* J */ "1848 3833221203",
    /* K */ "0802 480542",
    /* L */ "080242",
    /* M */ "0208254842",
    /* N */ "02084248",
    /* O */ "123243473818070312",
    /* P */ "02083847463505",
    /* Q */ "123243473818070312 2442",
    /* R */ "02083847463505 2542",
    /* S */ "473818070615354443321203",
    /* T */ "0848 2822",
    /* U */ "080312324348",
    /* V */ "082248",
    /* W */ "0812253248",
    /* X */ "0842 4802",
    /* Y */ "082548 2522",
    /* Z */ "08480242",
    /* [ */ "38181232",
    /* \ */ "0842",
    /* ] */ "18383212",
    /* ^ */ "062846",
    /* _ */ "0242",
    /* ` */ "1827",
    /* a */ "3632 3526160503122233",
    /* b */ "0802 0312223335261605",
    /* c */ "3526160503122233",
    /* d */ "3832 3322120305162635",
    /* e */ "04343526160503122232",
    /* f */ "38281712 0626",
    /* g */ "3322120305162635 3631201001",
    /* h */ "0802 0516263532",
    /* i */ "1612 1818",
    /* j */ "26211000 2828",
    /* k */ "0802 360432",
    /* l */ "181322",
    /* m */ "0206 05162522 25364542",
    /* n */ "0206 0516263532",
    /* o */ "122233352616050312",
    /* p */ "0600 0516263533221203",
    /* q */ "3630 3526160503122233",
    /* r */ "0206 05162636",
    /* s */ "35261605142433221203",
    /* t */ "18132232 0626",
    /* u */ "0603122233 3632",
    /* v */ "062246",
    /* w */ "0612243246",
    /* x */ "0632 3602",
    /* y */ "0603122233 36312010",
    /* z */ "06360232",
    /* { */ "38272615242332",
    /* | */ "2822",
    /* } */ "18272635242312",
    /* ~ */ "0516253445",
    /* em dash */ "0565",
    /* degree */ "1728372617",
};

struct GlyphGeometry {
    struct Segment { float ax, ay, bx, by; };
    std::vector<Segment> segments;
    float advance = 3.0f;
};

GlyphGeometry g_glyphs[kFontGlyphCount];
bool g_parsed = false;

void parseGlyphs() {
    if (g_parsed) return;
    g_parsed = true;
    for (int g = 0; g < kFontGlyphCount; ++g) {
        const char* s = kGlyphs[g];
        float maxX = 0.0f;
        bool any = false;
        while (*s) {
            while (*s == ' ') ++s;
            float px = 0.0f, py = 0.0f;
            int count = 0;
            while (*s && *s != ' ' && s[1]) {
                float x = static_cast<float>(s[0] - '0');
                float y = static_cast<float>(s[1] - '0');
                s += 2;
                if (count > 0) g_glyphs[g].segments.push_back({px, py, x, y});
                px = x; py = y;
                ++count;
                maxX = maxf(maxX, x);
                any = true;
            }
            if (count == 1) g_glyphs[g].segments.push_back({px, py, px, py});
        }
        g_glyphs[g].advance = any ? maxX + 1.75f : 2.6f;
    }
}

} // namespace

int fontNextGlyph(const char*& text) {
    unsigned char c = static_cast<unsigned char>(*text);
    if (c == 0) return -1;
    if (c < 0x80) {
        ++text;
        if (c < 32 || c > 126) return '?' - 32;
        return c - 32;
    }
    // UTF-8 sequences used by the game: em dash (E2 80 94) and the degree sign (C2 B0).
    if (c == 0xE2 && static_cast<unsigned char>(text[1]) == 0x80 && static_cast<unsigned char>(text[2]) == 0x94) {
        text += 3;
        return kFontGlyphEmDash;
    }
    if (c == 0xC2 && static_cast<unsigned char>(text[1]) == 0xB0) {
        text += 2;
        return kFontGlyphDegree;
    }
    ++text;
    while ((static_cast<unsigned char>(*text) & 0xC0) == 0x80) ++text;
    return '?' - 32;
}

float fontAdvance(int glyph) {
    parseGlyphs();
    if (glyph < 0 || glyph >= kFontGlyphCount) return 0.0f;
    return g_glyphs[glyph].advance;
}

float fontTextWidth(const char* text) {
    float w = 0.0f;
    const char* p = text;
    for (;;) {
        int g = fontNextGlyph(p);
        if (g < 0) break;
        w += fontAdvance(g);
    }
    return w > 0.0f ? w - 0.75f : 0.0f; // without the trailing gap
}

float fontDistance(int glyph, float x, float y) {
    parseGlyphs();
    if (glyph < 0 || glyph >= kFontGlyphCount) return 1e9f;
    float best = 1e9f;
    for (const GlyphGeometry::Segment& s : g_glyphs[glyph].segments) {
        float dx = s.bx - s.ax, dy = s.by - s.ay;
        float len2 = dx * dx + dy * dy;
        float t = len2 > 0.0f ? clampf(((x - s.ax) * dx + (y - s.ay) * dy) / len2, 0.0f, 1.0f) : 0.0f;
        float ex = x - (s.ax + dx * t), ey = y - (s.ay + dy * t);
        best = minf(best, ex * ex + ey * ey);
    }
    return std::sqrt(best);
}

void fontAtlasRect(int glyph, float x0, float yTop, float x1, float yBottom, float uv[4]) {
    int col = glyph % 16, row = glyph / 16;
    float cx = static_cast<float>(col * kFontCellW), cy = static_cast<float>(row * kFontCellH);
    uv[0] = (cx + (x0 - kFontCellOriginX) * kFontPixelsPerUnit) / static_cast<float>(kFontAtlasW);
    uv[1] = (cy + (kFontCellTopY - yTop) * kFontPixelsPerUnit) / static_cast<float>(kFontAtlasH);
    uv[2] = (cx + (x1 - kFontCellOriginX) * kFontPixelsPerUnit) / static_cast<float>(kFontAtlasW);
    uv[3] = (cy + (kFontCellTopY - yBottom) * kFontPixelsPerUnit) / static_cast<float>(kFontAtlasH);
}

void fontBuildAtlas(std::vector<uint8_t>& pixels) {
    parseGlyphs();
    pixels.assign(static_cast<size_t>(kFontAtlasW) * kFontAtlasH, 0);
    for (int g = 0; g < kFontGlyphCount; ++g) {
        int col = g % 16, row = g / 16;
        for (int py = 0; py < kFontCellH; ++py) {
            for (int px = 0; px < kFontCellW; ++px) {
                float x = kFontCellOriginX + (static_cast<float>(px) + 0.5f) / kFontPixelsPerUnit;
                float y = kFontCellTopY - (static_cast<float>(py) + 0.5f) / kFontPixelsPerUnit;
                float d = fontDistance(g, x, y);
                float v = 0.5f + (kFontStrokeHalfWidth - d) / (2.0f * kFontDistanceRange);
                pixels[static_cast<size_t>(row * kFontCellH + py) * kFontAtlasW + static_cast<size_t>(col * kFontCellW + px)] =
                    static_cast<uint8_t>(clampf(v, 0.0f, 1.0f) * 255.0f + 0.5f);
            }
        }
    }
}

} // namespace bw
