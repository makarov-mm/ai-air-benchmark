#include "assets/FontAtlas.h"
#include <cstring>

namespace bw {

namespace {

struct StrokeSeg {
    float x0, y0, x1, y1;
};

// Clean aviation instrument geometric stroke definitions in normalized glyph space:
// X in [0, 1], Y in [0, 1] (0 = top cap line, 1 = baseline, >1 = descender).
int GetCharStrokes(char ch, StrokeSeg* out) {
    int n = 0;
    auto seg = [&](float x0, float y0, float x1, float y1) {
        out[n++] = {x0, y0, x1, y1};
    };

    // Map lowercase to clean small-caps style with true lowercase ascenders/x-height distinction
    bool isLower = (ch >= 'a' && ch <= 'z');
    char upper = isLower ? static_cast<char>(ch - 'a' + 'A') : ch;

    switch (upper) {
        case 'A':
            seg(0.08f, 1.0f, 0.50f, 0.0f);
            seg(0.50f, 0.0f, 0.92f, 1.0f);
            seg(0.24f, 0.64f, 0.76f, 0.64f);
            break;
        case 'B':
            seg(0.12f, 0.0f, 0.12f, 1.0f);
            seg(0.12f, 0.0f, 0.68f, 0.0f);
            seg(0.68f, 0.0f, 0.86f, 0.14f);
            seg(0.86f, 0.14f, 0.86f, 0.34f);
            seg(0.86f, 0.34f, 0.68f, 0.48f);
            seg(0.12f, 0.48f, 0.72f, 0.48f);
            seg(0.72f, 0.48f, 0.90f, 0.62f);
            seg(0.90f, 0.62f, 0.90f, 0.86f);
            seg(0.90f, 0.86f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.12f, 1.0f);
            break;
        case 'C':
            seg(0.88f, 0.18f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.30f, 0.0f);
            seg(0.30f, 0.0f, 0.12f, 0.20f);
            seg(0.12f, 0.20f, 0.12f, 0.80f);
            seg(0.12f, 0.80f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.88f, 0.82f);
            break;
        case 'D':
            seg(0.12f, 0.0f, 0.12f, 1.0f);
            seg(0.12f, 0.0f, 0.62f, 0.0f);
            seg(0.62f, 0.0f, 0.88f, 0.24f);
            seg(0.88f, 0.24f, 0.88f, 0.76f);
            seg(0.88f, 0.76f, 0.62f, 1.0f);
            seg(0.62f, 1.0f, 0.12f, 1.0f);
            break;
        case 'E':
            seg(0.14f, 0.0f, 0.14f, 1.0f);
            seg(0.14f, 0.0f, 0.86f, 0.0f);
            seg(0.14f, 0.48f, 0.74f, 0.48f);
            seg(0.14f, 1.0f, 0.88f, 1.0f);
            break;
        case 'F':
            seg(0.14f, 0.0f, 0.14f, 1.0f);
            seg(0.14f, 0.0f, 0.88f, 0.0f);
            seg(0.14f, 0.48f, 0.74f, 0.48f);
            break;
        case 'G':
            seg(0.88f, 0.18f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.30f, 0.0f);
            seg(0.30f, 0.0f, 0.12f, 0.20f);
            seg(0.12f, 0.20f, 0.12f, 0.80f);
            seg(0.12f, 0.80f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.74f, 1.0f);
            seg(0.74f, 1.0f, 0.88f, 0.82f);
            seg(0.88f, 0.82f, 0.88f, 0.54f);
            seg(0.88f, 0.54f, 0.52f, 0.54f);
            break;
        case 'H':
            seg(0.14f, 0.0f, 0.14f, 1.0f);
            seg(0.86f, 0.0f, 0.86f, 1.0f);
            seg(0.14f, 0.48f, 0.86f, 0.48f);
            break;
        case 'I':
            seg(0.26f, 0.0f, 0.74f, 0.0f);
            seg(0.50f, 0.0f, 0.50f, 1.0f);
            seg(0.26f, 1.0f, 0.74f, 1.0f);
            break;
        case 'J':
            seg(0.78f, 0.0f, 0.78f, 0.78f);
            seg(0.78f, 0.78f, 0.60f, 1.0f);
            seg(0.60f, 1.0f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.14f, 0.80f);
            break;
        case 'K':
            seg(0.14f, 0.0f, 0.14f, 1.0f);
            seg(0.86f, 0.0f, 0.14f, 0.54f);
            seg(0.32f, 0.40f, 0.88f, 1.0f);
            break;
        case 'L':
            seg(0.14f, 0.0f, 0.14f, 1.0f);
            seg(0.14f, 1.0f, 0.86f, 1.0f);
            break;
        case 'M':
            seg(0.10f, 1.0f, 0.10f, 0.0f);
            seg(0.10f, 0.0f, 0.50f, 0.62f);
            seg(0.50f, 0.62f, 0.90f, 0.0f);
            seg(0.90f, 0.0f, 0.90f, 1.0f);
            break;
        case 'N':
            seg(0.14f, 1.0f, 0.14f, 0.0f);
            seg(0.14f, 0.0f, 0.86f, 1.0f);
            seg(0.86f, 1.0f, 0.86f, 0.0f);
            break;
        case 'O':
            seg(0.30f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.88f, 0.20f);
            seg(0.88f, 0.20f, 0.88f, 0.80f);
            seg(0.88f, 0.80f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.12f, 0.80f);
            seg(0.12f, 0.80f, 0.12f, 0.20f);
            seg(0.12f, 0.20f, 0.30f, 0.0f);
            break;
        case 'P':
            seg(0.14f, 0.0f, 0.14f, 1.0f);
            seg(0.14f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.88f, 0.16f);
            seg(0.88f, 0.16f, 0.88f, 0.38f);
            seg(0.88f, 0.38f, 0.70f, 0.54f);
            seg(0.70f, 0.54f, 0.14f, 0.54f);
            break;
        case 'Q':
            seg(0.30f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.88f, 0.20f);
            seg(0.88f, 0.20f, 0.88f, 0.80f);
            seg(0.88f, 0.80f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.12f, 0.80f);
            seg(0.12f, 0.80f, 0.12f, 0.20f);
            seg(0.12f, 0.20f, 0.30f, 0.0f);
            seg(0.56f, 0.70f, 0.92f, 1.06f);
            break;
        case 'R':
            seg(0.14f, 0.0f, 0.14f, 1.0f);
            seg(0.14f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.88f, 0.16f);
            seg(0.88f, 0.16f, 0.88f, 0.36f);
            seg(0.88f, 0.36f, 0.70f, 0.52f);
            seg(0.70f, 0.52f, 0.14f, 0.52f);
            seg(0.54f, 0.52f, 0.88f, 1.0f);
            break;
        case 'S':
            seg(0.86f, 0.16f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.30f, 0.0f);
            seg(0.30f, 0.0f, 0.14f, 0.16f);
            seg(0.14f, 0.16f, 0.14f, 0.34f);
            seg(0.14f, 0.34f, 0.30f, 0.48f);
            seg(0.30f, 0.48f, 0.70f, 0.52f);
            seg(0.70f, 0.52f, 0.88f, 0.66f);
            seg(0.88f, 0.66f, 0.88f, 0.84f);
            seg(0.88f, 0.84f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.28f, 1.0f);
            seg(0.28f, 1.0f, 0.12f, 0.84f);
            break;
        case 'T':
            seg(0.08f, 0.0f, 0.92f, 0.0f);
            seg(0.50f, 0.0f, 0.50f, 1.0f);
            break;
        case 'U':
            seg(0.14f, 0.0f, 0.14f, 0.80f);
            seg(0.14f, 0.80f, 0.32f, 1.0f);
            seg(0.32f, 1.0f, 0.68f, 1.0f);
            seg(0.68f, 1.0f, 0.86f, 0.80f);
            seg(0.86f, 0.80f, 0.86f, 0.0f);
            break;
        case 'V':
            seg(0.10f, 0.0f, 0.50f, 1.0f);
            seg(0.50f, 1.0f, 0.90f, 0.0f);
            break;
        case 'W':
            seg(0.06f, 0.0f, 0.26f, 1.0f);
            seg(0.26f, 1.0f, 0.50f, 0.38f);
            seg(0.50f, 0.38f, 0.74f, 1.0f);
            seg(0.74f, 1.0f, 0.94f, 0.0f);
            break;
        case 'X':
            seg(0.12f, 0.0f, 0.88f, 1.0f);
            seg(0.88f, 0.0f, 0.12f, 1.0f);
            break;
        case 'Y':
            seg(0.10f, 0.0f, 0.50f, 0.52f);
            seg(0.90f, 0.0f, 0.50f, 0.52f);
            seg(0.50f, 0.52f, 0.50f, 1.0f);
            break;
        case 'Z':
            seg(0.12f, 0.0f, 0.88f, 0.0f);
            seg(0.88f, 0.0f, 0.12f, 1.0f);
            seg(0.12f, 1.0f, 0.88f, 1.0f);
            break;

        // Digits 0..9
        case '0':
            seg(0.30f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.86f, 0.18f);
            seg(0.86f, 0.18f, 0.86f, 0.82f);
            seg(0.86f, 0.82f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.14f, 0.82f);
            seg(0.14f, 0.82f, 0.14f, 0.18f);
            seg(0.14f, 0.18f, 0.30f, 0.0f);
            seg(0.24f, 0.78f, 0.76f, 0.22f);
            break;
        case '1':
            seg(0.28f, 0.20f, 0.52f, 0.0f);
            seg(0.52f, 0.0f, 0.52f, 1.0f);
            seg(0.24f, 1.0f, 0.80f, 1.0f);
            break;
        case '2':
            seg(0.14f, 0.20f, 0.32f, 0.0f);
            seg(0.32f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.86f, 0.16f);
            seg(0.86f, 0.16f, 0.86f, 0.38f);
            seg(0.86f, 0.38f, 0.14f, 1.0f);
            seg(0.14f, 1.0f, 0.88f, 1.0f);
            break;
        case '3':
            seg(0.16f, 0.14f, 0.32f, 0.0f);
            seg(0.32f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.86f, 0.16f);
            seg(0.86f, 0.16f, 0.86f, 0.34f);
            seg(0.86f, 0.34f, 0.68f, 0.48f);
            seg(0.38f, 0.48f, 0.68f, 0.48f);
            seg(0.68f, 0.48f, 0.88f, 0.64f);
            seg(0.88f, 0.64f, 0.88f, 0.84f);
            seg(0.88f, 0.84f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.14f, 0.86f);
            break;
        case '4':
            seg(0.72f, 1.0f, 0.72f, 0.0f);
            seg(0.72f, 0.0f, 0.12f, 0.68f);
            seg(0.12f, 0.68f, 0.90f, 0.68f);
            break;
        case '5':
            seg(0.84f, 0.0f, 0.18f, 0.0f);
            seg(0.18f, 0.0f, 0.16f, 0.46f);
            seg(0.16f, 0.46f, 0.70f, 0.44f);
            seg(0.70f, 0.44f, 0.88f, 0.60f);
            seg(0.88f, 0.60f, 0.88f, 0.84f);
            seg(0.88f, 0.84f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.28f, 1.0f);
            seg(0.28f, 1.0f, 0.14f, 0.84f);
            break;
        case '6':
            seg(0.78f, 0.12f, 0.64f, 0.0f);
            seg(0.64f, 0.0f, 0.32f, 0.0f);
            seg(0.32f, 0.0f, 0.14f, 0.24f);
            seg(0.14f, 0.24f, 0.14f, 0.82f);
            seg(0.14f, 0.82f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.86f, 0.82f);
            seg(0.86f, 0.82f, 0.86f, 0.62f);
            seg(0.86f, 0.62f, 0.70f, 0.48f);
            seg(0.70f, 0.48f, 0.14f, 0.48f);
            break;
        case '7':
            seg(0.12f, 0.0f, 0.88f, 0.0f);
            seg(0.88f, 0.0f, 0.36f, 1.0f);
            break;
        case '8':
            seg(0.30f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.84f, 0.16f);
            seg(0.84f, 0.16f, 0.84f, 0.34f);
            seg(0.84f, 0.34f, 0.70f, 0.48f);
            seg(0.70f, 0.48f, 0.30f, 0.48f);
            seg(0.30f, 0.48f, 0.16f, 0.34f);
            seg(0.16f, 0.34f, 0.16f, 0.16f);
            seg(0.16f, 0.16f, 0.30f, 0.0f);
            seg(0.70f, 0.48f, 0.88f, 0.64f);
            seg(0.88f, 0.64f, 0.88f, 0.84f);
            seg(0.88f, 0.84f, 0.70f, 1.0f);
            seg(0.70f, 1.0f, 0.30f, 1.0f);
            seg(0.30f, 1.0f, 0.12f, 0.84f);
            seg(0.12f, 0.84f, 0.12f, 0.64f);
            seg(0.12f, 0.64f, 0.30f, 0.48f);
            break;
        case '9':
            seg(0.86f, 0.52f, 0.30f, 0.52f);
            seg(0.30f, 0.52f, 0.14f, 0.38f);
            seg(0.14f, 0.38f, 0.14f, 0.18f);
            seg(0.14f, 0.18f, 0.30f, 0.0f);
            seg(0.30f, 0.0f, 0.70f, 0.0f);
            seg(0.70f, 0.0f, 0.86f, 0.18f);
            seg(0.86f, 0.18f, 0.86f, 0.80f);
            seg(0.86f, 0.80f, 0.68f, 1.0f);
            seg(0.68f, 1.0f, 0.28f, 1.0f);
            break;

        // Punctuation & symbols
        case '.':
            seg(0.46f, 0.92f, 0.54f, 1.0f);
            seg(0.54f, 0.92f, 0.46f, 1.0f);
            break;
        case ',':
            seg(0.52f, 0.88f, 0.40f, 1.14f);
            break;
        case ':':
            seg(0.46f, 0.30f, 0.54f, 0.38f);
            seg(0.46f, 0.84f, 0.54f, 0.92f);
            break;
        case ';':
            seg(0.46f, 0.30f, 0.54f, 0.38f);
            seg(0.52f, 0.84f, 0.40f, 1.12f);
            break;
        case '-':
            seg(0.18f, 0.50f, 0.82f, 0.50f);
            break;
        case '_':
            seg(0.08f, 1.04f, 0.92f, 1.04f);
            break;
        case '+':
            seg(0.18f, 0.50f, 0.82f, 0.50f);
            seg(0.50f, 0.20f, 0.50f, 0.80f);
            break;
        case '=':
            seg(0.18f, 0.36f, 0.82f, 0.36f);
            seg(0.18f, 0.64f, 0.82f, 0.64f);
            break;
        case '/':
            seg(0.18f, 1.02f, 0.82f, -0.02f);
            break;
        case '\\':
            seg(0.18f, -0.02f, 0.82f, 1.02f);
            break;
        case '(':
            seg(0.66f, -0.02f, 0.38f, 0.28f);
            seg(0.38f, 0.28f, 0.38f, 0.72f);
            seg(0.38f, 0.72f, 0.66f, 1.02f);
            break;
        case ')':
            seg(0.34f, -0.02f, 0.62f, 0.28f);
            seg(0.62f, 0.28f, 0.62f, 0.72f);
            seg(0.62f, 0.72f, 0.34f, 1.02f);
            break;
        case '[':
            seg(0.68f, 0.0f, 0.36f, 0.0f);
            seg(0.36f, 0.0f, 0.36f, 1.0f);
            seg(0.36f, 1.0f, 0.68f, 1.0f);
            break;
        case ']':
            seg(0.32f, 0.0f, 0.64f, 0.0f);
            seg(0.64f, 0.0f, 0.64f, 1.0f);
            seg(0.64f, 1.0f, 0.32f, 1.0f);
            break;
        case '<':
            seg(0.76f, 0.16f, 0.22f, 0.50f);
            seg(0.22f, 0.50f, 0.76f, 0.84f);
            break;
        case '>':
            seg(0.24f, 0.16f, 0.78f, 0.50f);
            seg(0.78f, 0.50f, 0.24f, 0.84f);
            break;
        case '!':
            seg(0.50f, 0.0f, 0.50f, 0.70f);
            seg(0.50f, 0.90f, 0.50f, 1.0f);
            break;
        case '?':
            seg(0.20f, 0.18f, 0.36f, 0.0f);
            seg(0.36f, 0.0f, 0.68f, 0.0f);
            seg(0.68f, 0.0f, 0.84f, 0.18f);
            seg(0.84f, 0.18f, 0.84f, 0.34f);
            seg(0.84f, 0.34f, 0.50f, 0.56f);
            seg(0.50f, 0.56f, 0.50f, 0.70f);
            seg(0.50f, 0.90f, 0.50f, 1.0f);
            break;
        case '%':
            seg(0.18f, 1.0f, 0.82f, 0.0f);
            seg(0.20f, 0.12f, 0.32f, 0.24f);
            seg(0.32f, 0.12f, 0.20f, 0.24f);
            seg(0.68f, 0.76f, 0.80f, 0.88f);
            seg(0.80f, 0.76f, 0.68f, 0.88f);
            break;
        case '&':
            seg(0.84f, 1.0f, 0.22f, 0.26f);
            seg(0.22f, 0.26f, 0.22f, 0.10f);
            seg(0.22f, 0.10f, 0.42f, 0.0f);
            seg(0.42f, 0.0f, 0.62f, 0.12f);
            seg(0.62f, 0.12f, 0.62f, 0.28f);
            seg(0.62f, 0.28f, 0.16f, 0.66f);
            seg(0.16f, 0.66f, 0.16f, 0.86f);
            seg(0.16f, 0.86f, 0.38f, 1.0f);
            seg(0.38f, 1.0f, 0.64f, 1.0f);
            seg(0.64f, 1.0f, 0.86f, 0.66f);
            break;
        case '*':
            seg(0.50f, 0.18f, 0.50f, 0.82f);
            seg(0.20f, 0.32f, 0.80f, 0.68f);
            seg(0.80f, 0.32f, 0.20f, 0.68f);
            break;
        case '\'':
            seg(0.50f, 0.0f, 0.44f, 0.28f);
            break;
        case '"':
            seg(0.36f, 0.0f, 0.32f, 0.28f);
            seg(0.64f, 0.0f, 0.60f, 0.28f);
            break;
        case '|':
            seg(0.50f, -0.04f, 0.50f, 1.04f);
            break;
        default:
            break;
    }

    if (isLower) {
        // Scale lowercase cleanly to 78% x-height aligned on baseline y=1.0
        for (int i = 0; i < n; ++i) {
            out[i].y0 = 0.22f + out[i].y0 * 0.78f;
            out[i].y1 = 0.22f + out[i].y1 * 0.78f;
            out[i].x0 = 0.05f + out[i].x0 * 0.90f;
            out[i].x1 = 0.05f + out[i].x1 * 0.90f;
        }
    }
    return n;
}

float DistPointToSegment(float px, float py, const StrokeSeg& s) {
    float vx = s.x1 - s.x0;
    float vy = s.y1 - s.y0;
    float wx = px - s.x0;
    float wy = py - s.y0;
    float lenSq = vx * vx + vy * vy;
    float t = lenSq > 1e-7f ? Clamp((wx * vx + wy * vy) / lenSq, 0.0f, 1.0f) : 0.0f;
    float dx = px - (s.x0 + t * vx);
    float dy = py - (s.y0 + t * vy);
    return std::sqrt(dx * dx + dy * dy);
}

} // namespace

FontAtlas::FontAtlas() {
    Generate();
}

void FontAtlas::Generate() {
    m_rgbaPixels.assign(static_cast<size_t>(kAtlasWidth * kAtlasHeight * 4), 0u);

    const int cellW = 48;
    const int cellH = 48;
    const int cols = kAtlasWidth / cellW; // 10 columns -> 95 chars fit in 10 rows (480px <= 512px)

    const float glyphW = 22.0f;
    const float glyphH = kBaseCapHeightPx; // 28.0f
    const float padX = 8.0f;
    const float padY = 8.0f;
    const float strokeRadiusPx = 1.95f;

    StrokeSeg segs[24];

    for (int ci = 0; ci < kGlyphCount; ++ci) {
        char ch = static_cast<char>(kFirstChar + ci);
        int col = ci % cols;
        int row = ci / cols;
        int originX = col * cellW;
        int originY = row * cellH;

        int numSegs = GetCharStrokes(ch, segs);
        // Scale segments into pixel cell coordinates
        for (int s = 0; s < numSegs; ++s) {
            segs[s].x0 = padX + segs[s].x0 * glyphW;
            segs[s].y0 = padY + segs[s].y0 * glyphH;
            segs[s].x1 = padX + segs[s].x1 * glyphW;
            segs[s].y1 = padY + segs[s].y1 * glyphH;
        }

        if (numSegs > 0) {
            for (int py = 0; py < cellH; ++py) {
                for (int px = 0; px < cellW; ++px) {
                    // 2x2 subpixel anti-aliased distance field evaluation
                    float cov = 0.0f;
                    for (int sy = 0; sy < 2; ++sy) {
                        for (int sx = 0; sx < 2; ++sx) {
                            float fx = static_cast<float>(px) + (static_cast<float>(sx) + 0.5f) * 0.5f;
                            float fy = static_cast<float>(py) + (static_cast<float>(sy) + 0.5f) * 0.5f;
                            float minD = 999.0f;
                            for (int s = 0; s < numSegs; ++s) {
                                float d = DistPointToSegment(fx, fy, segs[s]);
                                if (d < minD) minD = d;
                            }
                            cov += SmoothStep(strokeRadiusPx + 0.55f, strokeRadiusPx - 0.35f, minD);
                        }
                    }
                    cov *= 0.25f;
                    uint8_t a = static_cast<uint8_t>(Clamp(cov * 255.0f, 0.0f, 255.0f));
                    size_t dst = static_cast<size_t>(((originY + py) * kAtlasWidth + (originX + px)) * 4);
                    m_rgbaPixels[dst + 0] = 255u;
                    m_rgbaPixels[dst + 1] = 255u;
                    m_rgbaPixels[dst + 2] = 255u;
                    m_rgbaPixels[dst + 3] = a;
                }
            }
        }

        GlyphMetrics& gm = m_glyphs[static_cast<size_t>(ci)];
        float quadX0 = static_cast<float>(originX) + padX - 3.0f;
        float quadY0 = static_cast<float>(originY) + padY - 3.0f;
        float quadW = glyphW + 6.0f;
        float quadH = glyphH + 8.0f;

        gm.u0 = quadX0 / static_cast<float>(kAtlasWidth);
        gm.v0 = quadY0 / static_cast<float>(kAtlasHeight);
        gm.u1 = (quadX0 + quadW) / static_cast<float>(kAtlasWidth);
        gm.v1 = (quadY0 + quadH) / static_cast<float>(kAtlasHeight);
        gm.widthPx = quadW;
        gm.heightPx = quadH;

        if (ch == ' ') {
            gm.advancePx = glyphW * 0.62f;
        } else if (ch == '.' || ch == ',' || ch == ':' || ch == ';' || ch == '!' || ch == '\'' || ch == '|') {
            gm.advancePx = glyphW * 0.58f;
        } else if (ch == 'I' || ch == 'i' || ch == '1') {
            gm.advancePx = glyphW * 0.78f;
        } else if (ch == 'M' || ch == 'W') {
            gm.advancePx = glyphW * 1.16f;
        } else if (ch >= 'a' && ch <= 'z') {
            gm.advancePx = glyphW * 0.90f;
        } else {
            gm.advancePx = glyphW * 1.02f;
        }
    }
}

const GlyphMetrics& FontAtlas::GetGlyph(char c) const {
    int code = static_cast<unsigned char>(c);
    if (code < kFirstChar || code > kLastChar) {
        return m_glyphs[static_cast<size_t>('?' - kFirstChar)];
    }
    return m_glyphs[static_cast<size_t>(code - kFirstChar)];
}

float FontAtlas::MeasureTextWidth(std::string_view text, float pixelHeight) const {
    float scale = pixelHeight / kBaseCapHeightPx;
    float total = 0.0f;
    for (char c : text) {
        total += GetGlyph(c).advancePx * scale;
    }
    return total;
}

} // namespace bw
