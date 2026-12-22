// Flight instruments, tactical displays, warnings, menus and the results screen.
#pragma once

#include <array>
#include <string>
#include <vector>

#include "render/scene.h"
#include "sim/simulation.h"
#include "ui/canvas.h"

namespace bw {

/// Measurements for the diagnostic overlay. Negative values are shown as unavailable.
struct Diagnostics {
    double framesPerSecond{-1.0};
    double cpuMilliseconds{-1.0}, gpuMilliseconds{-1.0};
    int physicsSteps{};
    uint64_t droppedSteps{};
    size_t particles{};
    uint64_t triangles{};
    uint32_t drawCalls{};
    std::string device, presentMode;
};

struct HudInput {
    const Simulation* simulation{};
    const CameraState* camera{};
    double alpha{};
    double clock{};                 ///< Real time in seconds for blinking elements
    double fadeOut{1.0};
    bool paused{};
    bool cowling{}, rear{};
    bool controls{};                ///< Expanded controls reference
    bool clean{};                   ///< Reduced display for captures
    bool diagnostics{};
    bool replay{};
    int menuSelection{};
    int bestScore{};
    bool newBest{};
    const Diagnostics* measurements{};
};

class Hud {
public:
    static constexpr double kRadarRange = 6000.0;
    static constexpr double kLeadRange = 1000.0;
    static constexpr int kMenuItems = 3;

    explicit Hud(const Font& font) : canvas_(font) {}
    void Reset();
    /// Updates contact memory and hit cues once per frame.
    void Update(const Simulation& simulation, const std::vector<SimEvent>& events, double dt);
    const Canvas& Build(const HudInput& input, uint32_t width, uint32_t height);

private:
    struct Contact {
        bool known{}, visible{};
        Vec3d position;             ///< Last observed position
        double age{};               ///< Seconds since the last observation
    };
    struct Projection {
        Vec3d origin;
        Vec3 right, up, forward;
        float tanX{}, tanY{};
        float width{}, height{};
        /// Screen position in pixels. Returns false behind the camera.
        bool Project(const Vec3d& world, Vec2& out) const;
    };

    float U(float v) const { return v * unit_; }
    float T(float v) const { return std::max(v * unit_, 8.6f); }
    void Label(float x, float y, std::string_view text, Align align = Align::Left);
    void Box(float x, float y, float w, float h);
    /// Centered text on a dark plate, readable in front of sunlit clouds.
    void Tag(float x, float y, std::string_view text, Ink ink);

    void DrawObjective(const HudInput& in);
    void DrawLandingGuide(const HudInput& in, float x, float y, float w);
    void DrawStatus(const HudInput& in);
    void DrawHeadingTape(const HudInput& in);
    void DrawFlightPanel(const HudInput& in);
    void DrawWeaponPanel(const HudInput& in);
    void DrawDamageDiagram(const Aircraft& aircraft, float x, float y, float size);
    void DrawRadar(const HudInput& in);
    void DrawCleanInstruments(const HudInput& in);
    void DrawMessages(const HudInput& in);
    void DrawWorldMarkers(const HudInput& in);
    void DrawGunsight(const HudInput& in);
    void DrawEdgeArrow(Vec2 direction, Ink ink, float size, std::string_view text);
    void DrawReady(const HudInput& in);
    void DrawControls(const HudInput& in);
    void DrawPause(const HudInput& in);
    void DrawResults(const HudInput& in);
    void DrawDiagnostics(const HudInput& in);
    std::string_view Warning(const HudInput& in, bool& urgent) const;

    Canvas canvas_;
    Projection view_;
    std::array<Contact, kAircraftCount> contacts_{};
    float unit_{1.0f};
    bool portrait_{};
    double observeTimer_{};
    double hitMarker_{};
    struct Cue { Vec3d from; double age{}; };
    std::vector<Cue> cues_;
};

}  // namespace bw
