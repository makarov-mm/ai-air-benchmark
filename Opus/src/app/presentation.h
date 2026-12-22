// Turns simulation state into complete frames: camera, effects, instruments and the scene description.
// Normal play, replays and the benchmark all use this class.
#pragma once

#include <vector>

#include "app/camera.h"
#include "app/effects.h"
#include "render/scene.h"
#include "sim/simulation.h"
#include "ui/hud.h"

namespace bw {

/// What the viewer wants to see. None of it influences the simulation.
struct ViewState {
    bool cowling{}, rear{};
    bool controls{}, clean{}, diagnostics{};
    bool hud{true};
    bool replay{};
    bool paused{};
    int menuSelection{};
    int bestScore{};
    bool newBest{};
    Diagnostics measurements;
};

class Presentation {
public:
    Presentation(const World& world, const Font& font) : world_(world), hud_(font) { Reset(); }

    /// Clears effects, camera, contact memory and all temporal image history.
    void Reset();
    /// Discards the image history without touching effects, for example after frames that were not drawn.
    void Interrupt() { interrupted_ = true; }
    /// Moves existing effects forward by the presentation time of the coming frame.
    void Advance(double dt) { effects_.Advance(world_, dt); }
    /// Takes the events of the tick that was just simulated. `age` is the time between the tick and the displayed moment.
    void Observe(Simulation& simulation, double age);
    /// Processes one tick without drawing it, so that smoke trails exist when a staged scene is cut in.
    void Trace(Simulation& simulation, double dt);
    /// Builds the frame between the previous and the current tick.
    void Compose(const Simulation& simulation, const ViewState& view, double alpha, double dt, double clock, uint32_t width, uint32_t height);

    const SceneView& Scene() const { return scene_; }
    const Canvas* Overlay() const { return overlay_; }
    const Effects& ActiveEffects() const { return effects_; }

private:
    const World& world_;
    Effects effects_;
    FlightCamera camera_;
    Hud hud_;
    SceneView scene_;
    std::vector<SimEvent> events_;
    const Canvas* overlay_{};
    bool fresh_{true}, interrupted_{};
};

}  // namespace bw
