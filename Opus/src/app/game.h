// Interactive play: input, fixed-step simulation, menus, recording and replay.
#pragma once

#include <array>
#include <filesystem>
#include <functional>

#include "app/options.h"
#include "app/presentation.h"
#include "app/window.h"
#include "sim/best_score.h"
#include "sim/frame_clock.h"

namespace bw {

/// Removes scheduling noise from measured frame times while the display synchronizes presentation.
class FramePacer {
public:
    /// `period` is the refresh interval in seconds or zero when presentation is not synchronized.
    double Filter(double measured, double period);

private:
    double debt_{};
};

class Game {
public:
    Game(Window& window, Renderer& renderer, const World& world, const Font& font, const Options& options, const std::filesystem::path& records,
         const std::filesystem::path& output);
    /// Runs until the player exits. The optional observer is called once per loop. Returns the process exit code.
    int Run(const std::function<void()>& observer = {});

    /// Snapshot for the window check
    struct Status {
        uint32_t tick{};
        MissionPhase phase{};
        double missionTime{}, throttle{};
        bool paused{};
        ViewState view;
    };
    Status State() const;
    void RequestExit() { exit_ = true; }

private:
    void HandleInput();
    void HandleMenu(Scan key);
    void SetPaused(bool paused);
    void Restart();
    void Queue(Key key);
    PilotKeys NextKeys();
    /// Simulates the given time and returns the number of steps. `dt` receives the change of the displayed moment.
    int Simulate(double seconds, double& dt);
    void AfterTick();
    void ShowFrame(double dt, bool visible);
    void FinishSnapshots();
    void SaveRecording();
    void Measure(double frameTime);

    Window& window_;
    Renderer& renderer_;
    const Options& options_;
    std::filesystem::path records_, output_;
    Simulation simulation_;
    Presentation presentation_;
    ViewState view_;
    BestScore best_;
    FramePacer pacer_;

    // Simulation clock
    FrameClock frameClock_;
    double clock_{};                            ///< Real time for blinking display elements
    std::array<int, 16> pending_{};             ///< One-shot commands waiting for the next tick, by bit
    bool paused_{}, exit_{};
    bool submitted_{};

    // Recording and replay
    bool recording_{}, replaying_{};
    InputRecording input_;
    std::filesystem::path recordingPath_;
    int flight_{};                              ///< Number of the flight since program start

    // Snapshots
    size_t nextSnapshot_{};
    int snapshotPending_{-1};

    // Diagnostics averaged over a short window
    double windowTime_{}, windowCpu_{};
    int windowFrames_{};
};

}  // namespace bw
