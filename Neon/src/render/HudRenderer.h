#pragma once

#include "../core/Math.h"
#include "../core/Mission.h"
#include "../assets/FontGen.h"
#include <vector>
#include <string>
#include <cstdint>

namespace bw {

struct HudVertex {
    Vec2 posPx{0.0f, 0.0f};
    Vec2 uv{0.0f, 0.0f};
    Vec4 color{1.0f, 1.0f, 1.0f, 1.0f};
};

struct HudDrawBatch {
    uint32_t firstVertex = 0;
    uint32_t vertexCount = 0;
    bool useFontTex = false;
};

struct RenderQualitySettings {
    int shadowQuality = 2;     // 0=Low, 1=Medium, 2=High
    int cloudQuality = 2;      // 0=Low, 1=Medium, 2=High
    int reflectionQuality = 2; // 0=Low, 1=Medium, 2=High
};

struct FramePerfStats {
    float fps = 60.0f;
    float cpuFrameMs = 0.0f;
    float gpuFrameMs = -1.0f; // < 0 means unavailable
    uint32_t visibleTriangles = 0;
    uint32_t drawCalls = 0;
    const char* presentModeName = "FIFO";
};

struct HudOverlayState {
    bool cleanCaptureMode = false; // F2
    bool showControlsHelp = false; // H
    bool showDiagnostics = false;  // F3
    bool pauseMenuOpen = false;    // Esc
    int  pauseMenuSelection = 0;   // 0=Resume, 1=Restart, 2=Shadows, 3=Clouds, 4=Reflections, 5=Exit
    RenderQualitySettings quality{};
};

class HudBuilder {
public:
    void Init(const FontAtlas& atlas) { m_atlas = atlas; }

    void Build(const GameSimulation& sim, const HudOverlayState& ui,
               const FramePerfStats& perf, int screenW, int screenH);

    const std::vector<HudVertex>& Vertices() const noexcept { return m_verts; }
    const std::vector<HudDrawBatch>& Batches() const noexcept { return m_batches; }

private:
    void BeginBatch(bool font);
    void PushQuad(float x0, float y0, float x1, float y1, const Vec4& col);
    void PushRectOutline(float x, float y, float w, float h, float thick, const Vec4& col);
    void PushPanel(float x, float y, float w, float h, const Vec4& bgCol, const Vec4& borderCol);
    void PushLine(const Vec2& a, const Vec2& b, float thick, const Vec4& col);
    void PushCircle(const Vec2& c, float r, int segs, float thick, const Vec4& col);
    void PushTriangle(const Vec2& a, const Vec2& b, const Vec2& c, const Vec4& col);
    void PushText(float x, float y, float fontPx, const std::string& text, const Vec4& col, int align = 0); // 0=left, 1=center, 2=right
    float MeasureTextWidth(float fontPx, const std::string& text) const noexcept;

    bool ProjectToScreen(const Vec3& worldPos, const Mat4& vp, int w, int h, Vec2& outPx, bool& outInFront) const noexcept;

    void DrawGunsightAndTargets(const GameSimulation& sim, const HudOverlayState& ui, int W, int H);
    void DrawHeadingTape(const GameSimulation& sim, int W, int H, float scale);
    void DrawRadar(const GameSimulation& sim, float cx, float cy, float radius, float scale);
    void DrawDamageDiagram(const Aircraft& player, float x, float y, float size);
    void DrawFlightPanels(const GameSimulation& sim, const HudOverlayState& ui, int W, int H);
    void DrawWarningsAndPrompts(const GameSimulation& sim, const HudOverlayState& ui, int W, int H);
    void DrawMenusAndOverlays(const GameSimulation& sim, const HudOverlayState& ui, const FramePerfStats& perf, int W, int H);

    FontAtlas m_atlas;
    std::vector<HudVertex> m_verts;
    std::vector<HudDrawBatch> m_batches;
};

} // namespace bw
