// BREAKWATER - head-up display, menus, result screens and diagnostics. Everything is drawn through the
// renderer's 2D pass with the game's own font.
#pragma once

#include "render/renderer.h"
#include "render/ui.h"
#include "sim/sim.h"

namespace bw {

struct HudInfo {
    float width = 1280.0f, height = 720.0f;
    Mat4 viewProj;                 // camera relative world -> clip
    Vec3 camPos, camRight, camUp, camForward;
    float alpha = 1.0f;
    bool forwardView = true;       // false in the rear view (no gunsight)
    bool cleanMode = false;        // F2: only the gunsight, speed, altitude, ammunition and urgent warnings
    bool showHelp = false;         // H: controls reference
    bool showDiagnostics = false;  // F3
    bool paused = false;
    bool pausedByFocus = false;
    int pauseIndex = 0;
    int quality = 2;
    bool resultsVisible = false;
    const char* banner = nullptr;  // "BENCHMARK", "TEST PILOT", "REPLAY" ...
    float bannerValue = -1.0f;     // seconds shown next to the banner when >= 0
    float uiTime = 0.0f;
    // Diagnostics.
    float fps = 0.0f, cpuFrameMs = 0.0f, simMs = 0.0f;
    int physicsSteps = 0;
    uint64_t droppedSteps = 0;
    RenderStats stats;
    bool gpuTimingAvailable = false;
    const char* presentMode = "";
    const char* deviceName = "";
    bool recording = false;
};

constexpr int kPauseEntries = 4; // RESUME, RESTART MISSION, GRAPHICS QUALITY, EXIT

void hudDraw(UiDraw& ui, const Sim& sim, const HudInfo& info);

} // namespace bw
