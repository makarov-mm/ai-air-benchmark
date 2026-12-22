#pragma once

#include <vector>
#include <string>
#include <string_view>
#include <cstdint>
#include "core/Math.h"
#include "core/GameSim.h"
#include "assets/FontAtlas.h"

namespace bw {

struct UiVertex {
    Vec2 posPx{};
    Vec2 uv{};       // uv.x = -1.0f for solid untextured UI shapes, >= 0 for FontAtlas glyph UVs
    Vec4 color{};
};

struct RenderDiagnostics {
    float fps = 0.0f;
    float cpuFrameMs = 0.0f;
    float gpuFrameMs = -1.0f; // < 0 if unavailable
    bool gpuTimeAvailable = false;
    uint32_t visibleTriangles = 0;
    uint32_t drawCalls = 0;
    int qualityPreset = 2;    // 0=Low, 1=Medium, 2=High
};

class HudRenderer {
public:
    HudRenderer() = default;

    void BuildHudVertices(
        const GameSim& sim,
        const FontAtlas& font,
        uint32_t screenWidth,
        uint32_t screenHeight,
        bool cleanCaptureModeF2,
        bool showControlsHelpH,
        bool showDiagnosticsF3,
        bool isBenchmarkMode,
        float benchmarkTimeSec,
        const RenderDiagnostics& diag,
        std::vector<UiVertex>& outVertices);

private:
    // 2D drawing primitives
    void AddQuad(std::vector<UiVertex>& v, float x0, float y0, float x1, float y1, const Vec4& col);
    void AddPanel(std::vector<UiVertex>& v, float x, float y, float w, float h, const Vec4& bgCol, const Vec4& borderCol);
    void AddLine(std::vector<UiVertex>& v, Vec2 a, Vec2 b, float thickness, const Vec4& col);
    void AddCircleOutline(std::vector<UiVertex>& v, Vec2 center, float radius, int segs, float thickness, const Vec4& col);
    void AddTriangle(std::vector<UiVertex>& v, Vec2 a, Vec2 b, Vec2 c, const Vec4& col);
    void AddText(std::vector<UiVertex>& v, const FontAtlas& font, float x, float y, float capHeightPx, std::string_view text, const Vec4& col);
    void AddTextCentered(std::vector<UiVertex>& v, const FontAtlas& font, float centerX, float y, float capHeightPx, std::string_view text, const Vec4& col);
    void AddTextRight(std::vector<UiVertex>& v, const FontAtlas& font, float rightX, float y, float capHeightPx, std::string_view text, const Vec4& col);
};

} // namespace bw
