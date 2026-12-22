// BREAKWATER - application: window, main loop with a fixed physics step, input, pause menu, replay and the
// benchmark, capture and self-test modes.
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "game/bench.h"
#include "game/camera.h"
#include "game/hud.h"
#include "platform/platform.h"
#include "render/renderer.h"
#include "sim/pilot_bot.h"
#include "sim/sim.h"
#include "sim/stepper.h"

namespace bw {

struct AppOptions {
    int width = 1280, height = 720;
    int quality = 2;
    int shadowQuality = -1, cloudQuality = -1, reflectionQuality = -1; // -1 = follow the preset
    bool vsync = true;
    bool validation = false;
    bool benchmark = false;
    bool captures = false;
    bool capturesFast = false;       // development aid: render only the frames around each capture time
    bool selfTest = false;
    bool testPilot = false;          // the automated test pilot presses the keys (verification only)
    bool invulnerable = false;       // test fixture for the test pilot: the player takes no damage
    bool fixedStep = false;          // exactly two physics ticks per rendered frame, independent of real time
    bool skipRender = false;         // development aid for slow software renderers: draw only near capture times
    std::string recordPath, replayPath;
    std::vector<float> captureAt;    // mission clock times at which a frame is saved
    float exitAfter = -1.0f;         // leave after this many mission seconds (or shortly after the mission ended)
    CameraMode startCamera = CameraMode::Chase;
    bool startClean = false;
    bool captureEvents = false;      // verification: save frames at notable moments of the mission and of the interface
};

// A step of the capture script used by --capture-events: an optional key action and an optional frame to save.
struct ScriptedStep {
    float due = 0.0f;                // script time in seconds
    std::string label;               // frame label; empty = no frame is saved
    KeyCode key = Key_Unknown;       // key action delivered through the normal key handler; Key_Unknown = none
    bool keyDown = true;
};

class App {
public:
    // 'args' are the command line arguments in UTF-8; the first entry is the program name.
    int run(const std::vector<std::string>& args);

private:
    bool parseArgs(const std::vector<std::string>& args);
    bool init();
    void shutdown();
    void handleEvents();
    void onKey(KeyCode key, bool down, bool repeat);
    void onFocusLost();
    void activatePauseEntry();
    void setPaused(bool paused, bool byFocus);
    PlayerInput nextInput();
    void stepSimulation(float frameDt);
    void afterTick();
    bool renderFrame(float frameDt, const std::string& capturePath, const char* banner, float bannerValue);
    void applyResize();
    int runGame();
    int runBenchmark();
    int runSelfTest();
    bool saveRecording();
    bool loadReplay();
    void updateCaptureScript(float frameDt, std::string& capturePath);
    void scheduleStep(float delay, const char* label, KeyCode key = Key_Unknown, bool keyDown = true);
    uint64_t sessionDigest() const;

    AppOptions m_opt;
    std::string m_dir;
    Gpu m_gpu;
    World m_world;
    Sim m_sim;
    Renderer m_renderer;
    GameCamera m_camera;
    PilotBot m_bot;
    BenchDirector m_director;
    UiDraw m_ui;
    std::vector<PlatformEvent> m_events;

    bool m_running = true;
    bool m_paused = false, m_pausedByFocus = false;
    int m_pauseIndex = 0;
    bool m_minimized = false, m_resizePending = false;
    bool m_showHelp = false, m_showDiag = false, m_clean = false, m_rear = false;
    bool m_cutPending = true, m_envRefresh = true;
    uint32_t m_held = 0, m_edges = 0;
    FixedStepper m_stepper;
    float m_alpha = 1.0f;
    int m_physSteps = 0;
    uint64_t m_inputTick = 0;
    float m_uiTime = 0.0f;
    float m_fps = 0.0f, m_cpuMs = 0.0f, m_simMs = 0.0f;
    uint64_t m_frameCount = 0;
    // Input recording and replay: (tick, bits) whenever the bits change.
    std::vector<std::pair<uint64_t, uint32_t>> m_record, m_replay;
    size_t m_replayIndex = 0;
    uint32_t m_replayBits = 0, m_lastRecorded = 0xFFFFFFFFu;
    size_t m_captureIndex = 0;
    float m_overTime = 0.0f;
    bool m_noFocusPause = false;
    // Capture script (--capture-events).
    std::vector<ScriptedStep> m_script;
    float m_scriptTime = 0.0f;
    uint32_t m_scriptFlags = 0;
    int m_scriptKills = 0, m_captureSequence = 0;
    float m_scriptHitMarker = -100.0f;
};

} // namespace bw
