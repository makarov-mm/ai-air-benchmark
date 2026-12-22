// BREAKWATER - application implementation.
#include "game/app.h"

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/util.h"

namespace bw {

namespace {

const float kCaptureTimes[10] = {2.0f, 9.0f, 16.0f, 25.0f, 34.0f, 41.0f, 46.0f, 51.0f, 55.0f, 59.0f};

void printUsage() {
    std::printf(
        "BREAKWATER - Harbor Patrol\n"
        "Usage: run.bat [options]\n"
        "  --width N --height N     client size of the window in pixels (default 1280 x 720)\n"
        "  --quality low|medium|high  graphics quality preset: shadows, clouds and reflections (default high)\n"
        "  --shadows low|medium|high, --clouds low|medium|high, --reflections low|medium|high\n"
        "                           set one of the three individually; gameplay and physics do not change\n"
        "  --no-vsync               present without waiting for the display refresh\n"
        "  --benchmark              run the standardized 60-second graphics benchmark\n"
        "  --captures               run the benchmark scene with a fixed time step and save ten frames\n"
        "  --record-input FILE      save the player's control changes by physics tick\n"
        "  --replay-input FILE      feed recorded controls back through the normal simulation\n"
        "  --selftest               automated check of pause, resize, minimize, restore, restart and exit\n"
        "  --validation             enable the Vulkan validation layers when they are installed\n"
        "Verification switches (not used in normal play):\n"
        "  --test-pilot             an automated pilot presses the keys through the normal input path\n"
        "  --invulnerable           test fixture for --test-pilot: the player's aircraft takes no damage\n"
        "  --fixed-step             two physics ticks per rendered frame regardless of real time\n"
        "  --capture-at T1,T2,...   save a frame at the given mission times (seconds)\n"
        "  --capture-events         save frames at notable moments (runway, liftoff, gunfire, kills, landing,\n"
        "                           both cameras, rear view, clean mode, diagnostics, help, pause menu)\n"
        "  --exit-after T           leave after T mission seconds\n"
        "  --cowling, --clean       start in the cowling view / with the clean screen mode\n");
}

} // namespace

bool App::parseArgs(const std::vector<std::string>& args) {
    const int argc = static_cast<int>(args.size());
    for (int i = 1; i < argc; ++i) {
        const std::string& a = args[static_cast<size_t>(i)];
        auto value = [&](const char* name) -> const char* {
            if (i + 1 >= argc) {
                logError("Option %s needs a value.", name);
                return nullptr;
            }
            return args[static_cast<size_t>(++i)].c_str();
        };
        if (a == "--width") { const char* v = value("--width"); if (!v) return false; m_opt.width = std::atoi(v); }
        else if (a == "--height") { const char* v = value("--height"); if (!v) return false; m_opt.height = std::atoi(v); }
        else if (a == "--quality") {
            const char* v = value("--quality");
            if (!v) return false;
            std::string q = v;
            m_opt.quality = q == "low" ? 0 : (q == "medium" ? 1 : 2);
        }
        else if (a == "--shadows" || a == "--clouds" || a == "--reflections") {
            const char* v = value(a.c_str());
            if (!v) return false;
            std::string q = v;
            int level = q == "low" ? 0 : (q == "medium" ? 1 : 2);
            (a == "--shadows" ? m_opt.shadowQuality : (a == "--clouds" ? m_opt.cloudQuality : m_opt.reflectionQuality)) = level;
        }
        else if (a == "--no-vsync") m_opt.vsync = false;
        else if (a == "--validation") m_opt.validation = true;
        else if (a == "--benchmark") m_opt.benchmark = true;
        else if (a == "--captures") m_opt.captures = true;
        else if (a == "--captures-fast") { m_opt.captures = true; m_opt.capturesFast = true; }
        else if (a == "--selftest") m_opt.selfTest = true;
        else if (a == "--test-pilot") m_opt.testPilot = true;
        else if (a == "--invulnerable") m_opt.invulnerable = true;
        else if (a == "--fixed-step") m_opt.fixedStep = true;
        else if (a == "--skip-render") m_opt.skipRender = true;
        else if (a == "--cowling") m_opt.startCamera = CameraMode::Cowling;
        else if (a == "--clean") m_opt.startClean = true;
        else if (a == "--capture-events") m_opt.captureEvents = true;
        else if (a == "--record-input") { const char* v = value("--record-input"); if (!v) return false; m_opt.recordPath = v; }
        else if (a == "--replay-input") { const char* v = value("--replay-input"); if (!v) return false; m_opt.replayPath = v; }
        else if (a == "--exit-after") { const char* v = value("--exit-after"); if (!v) return false; m_opt.exitAfter = static_cast<float>(std::atof(v)); }
        else if (a == "--capture-at") {
            const char* v = value("--capture-at");
            if (!v) return false;
            const char* p = v;
            while (*p) {
                char* end = nullptr;
                double t = std::strtod(p, &end);
                if (end == p) break;
                m_opt.captureAt.push_back(static_cast<float>(t));
                p = *end == ',' ? end + 1 : end;
            }
            std::sort(m_opt.captureAt.begin(), m_opt.captureAt.end());
        }
        else if (a == "--help" || a == "-h" || a == "/?") { printUsage(); return false; }
        else {
            logError("Unknown option: %s", a.c_str());
            printUsage();
            return false;
        }
    }
    m_opt.width = clampi(m_opt.width, 320, 7680);
    m_opt.height = clampi(m_opt.height, 240, 4320);
    return true;
}

bool App::init() {
    m_dir = platformExecutableDir();
    logOpenFile(m_dir + "breakwater.log");
    logInfo("BREAKWATER starting. %s", platformSystemSummary().c_str());
    logInfo("Built with %s, Vulkan headers %d.%d.%d.", buildInfoText().c_str(), static_cast<int>(VK_API_VERSION_MAJOR(VK_HEADER_VERSION_COMPLETE)),
            static_cast<int>(VK_API_VERSION_MINOR(VK_HEADER_VERSION_COMPLETE)), static_cast<int>(VK_API_VERSION_PATCH(VK_HEADER_VERSION_COMPLETE)));
    WindowDesc wd;
    wd.title = "BREAKWATER";
    wd.clientWidth = m_opt.width;
    wd.clientHeight = m_opt.height;
    if (!platformCreateWindow(wd)) return false;
#ifdef _DEBUG
    bool validation = true;
#else
    bool validation = m_opt.validation;
#endif
    if (!m_gpu.init(platformModuleHandle(), platformWindowHandle(), validation)) {
        logError("Vulkan could not be initialized. A graphics driver with Vulkan 1.3 support is required.");
        return false;
    }
    logInfo("Graphics device: %s, Vulkan %s, driver %s, validation %s.", m_gpu.deviceName.c_str(), m_gpu.apiVersionText.c_str(), m_gpu.driverVersionText.c_str(),
            m_gpu.validationEnabled ? "on" : (m_gpu.validationMessenger ? "messages collected from the loader environment" : "off"));
    m_world.generate();
    logInfo("World generated in %.2f s (seed %u).", static_cast<double>(m_world.generationSeconds()), kWorldSeed);
    m_sim.init(&m_world);
    m_sim.bestScorePath = m_dir + "best_score.txt";
    m_sim.mission.bestScore = loadBestScore(m_sim.bestScorePath);
    m_sim.resetMission();
    m_sim.testInvulnerable = m_opt.invulnerable;
    RenderOptions ro;
    ro.quality = m_opt.quality;
    ro.shadowQuality = m_opt.shadowQuality;
    ro.cloudQuality = m_opt.cloudQuality;
    ro.reflectionQuality = m_opt.reflectionQuality;
    ro.vsync = m_opt.vsync && !m_opt.benchmark && !m_opt.captures;
    int cw = 0, ch = 0;
    platformClientSize(cw, ch);
    if (cw <= 0 || ch <= 0) { cw = m_opt.width; ch = m_opt.height; }
    if (!m_renderer.init(&m_gpu, &m_world, m_dir, ro, static_cast<uint32_t>(cw), static_cast<uint32_t>(ch))) return false;
    m_camera.mode = m_opt.startCamera;
    m_camera.reset(m_sim);
    m_clean = m_opt.startClean;
    return true;
}

void App::shutdown() {
    m_renderer.shutdown();
    m_gpu.shutdown();
    platformDestroyWindow();
    logInfo("BREAKWATER closed.");
    logCloseFile();
}

// ---------------------------------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------------------------------
void App::setPaused(bool paused, bool byFocus) {
    if (paused == m_paused) return;
    m_paused = paused;
    m_pausedByFocus = paused && byFocus;
    m_pauseIndex = 0;
    // Keys held across the pause would otherwise stay pressed.
    m_held = 0;
    m_edges = 0;
    m_rear = false;
}

void App::activatePauseEntry() {
    switch (m_pauseIndex) {
        case 0: setPaused(false, false); break;
        case 1:
            setPaused(false, false);
            m_edges |= InRestart;
            break;
        case 2: {
            int q = (m_renderer.quality() + 2) % 3; // HIGH -> MEDIUM -> LOW -> HIGH
            m_renderer.setQuality(q);
            m_cutPending = true;
            break;
        }
        default: m_running = false; break;
    }
}

void App::onKey(KeyCode key, bool down, bool repeat) {
    if (m_opt.benchmark || m_opt.captures) {
        if (key == Key_Escape && down) m_running = false;
        if (key == Key_F3 && down && !repeat) m_showDiag = !m_showDiag;
        return;
    }
    if (key == Key_Escape) {
        if (down && !repeat) setPaused(!m_paused, false);
        return;
    }
    if (key == Key_F3) { if (down && !repeat) m_showDiag = !m_showDiag; return; }
    if (m_paused) {
        if (!down) return;
        if (key == Key_Up) m_pauseIndex = (m_pauseIndex + kPauseEntries - 1) % kPauseEntries;
        else if (key == Key_Down) m_pauseIndex = (m_pauseIndex + 1) % kPauseEntries;
        else if (key == Key_Enter && !repeat) activatePauseEntry();
        else if ((key == Key_Left || key == Key_Right) && m_pauseIndex == 2 && !repeat) activatePauseEntry();
        return;
    }
    auto hold = [&](uint32_t bit) { if (down) m_held |= bit; else m_held &= ~bit; };
    auto edge = [&](uint32_t bit) { if (down && !repeat) m_edges |= bit; };
    switch (key) {
        case Key_W: hold(InThrottleUp); break;
        case Key_S: hold(InThrottleDown); break;
        case Key_Up: hold(InPitchDown); break;
        case Key_Down: hold(InPitchUp); break;
        case Key_A: hold(InRollLeft); break;
        case Key_D: hold(InRollRight); break;
        case Key_Q: hold(InYawLeft); break;
        case Key_E: hold(InYawRight); break;
        case Key_B: hold(InBrake); break;
        case Key_Space: hold(InFire); break;
        case Key_G: edge(InGear); break;
        case Key_F: edge(InFlaps); break;
        case Key_R: edge(InRocket); break;
        case Key_Tab: edge(InNextTarget); break;
        case Key_Enter: {
            if (!down || repeat) break;
            const Mission& m = m_sim.mission;
            bool resultsShown = m_sim.missionOver() && m.aftermath >= (m.phase == MissionPhase::Complete ? 1.2f : 2.5f);
            if (m.phase == MissionPhase::Ready || resultsShown) m_edges |= InStart;
            break;
        }
        case Key_C: if (down && !repeat) m_camera.toggleMode(); break;
        case Key_V: m_rear = down; break;
        case Key_H: if (down && !repeat) m_showHelp = !m_showHelp; break;
        case Key_F2: if (down && !repeat) m_clean = !m_clean; break;
        default: break;
    }
}

void App::onFocusLost() {
    // Held keys are cleared and the game pauses when the window loses the keyboard focus.
    m_held = 0;
    m_edges = 0;
    m_rear = false;
    if (!m_noFocusPause) setPaused(true, true);
}

void App::handleEvents() {
    m_events.clear();
    platformPumpEvents(m_events);
    for (const PlatformEvent& e : m_events) {
        switch (e.type) {
            case PlatformEvent::KeyDown: onKey(e.key, true, e.repeat); break;
            case PlatformEvent::KeyUp: onKey(e.key, false, false); break;
            case PlatformEvent::Resize: m_resizePending = true; break;
            case PlatformEvent::Minimized: m_minimized = true; break;
            case PlatformEvent::Restored: m_minimized = false; m_resizePending = true; break;
            case PlatformEvent::FocusLost: onFocusLost(); break;
            case PlatformEvent::FocusGained: break;
            case PlatformEvent::Close: m_running = false; break;
        }
    }
}

void App::applyResize() {
    int w = 0, h = 0;
    platformClientSize(w, h);
    if (w <= 0 || h <= 0) return;
    if (static_cast<uint32_t>(w) != m_renderer.width() || static_cast<uint32_t>(h) != m_renderer.height() || m_renderer.needsResize()) {
        if (!m_renderer.resize(static_cast<uint32_t>(w), static_cast<uint32_t>(h))) logWarn("The swapchain could not be resized to %dx%d.", w, h);
        m_cutPending = true;
    }
    m_resizePending = false;
}

// ---------------------------------------------------------------------------------------------------
// Simulation stepping
// ---------------------------------------------------------------------------------------------------
PlayerInput App::nextInput() {
    PlayerInput in;
    if (!m_replay.empty() || !m_opt.replayPath.empty()) {
        while (m_replayIndex < m_replay.size() && m_replay[m_replayIndex].first <= m_inputTick) m_replayBits = m_replay[m_replayIndex++].second;
        in.bits = m_replayBits;
    } else if (m_opt.testPilot) {
        in = m_bot.update(m_sim);
    } else {
        in.bits = m_held | m_edges;
        m_edges = 0;
    }
    if (!m_opt.recordPath.empty() && in.bits != m_lastRecorded) {
        m_record.push_back({m_inputTick, in.bits});
        m_lastRecorded = in.bits;
    }
    ++m_inputTick;
    return in;
}

void App::afterTick() {
    if (m_sim.feedback.shake > 0.0f) m_camera.addShake(m_sim.feedback.shake);
    if (m_sim.feedback.restarted) {
        m_camera.reset(m_sim);
        m_bot.reset();
        m_cutPending = true;
        m_envRefresh = true;
        m_overTime = 0.0f;
        m_captureIndex = 0;
        m_sim.testInvulnerable = m_opt.invulnerable;
    }
}

void App::stepSimulation(float frameDt) {
    m_physSteps = 0;
    if (m_paused) return;
    int ticks = 0;
    if (m_opt.fixedStep) {
        ticks = 2;
        m_alpha = 1.0f;
    } else {
        // Bounded accumulator: the simulation never tries to catch up without limit after a long frame.
        ticks = m_stepper.advance(static_cast<double>(frameDt));
        m_alpha = m_stepper.alpha;
    }
    double t0 = nowSeconds();
    for (int i = 0; i < ticks; ++i) {
        m_sim.step(nextInput());
        afterTick();
        if (m_sim.missionOver()) m_overTime += kPhysicsDt;
        // --exit-after ends the session on an exact physics tick, so that runs at different frame rates
        // stop in the same state and can be compared by their digests.
        if (m_opt.exitAfter > 0.0f && m_sim.mission.phase != MissionPhase::Ready && !m_sim.missionOver() && m_sim.mission.clock >= m_opt.exitAfter) {
            m_running = false;
            ticks = i + 1;
            break;
        }
    }
    m_physSteps = ticks;
    m_simMs = static_cast<float>((nowSeconds() - t0) * 1000.0);
}

// ---------------------------------------------------------------------------------------------------
// Frame
// ---------------------------------------------------------------------------------------------------
bool App::renderFrame(float frameDt, const std::string& capturePath, const char* banner, float bannerValue) {
    float w = static_cast<float>(m_renderer.width()), h = static_cast<float>(m_renderer.height());
    if (w < 1.0f || h < 1.0f) return false;
    m_uiTime += frameDt;
    if (!m_paused) m_camera.update(m_sim, m_alpha, frameDt, w / h, m_rear);
    const CameraView& view = m_camera.view;

    HudInfo info;
    info.width = w;
    info.height = h;
    Vec3 fwd = rotate(view.rot, Vec3{0.0f, 0.0f, -1.0f}), up = rotate(view.rot, Vec3{0.0f, 1.0f, 0.0f});
    info.viewProj = mat4PerspectiveReversedZ(view.fovY, w / h, view.nearZ) * mat4LookDir(Vec3{0.0f, 0.0f, 0.0f}, fwd, up);
    info.camPos = view.pos;
    info.camForward = fwd;
    info.camUp = up;
    info.camRight = rotate(view.rot, Vec3{1.0f, 0.0f, 0.0f});
    info.alpha = m_alpha;
    info.forwardView = m_camera.forwardView();
    info.cleanMode = m_clean;
    info.showHelp = m_showHelp;
    info.showDiagnostics = m_showDiag;
    info.paused = m_paused;
    info.pausedByFocus = m_pausedByFocus;
    info.pauseIndex = m_pauseIndex;
    info.quality = m_renderer.quality();
    const Mission& m = m_sim.mission;
    info.resultsVisible = m_sim.missionOver() && m.aftermath >= (m.phase == MissionPhase::Complete ? 1.2f : 2.5f);
    info.banner = banner;
    info.bannerValue = bannerValue;
    info.uiTime = m_uiTime;
    info.fps = m_fps;
    info.cpuFrameMs = m_cpuMs;
    info.simMs = m_simMs;
    info.physicsSteps = m_physSteps;
    info.droppedSteps = m_stepper.droppedTicks;
    info.stats = m_renderer.stats();
    info.gpuTimingAvailable = m_gpu.properties.limits.timestampComputeAndGraphics != 0;
    info.presentMode = presentModeText(m_gpu.presentMode);
    info.deviceName = m_gpu.deviceName.c_str();
    info.recording = !m_opt.recordPath.empty();
    m_ui.begin(w, h);
    hudDraw(m_ui, m_sim, info);

    FrameInput in;
    in.sim = &m_sim;
    in.alpha = m_alpha;
    in.frameDt = frameDt;
    in.time = static_cast<double>(m_sim.simTime) + static_cast<double>((m_alpha - 1.0f) * kPhysicsDt);
    in.camera = view;
    in.ui = &m_ui;
    in.cameraCut = m_camera.consumeCut() || m_cutPending;
    in.fullEnvRefresh = m_envRefresh;
    in.capturePath = capturePath;
    bool ok = m_renderer.render(in);
    if (ok) {
        m_cutPending = false;
        m_envRefresh = false;
        ++m_frameCount;
    }
    return ok;
}

// ---------------------------------------------------------------------------------------------------
// Capture script for verification (--capture-events). It only watches the simulation and presses
// interface keys (camera, rear view, clean mode, diagnostics, help, pause) through the normal key handler.
// ---------------------------------------------------------------------------------------------------
void App::scheduleStep(float delay, const char* label, KeyCode key, bool keyDown) {
    ScriptedStep step;
    step.due = m_scriptTime + delay;
    step.label = label ? label : "";
    step.key = key;
    step.keyDown = keyDown;
    m_script.push_back(step);
}

void App::updateCaptureScript(float frameDt, std::string& capturePath) {
    m_scriptTime += frameDt;
    const Mission& m = m_sim.mission;
    const Aircraft& p = m_sim.player();
    auto once = [&](uint32_t bit, bool condition) {
        if (!condition || (m_scriptFlags & bit)) return false;
        m_scriptFlags |= bit;
        return true;
    };
    if (once(1u << 0, m.phase == MissionPhase::Takeoff)) {
        scheduleStep(2.0f, "runway");
        scheduleStep(9.0f, "takeoff_roll");
    }
    if (once(1u << 1, m.airborne)) {
        scheduleStep(1.0f, "liftoff");
        scheduleStep(8.0f, "climb");
        // Interface tour while climbing out: cowling camera, rear view, clean mode, diagnostics, help, pause menu.
        scheduleStep(10.0f, nullptr, Key_C);
        scheduleStep(10.6f, "cowling_camera");
        scheduleStep(10.8f, nullptr, Key_C);
        scheduleStep(11.6f, nullptr, Key_V, true);
        scheduleStep(12.0f, "rear_view");
        scheduleStep(12.1f, nullptr, Key_V, false);
        scheduleStep(13.0f, nullptr, Key_F2);
        scheduleStep(13.4f, "clean_mode");
        scheduleStep(13.5f, nullptr, Key_F2);
        scheduleStep(14.0f, nullptr, Key_F3);
        scheduleStep(14.4f, "diagnostics");
        scheduleStep(14.5f, nullptr, Key_F3);
        scheduleStep(15.0f, nullptr, Key_H);
        scheduleStep(15.4f, "controls_reference");
        scheduleStep(15.5f, nullptr, Key_H);
        scheduleStep(16.0f, nullptr, Key_Escape);
        scheduleStep(16.3f, "pause_menu");
        scheduleStep(16.5f, nullptr, Key_Escape);
    }
    if (once(1u << 2, m.wave1Spawned)) scheduleStep(8.0f, "fighters_inbound");
    bool enemyNear = false;
    for (int i = 1; i < kMaxAircraft; ++i)
        if (m_sim.enemyAlive(i) && distance(m_sim.aircraft[static_cast<size_t>(i)].pos, p.pos) < 700.0f) enemyNear = true;
    if (once(1u << 3, m_sim.feedback.playerFired && enemyNear)) scheduleStep(0.2f, "gunfire");
    if (m.hitMarkerTime != m_scriptHitMarker) {
        m_scriptHitMarker = m.hitMarkerTime;
        if (once(1u << 4, true)) scheduleStep(0.12f, "hit");
    }
    if (m.kills != m_scriptKills) {
        m_scriptKills = m.kills;
        std::string label = formatString("kill_%d", m.kills);
        scheduleStep(0.7f, label.c_str());
        label = formatString("kill_%d_later", m.kills);
        scheduleStep(3.0f, label.c_str());
    }
    if (once(1u << 5, m.phase == MissionPhase::Intercept)) scheduleStep(20.0f, "intercept");
    if (once(1u << 6, m.phase == MissionPhase::ReturnToBase)) scheduleStep(4.0f, "return_to_base");
    bool rtb = m.phase == MissionPhase::ReturnToBase;
    if (once(1u << 7, rtb && p.gearDown && p.agl < 70.0f && -p.pos.z < -1100.0f && -p.pos.z > -2600.0f)) scheduleStep(0.05f, "short_final");
    // Weight on wheels stays set through the landing roll, so the trigger cannot fall between two frames.
    if (once(1u << 8, rtb && p.weightOnWheels)) {
        scheduleStep(0.1f, "touchdown");
        scheduleStep(4.0f, "rollout");
    }
    if (once(1u << 9, m.phase == MissionPhase::Complete)) scheduleStep(1.8f, "mission_complete");
    if (once(1u << 10, m.phase == MissionPhase::Failed)) {
        scheduleStep(0.6f, "failure");
        scheduleStep(3.0f, "failure_results");
    }

    // Run the steps that are due: all key actions, and at most one frame per rendered frame.
    for (size_t i = 0; i < m_script.size();) {
        ScriptedStep& step = m_script[i];
        if (step.due > m_scriptTime) { ++i; continue; }
        if (step.key != Key_Unknown) {
            onKey(step.key, step.keyDown, false);
            if (step.key != Key_V && step.keyDown) onKey(step.key, false, false);
        }
        if (!step.label.empty()) {
            if (!capturePath.empty()) { ++i; continue; } // one frame at a time; this one waits for the next frame
            makeDirectories(m_dir + "captures");
            capturePath = m_dir + formatString("captures/gameplay_%02d_%s.bmp", ++m_captureSequence, step.label.c_str());
        }
        m_script.erase(m_script.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

// Digest of the gameplay state, written to the log at the end of a session so that a replay can be compared
// with the recording it came from.
uint64_t App::sessionDigest() const {
    uint64_t h = 0xCBF29CE484222325ull;
    auto mix = [&](const void* data, size_t size) {
        const unsigned char* bytes = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < size; ++i) {
            h ^= bytes[i];
            h *= 0x100000001B3ull;
        }
    };
    for (const Aircraft& a : m_sim.aircraft) {
        mix(&a.state, sizeof(a.state));
        mix(&a.pos, sizeof(a.pos));
        mix(&a.vel, sizeof(a.vel));
        mix(&a.rot, sizeof(a.rot));
        mix(a.integrity, sizeof(a.integrity));
        mix(a.ammo, sizeof(a.ammo));
    }
    mix(&m_sim.mission.kills, sizeof(m_sim.mission.kills));
    mix(&m_sim.mission.score, sizeof(m_sim.mission.score));
    mix(&m_sim.tick, sizeof(m_sim.tick));
    return h;
}

// ---------------------------------------------------------------------------------------------------
// Normal play (also replay, test pilot and gameplay captures)
// ---------------------------------------------------------------------------------------------------
int App::runGame() {
    if (!m_opt.replayPath.empty() && !loadReplay()) return 2;
    if (m_opt.testPilot) {
        m_bot.reset();
        logInfo("The automated test pilot is flying (verification mode, not a human player)%s.", m_opt.invulnerable ? " with the invulnerability test fixture" : "");
    }
    m_noFocusPause = m_opt.testPilot || !m_opt.replayPath.empty() || m_opt.fixedStep;
    const char* banner = m_opt.testPilot ? (m_opt.invulnerable ? "AUTOMATED TEST PILOT (INVULNERABLE FIXTURE)" : "AUTOMATED TEST PILOT") : (!m_opt.replayPath.empty() ? "INPUT REPLAY" : nullptr);
    double last = platformTime();
    bool skipping = false;
    while (m_running) {
        handleEvents();
        if (m_minimized || platformIsMinimized()) {
            platformSleepMs(40);
            last = platformTime();
            continue;
        }
        if (m_resizePending || m_renderer.needsResize()) applyResize();
        double now = platformTime();
        float realDt = clampf(static_cast<float>(now - last), 0.0f, 0.25f);
        float frameDt = realDt;
        last = now;
        if (m_opt.fixedStep) frameDt = 2.0f * kPhysicsDt;
        double c0 = nowSeconds();
        stepSimulation(frameDt);

        const Mission& m = m_sim.mission;
        std::string capture;
        bool started = m.phase != MissionPhase::Ready;
        if (started && m_captureIndex < m_opt.captureAt.size() && (m_sim.missionOver() ? m.endClock + m.aftermath : m.clock) >= m_opt.captureAt[m_captureIndex]) {
            makeDirectories(m_dir + "captures");
            capture = m_dir + formatString("captures/gameplay_%04ds.bmp", static_cast<int>(m_opt.captureAt[m_captureIndex] + 0.5f));
            ++m_captureIndex;
        }
        if (m_opt.captureEvents) updateCaptureScript(frameDt, capture);
        bool draw = true;
        if (m_opt.skipRender) {
            float clock = m_sim.missionOver() ? m.endClock + m.aftermath : m.clock;
            float next = m_captureIndex < m_opt.captureAt.size() ? m_opt.captureAt[m_captureIndex] : -1.0f;
            draw = !capture.empty() || (started && next >= 0.0f && next - clock < 0.3f);
            for (const ScriptedStep& step : m_script)
                if (!step.label.empty() && step.due - m_scriptTime < 0.15f) draw = true;
            if (draw && skipping) { m_cutPending = true; m_envRefresh = true; }
            skipping = !draw;
        }
        if (!draw && m_renderer.height() > 0) {
            // Development aid only: keep the camera following the aircraft while frames are not drawn.
            m_camera.update(m_sim, 1.0f, frameDt, static_cast<float>(m_renderer.width()) / static_cast<float>(m_renderer.height()), m_rear);
        }
        if (draw) {
            if (!renderFrame(frameDt, capture, banner, -1.0f) && m_renderer.needsResize()) applyResize();
            if (!capture.empty()) logInfo("Saved frame %s (mission time %.1f s).", capture.c_str(), static_cast<double>(m_sim.missionOver() ? m.endClock : m.clock));
        }
        float cpu = static_cast<float>((nowSeconds() - c0) * 1000.0);
        m_cpuMs += (cpu - m_cpuMs) * 0.1f;
        if (realDt > 1e-5f) m_fps += (1.0f / realDt - m_fps) * 0.08f; // measured from real time in every mode

        if (m_opt.exitAfter > 0.0f && started) {
            if (m.clock >= m_opt.exitAfter && !m_sim.missionOver()) m_running = false;
            if (m_sim.missionOver() && m_overTime > 6.0f) m_running = false;
        }
        if ((m_opt.testPilot || !m_opt.replayPath.empty()) && m_opt.exitAfter < 0.0f && m_sim.missionOver() && m_overTime > 8.0f) m_running = false;
    }
    const Mission& m = m_sim.mission;
    logInfo("Session ended: phase %s%s%s, mission clock %.1f s, kills %d, score %d, physics ticks %llu, dropped steps %llu, state digest %016llx.", missionPhaseName(m.phase),
            m.phase == MissionPhase::Failed ? " - " : "", m.phase == MissionPhase::Failed ? failReasonText(m.failReason) : "",
            static_cast<double>(m_sim.missionOver() ? m.endClock : m.clock), m.kills, m.score, static_cast<unsigned long long>(m_inputTick),
            static_cast<unsigned long long>(m_stepper.droppedTicks), static_cast<unsigned long long>(sessionDigest()));
    const Aircraft& p = m_sim.player();
    int enemyRounds = 0, enemyHits = 0;
    for (int i = 1; i < kMaxAircraft; ++i) {
        enemyRounds += m_sim.aircraft[static_cast<size_t>(i)].roundsFired;
        enemyHits += m_sim.aircraft[static_cast<size_t>(i)].roundsHit;
    }
    logInfo("Combat summary: the player fired %d rounds (%d hits) and %d rockets and took %.0f points of damage; the enemy aircraft fired %d rounds (%d hits).", p.roundsFired,
            p.roundsHit, p.rocketsFired, static_cast<double>(p.damageTaken), enemyRounds, enemyHits);
    if (m.phase == MissionPhase::Complete) {
        logInfo("Mission complete: landing score %d%s, touchdown %.2f m/s sink %.1f m from the centerline.", m.landingScore, m.precision ? " (precision)" : "",
                static_cast<double>(m.touchSink), static_cast<double>(absf(m.touchPos.x)));
    }
    if (!m_opt.recordPath.empty()) saveRecording();
    // The flight with the invulnerability fixture is a verification run that is expected to finish the mission.
    if (m_opt.testPilot && m_opt.invulnerable && m_opt.exitAfter < 0.0f && m.phase != MissionPhase::Complete) {
        logError("The automated test pilot did not complete the mission with the invulnerability fixture.");
        return 6;
    }
    return 0;
}

bool App::saveRecording() {
    std::string text = "BREAKWATER INPUT 1\n";
    for (const auto& e : m_record) text += formatString("%llu %08x\n", static_cast<unsigned long long>(e.first), e.second);
    text += formatString("END %llu\n", static_cast<unsigned long long>(m_inputTick));
    if (!writeFileText(m_opt.recordPath, text)) {
        logError("The input recording could not be written: %s", m_opt.recordPath.c_str());
        return false;
    }
    logInfo("Input recording saved: %s (%zu changes, %llu ticks).", m_opt.recordPath.c_str(), m_record.size(), static_cast<unsigned long long>(m_inputTick));
    return true;
}

bool App::loadReplay() {
    std::string text;
    if (!readFileText(m_opt.replayPath, text) || text.compare(0, 18, "BREAKWATER INPUT 1") != 0) {
        logError("The input recording could not be read: %s", m_opt.replayPath.c_str());
        return false;
    }
    m_replay.clear();
    size_t pos = text.find('\n');
    while (pos != std::string::npos && pos + 1 < text.size()) {
        size_t end = text.find('\n', pos + 1);
        std::string line = text.substr(pos + 1, end == std::string::npos ? std::string::npos : end - pos - 1);
        pos = end;
        if (line.empty() || line.compare(0, 3, "END") == 0) continue;
        unsigned long long tick = 0;
        unsigned bits = 0;
        if (std::sscanf(line.c_str(), "%llu %x", &tick, &bits) == 2) m_replay.push_back({tick, bits});
    }
    logInfo("Replaying %zu recorded control changes from %s.", m_replay.size(), m_opt.replayPath.c_str());
    return true;
}

// ---------------------------------------------------------------------------------------------------
// Standardized benchmark and its capture variant
// ---------------------------------------------------------------------------------------------------
int App::runBenchmark() {
    bool captures = m_opt.captures;
    m_noFocusPause = true;
    m_director.init(&m_sim);
    m_camera.setMode(CameraMode::Chase);
    m_camera.reset(m_sim);
    m_alpha = 1.0f;
    m_envRefresh = true;
    m_cutPending = true;
    logInfo("%s: %ux%u, quality %s, presentation mode %s.", captures ? "Benchmark capture run" : "Benchmark", m_renderer.width(), m_renderer.height(),
            m_renderer.quality() >= 2 ? "high" : (m_renderer.quality() == 1 ? "medium" : "low"), presentModeText(m_gpu.presentMode));

    // Warm-up: at least three seconds of rendering the opening scene (pipelines, caches, exposure, cloud history).
    double warmStart = platformTime();
    int warmFrames = 0;
    while (m_running && ((platformTime() - warmStart < 3.5 && !m_opt.capturesFast) || warmFrames < 8)) {
        handleEvents();
        if (m_resizePending || m_renderer.needsResize()) applyResize();
        renderFrame(1.0f / 60.0f, std::string(), captures ? "BENCHMARK CAPTURE WARM-UP" : "BENCHMARK WARM-UP", -1.0f);
        ++warmFrames;
    }
    double warmSeconds = platformTime() - warmStart;

    std::vector<float> frameMs;
    std::vector<float> frameTime;
    std::vector<float> frameGpuMs; // this program's own GPU time for a frame (timestamp queries; a few frames late)
    std::vector<float> frameCpuMs; // time spent inside the renderer for a frame, waiting for the GPU included
    frameMs.reserve(400000);
    frameTime.reserve(400000);
    frameGpuMs.reserve(400000);
    frameCpuMs.reserve(400000);
    if (captures) makeDirectories(m_dir + "captures");
    int captureIndex = 0;
    int saved = 0;
    double start = platformTime();
    double cpuStart = platformProcessCpuSeconds();
    double last = start;
    uint64_t frame = 0;
    double undrawnSeconds = 0.0; // time during which no frame could be drawn (minimized or hidden window)
    bool previousDrawn = false;
    while (m_running) {
        handleEvents();
        if (m_resizePending || m_renderer.needsResize()) applyResize();
        double now = platformTime();
        float t = captures ? static_cast<float>(frame) / 60.0f : static_cast<float>(now - start);
        if (t >= kBenchmarkSeconds) break;
        if (!captures && (m_minimized || platformIsMinimized())) {
            // Nothing can be drawn while the window is minimized. Benchmark time is real time, so the scene
            // moves on; the gap is reported and makes the result invalid.
            platformSleepMs(5);
            undrawnSeconds += platformTime() - now;
            last = platformTime();
            previousDrawn = false;
            continue;
        }
        float frameDt = captures ? 1.0f / 60.0f : clampf(static_cast<float>(now - last), 0.0f, 0.25f);
        m_director.advanceTo(t);
        if (m_sim.feedback.shake > 0.0f) m_camera.addShake(m_sim.feedback.shake);
        m_camera.setMode(m_director.cameraMode());
        std::string capture;
        bool draw = true;
        if (captures) {
            if (captureIndex < 10 && t >= kCaptureTimes[captureIndex]) {
                capture = m_dir + formatString("captures/benchmark_%02ds.bmp", static_cast<int>(kCaptureTimes[captureIndex] + 0.5f));
                ++captureIndex;
            }
            if (m_opt.capturesFast) {
                float next = captureIndex < 10 ? kCaptureTimes[captureIndex] : -1.0f;
                draw = !capture.empty() || (next >= 0.0f && next - t < 0.15f);
                if (!draw) {
                    // Keep the camera moving with the aircraft while frames are not drawn.
                    m_camera.update(m_sim, 1.0f, frameDt, static_cast<float>(m_renderer.width()) / static_cast<float>(m_renderer.height()), false);
                    m_cutPending = true;
                }
            }
        }
        bool drawn = false;
        if (draw) {
            drawn = renderFrame(frameDt, capture, captures ? "BENCHMARK CAPTURE" : "BENCHMARK", t);
            if (!capture.empty() && drawn) { ++saved; logInfo("Saved %s (benchmark time %.2f s, %s).", capture.c_str(), static_cast<double>(t), m_director.segmentName()); }
        }
        if (!captures) {
            // A frame duration runs from the start of one drawn frame to the start of the next drawn frame.
            // Iterations in which nothing could be drawn are not frames and are accounted for separately.
            if (previousDrawn) {
                frameMs.push_back(static_cast<float>((now - last) * 1000.0));
                frameTime.push_back(t);
                frameGpuMs.push_back(m_renderer.stats().gpuMs[7]);
                frameCpuMs.push_back(m_renderer.stats().cpuRenderMs);
            } else if (frame > 0 && !drawn) {
                undrawnSeconds += now - last;
            }
            if (!drawn) platformSleepMs(1);
        }
        previousDrawn = drawn;
        last = now;
        ++frame;
    }
    double elapsed = platformTime() - start;
    double cpuSeconds = platformProcessCpuSeconds() - cpuStart;
    m_renderer.waitForFrames();
    if (captures) {
        logInfo("Benchmark capture run finished: %d of 10 frames saved to %scaptures.", saved, m_dir.c_str());
        return saved == 10 ? 0 : 3;
    }
    if (frameMs.size() < 10) {
        logError("The benchmark was interrupted after %.1f s; no result was recorded.", elapsed);
        return 3;
    }
    bool valid = undrawnSeconds < 0.25;
    // Statistics over the timed section only.
    std::vector<float> sorted = frameMs;
    std::sort(sorted.begin(), sorted.end());
    double total = 0.0;
    for (float f : frameMs) total += static_cast<double>(f);
    double meanFps = static_cast<double>(frameMs.size()) / (total / 1000.0);
    float median = sorted[sorted.size() / 2];
    float p99 = sorted[std::min(sorted.size() - 1, static_cast<size_t>(static_cast<double>(sorted.size()) * 0.99))];
    auto medianOf = [](std::vector<float> values) {
        std::sort(values.begin(), values.end());
        return values[values.size() / 2];
    };
    float gpuMedian = medianOf(frameGpuMs);
    // Processor time the whole process used per frame (all threads). Unlike the time spent inside the renderer
    // it does not grow while the program waits for the graphics card.
    float cpuPerFrame = static_cast<float>(cpuSeconds * 1000.0 / static_cast<double>(frameMs.size()));
    // With the frame cap off a frame should take about as long as this program's own GPU or CPU work for it.
    // When it takes much longer, something outside this program held the frames back.
    bool gpuTiming = m_gpu.properties.limits.timestampComputeAndGraphics != 0 && gpuMedian > 0.0f;
    bool heldBack = gpuTiming && cpuSeconds > 0.0 && median > 1.6f * std::max(gpuMedian, cpuPerFrame) + 0.3f;
    std::string csv = "frame,benchmark_time_s,frame_duration_ms,gpu_frame_ms,renderer_call_ms\n";
    for (size_t i = 0; i < frameMs.size(); ++i)
        csv += formatString("%zu,%.4f,%.4f,%.4f,%.4f\n", i, static_cast<double>(frameTime[i]), static_cast<double>(frameMs[i]), static_cast<double>(frameGpuMs[i]), static_cast<double>(frameCpuMs[i]));
    writeFileText(m_dir + "benchmark_frames.csv", csv);
    std::string summary = formatString(
        "BREAKWATER standardized 60-second graphics benchmark\n"
        "Graphics device: %s\nVulkan: %s, driver %s\nSystem: %s\nBuild: %s\n"
        "Resolution: %ux%u\nQuality: %s\nMultisampling: x%d\nPresentation mode: %s\n"
        "Warm-up: %.2f s (%d frames, not timed)\nTimed section: %.2f s of elapsed real time\n"
        "Frames: %zu\nMean FPS: %.2f\nMedian frame time: %.3f ms\n99th percentile frame time: %.3f ms\nLongest frame: %.3f ms\n"
        "Median GPU time per frame: %.3f ms (timestamp queries around this program's own rendering; 0 if not available)\n"
        "Mean processor time per frame: %.3f ms (all threads of this process)\n%s"
        "Time without a drawn frame: %.2f s\nResult: %s\n",
        m_gpu.deviceName.c_str(), m_gpu.apiVersionText.c_str(), m_gpu.driverVersionText.c_str(), platformSystemSummary().c_str(), buildInfoText().c_str(), m_renderer.width(),
        m_renderer.height(), m_renderer.quality() >= 2 ? "high" : (m_renderer.quality() == 1 ? "medium" : "low"), static_cast<int>(m_gpu.msaaSamples), presentModeText(m_gpu.presentMode), warmSeconds,
        warmFrames, elapsed, frameMs.size(), meanFps, static_cast<double>(median), static_cast<double>(p99), static_cast<double>(sorted.back()), static_cast<double>(gpuMedian),
        static_cast<double>(cpuPerFrame),
        heldBack ? "Note: frames took much longer than this program's own GPU and CPU work for them. Something else, most likely another program using the graphics card, held them back; repeat the run on an idle system.\n" : "",
        undrawnSeconds, valid ? "VALID" : "INVALID - the window was minimized or could not be drawn for part of the run");
    writeFileText(m_dir + "benchmark_summary.txt", summary);
    logInfo("%s", summary.c_str());
    logInfo("Frame durations written to %sbenchmark_frames.csv", m_dir.c_str());
    if (!valid) {
        logError("The benchmark result is not valid: no frame could be drawn for %.2f s. Keep the window visible and run it again.", undrawnSeconds);
        return 3;
    }
    return 0;
}

// ---------------------------------------------------------------------------------------------------
// Automated check of pause, resize, minimize, restore, restart and exit
// ---------------------------------------------------------------------------------------------------
int App::runSelfTest() {
    std::string report = "BREAKWATER window and session self-test\n";
    int failures = 0;
    auto check = [&](const char* name, bool ok, const std::string& detail) {
        report += formatString("%s: %s%s%s\n", ok ? "PASS" : "FAIL", name, detail.empty() ? "" : " - ", detail.c_str());
        logInfo("%s: %s %s", ok ? "PASS" : "FAIL", name, detail.c_str());
        if (!ok) ++failures;
    };
    auto note = [&](const char* name, const std::string& detail) {
        report += formatString("NOT OBSERVED: %s - %s\n", name, detail.c_str());
        logInfo("NOT OBSERVED: %s %s", name, detail.c_str());
    };
    m_noFocusPause = true;
    m_opt.fixedStep = true;
    auto frames = [&](int n) {
        int drawn = 0;
        for (int i = 0; i < n && m_running; ++i) {
            handleEvents();
            if (m_minimized || platformIsMinimized()) { platformSleepMs(20); continue; }
            if (m_resizePending || m_renderer.needsResize()) applyResize();
            stepSimulation(2.0f * kPhysicsDt);
            if (renderFrame(2.0f * kPhysicsDt, std::string(), "SELF-TEST", -1.0f)) ++drawn;
            else if (m_renderer.needsResize()) applyResize();
        }
        return drawn;
    };
    // 1. Start the mission with Enter.
    frames(6);
    onKey(Key_Enter, true, false);
    onKey(Key_Enter, false, false);
    frames(30);
    check("start with Enter", m_sim.mission.phase == MissionPhase::Takeoff, formatString("phase %s", missionPhaseName(m_sim.mission.phase)));
    // 2. Both cameras and the rear view.
    onKey(Key_C, true, false);
    int a = frames(6);
    check("cowling camera", m_camera.mode == CameraMode::Cowling && a == 6, formatString("%d frames drawn", a));
    onKey(Key_V, true, false);
    a = frames(4);
    onKey(Key_V, false, false);
    check("rear view", a == 4, formatString("%d frames drawn", a));
    onKey(Key_C, true, false);
    a = frames(6);
    check("chase camera", m_camera.mode == CameraMode::Chase && a == 6, formatString("%d frames drawn", a));
    // 3. Pause freezes the simulation.
    onKey(Key_Escape, true, false);
    uint64_t tickBefore = m_sim.tick;
    float clockBefore = m_sim.mission.clock;
    a = frames(20);
    check("pause freezes physics and mission time", m_paused && m_sim.tick == tickBefore && m_sim.mission.clock == clockBefore && a == 20,
          formatString("tick %llu -> %llu", static_cast<unsigned long long>(tickBefore), static_cast<unsigned long long>(m_sim.tick)));
    onKey(Key_Escape, true, false);
    frames(10);
    check("resume", !m_paused && m_sim.tick > tickBefore, formatString("tick %llu", static_cast<unsigned long long>(m_sim.tick)));
    // 4. Focus loss pauses and clears held keys (delivered through the handler the window events use).
    m_noFocusPause = false;
    m_held = InThrottleUp | InFire;
    m_edges = InGear;
    onFocusLost();
    check("focus loss pauses and clears held keys", m_paused && m_pausedByFocus && m_held == 0 && m_edges == 0, "");
    setPaused(false, false);
    m_noFocusPause = true;
    // 5. Resize.
    int w0 = static_cast<int>(m_renderer.width()), h0 = static_cast<int>(m_renderer.height());
    platformSetClientSize(960, 600);
    a = frames(10);
    int cw = 0, ch = 0;
    platformClientSize(cw, ch);
    check("resize", static_cast<int>(m_renderer.width()) == cw && static_cast<int>(m_renderer.height()) == ch && a >= 8,
          formatString("window client %dx%d, swapchain %ux%u, %d frames drawn", cw, ch, m_renderer.width(), m_renderer.height(), a));
    platformSetClientSize(540, 960);
    a = frames(10);
    platformClientSize(cw, ch);
    check("portrait resize", static_cast<int>(m_renderer.width()) == cw && static_cast<int>(m_renderer.height()) == ch && a >= 8,
          formatString("window client %dx%d, swapchain %ux%u", cw, ch, m_renderer.width(), m_renderer.height()));
    platformSetClientSize(w0, h0);
    frames(8);
    // 6. Minimize and restore.
    uint64_t framesBefore = m_frameCount;
    platformMinimize();
    bool sawMinimized = false;
    for (int i = 0; i < 25; ++i) {
        handleEvents();
        if (m_minimized || platformIsMinimized()) sawMinimized = true;
        platformSleepMs(10);
    }
    uint64_t framesWhileMinimized = m_frameCount - framesBefore;
    platformRestore();
    for (int i = 0; i < 10; ++i) { handleEvents(); platformSleepMs(10); }
    m_minimized = false;
    a = frames(10);
    if (sawMinimized) check("minimize and restore", framesWhileMinimized == 0 && a >= 8, formatString("%d frames drawn after restore", a));
    else note("minimize and restore", formatString("the window system did not report a minimized state; %d frames drawn afterwards", a));
    // 7. Restart from the pause menu.
    for (int i = 0; i < 240 && m_running; ++i) { m_held = InThrottleUp; frames(1); }
    m_held = 0;
    float throttleBefore = m_sim.throttleLever;
    onKey(Key_Escape, true, false);
    onKey(Key_Down, true, false);
    onKey(Key_Enter, true, false);
    frames(4);
    check("restart mission resets the session", m_sim.mission.phase == MissionPhase::Ready && m_sim.tick < 16 && m_sim.throttleLever == 0.0f && throttleBefore > 0.5f && !m_paused,
          formatString("phase %s, tick %llu, throttle %.2f -> %.2f", missionPhaseName(m_sim.mission.phase), static_cast<unsigned long long>(m_sim.tick),
                       static_cast<double>(throttleBefore), static_cast<double>(m_sim.throttleLever)));
    // 7b. Real key events. Scan codes are sent through the operating system's input queue and must come
    //     back as ordinary key messages of the window, which is the path a physical keyboard takes.
    //     Nothing is sent unless the game window is the foreground window.
    if (platformIsForeground()) {
        bool sent = true;
        auto key = [&](unsigned scan, bool extended, bool down) {
            sent = platformInjectKey(scan, extended, down) && sent;
            frames(2);
        };
        auto tap = [&](unsigned scan, bool extended) { key(scan, extended, true); key(scan, extended, false); };
        tap(0x1C, false); // Enter: start the mission
        frames(6);
        bool started = m_sim.mission.phase == MissionPhase::Takeoff;
        key(0x11, false, true); // W held
        frames(40);
        key(0x11, false, false);
        float lever = m_sim.throttleLever;
        frames(10);
        bool throttle = lever > 0.12f && lever < 0.60f && m_sim.throttleLever == lever;
        tap(0x2E, false); // C
        bool cowling = m_camera.mode == CameraMode::Cowling;
        tap(0x2E, false);
        bool chase = m_camera.mode == CameraMode::Chase;
        tap(0x01, false); // Esc
        bool paused = m_paused;
        tap(0x50, true); // Down arrow (extended key)
        int indexDown = m_pauseIndex;
        tap(0x48, true); // Up arrow (extended key)
        int indexUp = m_pauseIndex;
        tap(0x1C, false); // Enter on RESUME
        bool resumed = !m_paused;
        std::string detail = formatString("Enter started the mission: %s; W held for 0.7 s set the throttle to %.0f %% and it stayed there: %s; C toggled the cameras: %s; "
                                          "Esc paused: %s; Down and Up arrows moved the menu selection: %s; Enter resumed: %s",
                                          started ? "yes" : "no", static_cast<double>(lever * 100.0f), throttle ? "yes" : "no", (cowling && chase) ? "yes" : "no", paused ? "yes" : "no",
                                          (indexDown == 1 && indexUp == 0) ? "yes" : "no", resumed ? "yes" : "no");
        if (sent) check("keyboard through the Windows input queue", started && throttle && cowling && chase && paused && indexDown == 1 && indexUp == 0 && resumed, detail);
        else note("keyboard through the Windows input queue", "the window lost the foreground while the key events were being sent; " + detail);
        if (m_paused) setPaused(false, false);
    } else {
        note("keyboard through the Windows input queue", "the game window is not the foreground window, so no key events were sent");
    }
    // 8. Exit through the pause menu.
    onKey(Key_Escape, true, false);
    onKey(Key_Up, true, false);
    onKey(Key_Enter, true, false);
    check("exit from the pause menu", !m_running, "");
    report += formatString("Validation layer messages: %s\n", m_gpu.validationMessenger ? formatString("%u errors, %u warnings", m_gpu.validationErrors, m_gpu.validationWarnings).c_str()
                                                                                       : "validation layers not enabled in this run");
    report += formatString("Result: %s (%d failed)\n", failures == 0 ? "PASS" : "FAIL", failures);
    writeFileText(m_dir + "selftest_log.txt", report);
    return failures == 0 ? 0 : 4;
}

int App::run(const std::vector<std::string>& args) {
    platformAttachParentConsole();
    if (!parseArgs(args)) return 1;
    if (!init()) {
        logError("Start-up failed. See breakwater.log next to the executable for details.");
        shutdown();
        return 2;
    }
    int code = 0;
    if (m_opt.selfTest) code = runSelfTest();
    else if (m_opt.benchmark || m_opt.captures) code = runBenchmark();
    else code = runGame();
    if (m_gpu.validationMessenger) {
        logInfo("Validation layers reported %u errors and %u warnings.", m_gpu.validationErrors, m_gpu.validationWarnings);
        // A run that was asked to validate does not count as clean when the layers found errors.
        if (code == 0 && m_gpu.validationErrors > 0) code = 5;
    }
    shutdown();
    return code;
}

} // namespace bw
