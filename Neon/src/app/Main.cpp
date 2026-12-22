#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include "../core/Math.h"
#include "../core/Mission.h"
#include "../core/ImageIO.h"
#include "../render/VulkanRenderer.h"
#include "../render/HudRenderer.h"

#include <string>
#include <vector>
#include <array>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <cstdio>
#include <cmath>
#include <filesystem>

using namespace bw;

namespace {

// Physical keyboard scan codes (layout-independent on Windows!)
constexpr uint16_t kScanEsc    = 0x001;
constexpr uint16_t kScanTab    = 0x00F;
constexpr uint16_t kScanQ      = 0x010;
constexpr uint16_t kScanW      = 0x011;
constexpr uint16_t kScanE      = 0x012;
constexpr uint16_t kScanR      = 0x013;
constexpr uint16_t kScanEnter  = 0x01C;
constexpr uint16_t kScanA      = 0x01E;
constexpr uint16_t kScanS      = 0x01F;
constexpr uint16_t kScanD      = 0x020;
constexpr uint16_t kScanF      = 0x021;
constexpr uint16_t kScanG      = 0x022;
constexpr uint16_t kScanH      = 0x023;
constexpr uint16_t kScanC      = 0x02E;
constexpr uint16_t kScanV      = 0x02F;
constexpr uint16_t kScanB      = 0x030;
constexpr uint16_t kScanSpace  = 0x039;
constexpr uint16_t kScanF2     = 0x03C;
constexpr uint16_t kScanF3     = 0x03D;
constexpr uint16_t kScanUp     = 0x148;
constexpr uint16_t kScanDown   = 0x150;

struct AppOptions {
    int width = 1280;
    int height = 720;
    bool benchmark = false;
    bool captures = false;
    bool gameplayCaptures = false;
    bool startF2 = false;
    bool startF3 = false;
    std::string recordInputPath;
    std::string replayInputPath;
    std::string captureOutDir;
    RenderQualitySettings quality{};
};

struct AppHost {
    HWND hwnd = nullptr;
    bool running = true;
    bool minimized = false;
    int clientW = 1280;
    int clientH = 720;

    std::array<bool, 512> scanDown{};
    PlayerInputState pendingInput{};
    HudOverlayState ui{};
    GameSimulation sim;
    VulkanRenderer renderer;
    bool requestExit = false;

    void ClearHeldKeys() {
        scanDown.fill(false);
        pendingInput = PlayerInputState{};
        sim.GetCameraMut().SetRearViewHeld(false);
    }

    void OnFocusLost() {
        ClearHeldKeys();
        if (!sim.IsBenchmarkMode() && sim.Phase() != MissionPhase::Ready &&
            sim.Phase() != MissionPhase::Complete && sim.Phase() != MissionPhase::Failed) {
            ui.pauseMenuOpen = true;
            sim.SetPaused(true);
        }
    }

    void OnScanKey(uint16_t scan, bool isDown, bool isRepeat) {
        if (scan >= 512) return;
        scanDown[scan] = isDown;

        // V hold rear view works immediately on down & release
        if (scan == kScanV) {
            sim.GetCameraMut().SetRearViewHeld(isDown);
        }

        if (!isDown || isRepeat) return;

        // Global overlays & view toggles
        if (scan == kScanF2) { ui.cleanCaptureMode = !ui.cleanCaptureMode; return; }
        if (scan == kScanF3) { ui.showDiagnostics = !ui.showDiagnostics; return; }
        if (scan == kScanH && !ui.pauseMenuOpen) { ui.showControlsHelp = !ui.showControlsHelp; return; }

        if (scan == kScanEsc && !sim.IsBenchmarkMode()) {
            ui.pauseMenuOpen = !ui.pauseMenuOpen;
            ui.pauseMenuSelection = 0;
            sim.SetPaused(ui.pauseMenuOpen);
            if (ui.pauseMenuOpen) {
                scanDown.fill(false);
                sim.GetCameraMut().SetRearViewHeld(false);
            }
            return;
        }

        // Pause menu navigation (Up/Down + Enter)
        if (ui.pauseMenuOpen) {
            if (scan == kScanUp) {
                ui.pauseMenuSelection = (ui.pauseMenuSelection + 5) % 6;
            } else if (scan == kScanDown) {
                ui.pauseMenuSelection = (ui.pauseMenuSelection + 1) % 6;
            } else if (scan == kScanEnter) {
                switch (ui.pauseMenuSelection) {
                    case 0: // Resume
                        ui.pauseMenuOpen = false;
                        sim.SetPaused(false);
                        break;
                    case 1: // Restart Mission
                        ui.pauseMenuOpen = false;
                        sim.ResetMission(kDefaultSeed);
                        renderer.NotifySceneReset();
                        break;
                    case 2: // Shadow Quality
                        ui.quality.shadowQuality = (ui.quality.shadowQuality + 1) % 3;
                        renderer.SetQuality(ui.quality);
                        break;
                    case 3: // Cloud Quality
                        ui.quality.cloudQuality = (ui.quality.cloudQuality + 1) % 3;
                        renderer.SetQuality(ui.quality);
                        break;
                    case 4: // Reflection Quality
                        ui.quality.reflectionQuality = (ui.quality.reflectionQuality + 1) % 3;
                        renderer.SetQuality(ui.quality);
                        break;
                    case 5: // Exit
                        requestExit = true;
                        break;
                }
            }
            return;
        }

        // Camera primary toggle (Chase <-> Cowling)
        if (scan == kScanC && !sim.IsBenchmarkMode()) {
            sim.GetCameraMut().TogglePrimaryMode();
            return;
        }

        // Mission retry with Enter from Complete or Failed screen
        if (scan == kScanEnter && (sim.Phase() == MissionPhase::Complete || sim.Phase() == MissionPhase::Failed)) {
            sim.ResetMission(kDefaultSeed);
            renderer.NotifySceneReset();
            return;
        }

        // Edge-triggered gameplay commands
        if (scan == kScanEnter)  pendingInput.pressEnter  = true;
        if (scan == kScanG)      pendingInput.pressGear   = true;
        if (scan == kScanF)      pendingInput.pressFlaps  = true;
        if (scan == kScanR)      pendingInput.pressRocket = true;
        if (scan == kScanTab)    pendingInput.pressTab    = true;
    }

    void GatherContinuousInput() {
        pendingInput.throttleUp   = scanDown[kScanW];
        pendingInput.throttleDown = scanDown[kScanS];
        pendingInput.pitchDown    = scanDown[kScanUp];
        pendingInput.pitchUp      = scanDown[kScanDown];
        pendingInput.rollLeft     = scanDown[kScanA];
        pendingInput.rollRight    = scanDown[kScanD];
        pendingInput.yawLeft      = scanDown[kScanQ];
        pendingInput.yawRight     = scanDown[kScanE];
        pendingInput.brakes       = scanDown[kScanB];
        pendingInput.fireGuns     = scanDown[kScanSpace];
    }
};

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    AppHost* host = reinterpret_cast<AppHost*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_NCCREATE: {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return DefWindowProcW(hwnd, msg, wp, lp);
        }
        case WM_CLOSE:
        case WM_DESTROY:
            if (host) host->running = false;
            PostQuitMessage(0);
            return 0;
        case WM_SIZE:
            if (host) {
                int w = LOWORD(lp);
                int h = HIWORD(lp);
                host->minimized = (wp == SIZE_MINIMIZED || w == 0 || h == 0);
                host->clientW = w;
                host->clientH = h;
                host->renderer.OnResize(w, h);
            }
            return 0;
        case WM_KILLFOCUS:
            if (host) host->OnFocusLost();
            return 0;
        case WM_KEYDOWN:
        case WM_SYSKEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYUP:
            if (host) {
                bool isDown = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
                bool isRepeat = isDown && ((lp & (1LL << 30)) != 0);
                uint16_t scan = static_cast<uint16_t>((lp >> 16) & 0xFF);
                if (lp & (1LL << 24)) scan |= 0x100; // Extended key flag (Arrow keys etc.)
                host->OnScanKey(scan, isDown, isRepeat);
                if (msg == WM_SYSKEYDOWN && wp == VK_F4) {
                    return DefWindowProcW(hwnd, msg, wp, lp);
                }
            }
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wp, lp);
    }
}

std::string GetExecutableDir() {
    char buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string p(buf, len);
    size_t slash = p.find_last_of("\\/");
    return (slash != std::string::npos) ? p.substr(0, slash) : ".";
}

AppOptions ParseCommandLine(int argc, char** argv) {
    AppOptions opt;
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto NextInt = [&](int def) -> int {
            if (i + 1 < argc) { return std::atoi(argv[++i]); }
            return def;
        };
        auto NextStr = [&]() -> std::string {
            if (i + 1 < argc) { return argv[++i]; }
            return "";
        };

        if (a == "--width") opt.width = std::clamp(NextInt(1280), 320, 7680);
        else if (a == "--height") opt.height = std::clamp(NextInt(720), 240, 4320);
        else if (a == "--benchmark") opt.benchmark = true;
        else if (a == "--captures") opt.captures = true;
        else if (a == "--gameplay-captures") opt.gameplayCaptures = true;
        else if (a == "--f2") opt.startF2 = true;
        else if (a == "--f3") opt.startF3 = true;
        else if (a == "--record-input") {
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                opt.recordInputPath = argv[++i];
            } else {
                opt.recordInputPath = "__DEFAULT_RECORD__";
            }
        }
        else if (a == "--replay-input") opt.replayInputPath = NextStr();
        else if (a == "--capture-dir") opt.captureOutDir = NextStr();
        else if (a == "--shadow-quality") opt.quality.shadowQuality = std::clamp(NextInt(2), 0, 2);
        else if (a == "--cloud-quality") opt.quality.cloudQuality = std::clamp(NextInt(2), 0, 2);
        else if (a == "--reflection-quality") opt.quality.reflectionQuality = std::clamp(NextInt(2), 0, 2);
    }
    return opt;
}

} // namespace

int main(int argc, char** argv) {
    // Enable per-monitor DPI awareness so --width 1920 --height 1080 or 1080x1920 produces exact client pixels!
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    AppOptions opt = ParseCommandLine(argc, argv);
    if (opt.benchmark || opt.captures) {
        // Default standardized benchmark/captures to 1920x1080 if user did not specify --width/--height
        bool hasW = false, hasH = false;
        for (int i = 1; i < argc; ++i) {
            if (std::string(argv[i]) == "--width") hasW = true;
            if (std::string(argv[i]) == "--height") hasH = true;
        }
        if (!hasW && !hasH) { opt.width = 1920; opt.height = 1080; }
    }

    std::string exeDir = GetExecutableDir();
    std::string shaderDir = exeDir + "\\shaders";
    std::string recordFile = exeDir + "\\breakwater_records.txt";
    std::string captureDir = opt.captureOutDir.empty() ? (exeDir + "\\captures") : opt.captureOutDir;

    AppHost host;
    host.clientW = opt.width;
    host.clientH = opt.height;
    host.ui.quality = opt.quality;
    host.ui.cleanCaptureMode = opt.startF2;
    host.ui.showDiagnostics = opt.startF3;
    host.sim.SetRecordPath(recordFile);

    // Register & create Win32 window sized for exact client area (even when taller than monitor for portrait 1080x1920!)
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"BreakwaterWindowClass";
    RegisterClassExW(&wc);

    // Use popup borderless when requested client size exceeds desktop work area so exact 1920x1080 or 1080x1920 pixels match!
    int scrW = GetSystemMetrics(SM_CXSCREEN);
    int scrH = GetSystemMetrics(SM_CYSCREEN);
    DWORD style = (opt.width >= scrW || opt.height >= scrH) ? (WS_POPUP | WS_VISIBLE) : (WS_OVERLAPPEDWINDOW | WS_VISIBLE);
    RECT r{0, 0, opt.width, opt.height};
    AdjustWindowRectEx(&r, style, FALSE, 0);
    int winW = r.right - r.left;
    int winH = r.bottom - r.top;
    int posX = std::max(0, (scrW - winW) / 2);
    int posY = std::max(0, (scrH - winH) / 2);

    host.hwnd = CreateWindowExW(0, L"BreakwaterWindowClass", L"BREAKWATER - Harbor Patrol",
                                style, posX, posY, winW, winH, nullptr, nullptr, hInst, &host);
    if (!host.hwnd) {
        std::fprintf(stderr, "[ERROR] Failed to create Win32 window.\n");
        return 1;
    }
    ShowWindow(host.hwnd, SW_SHOW);
    UpdateWindow(host.hwnd);

    // Query actual client size
    RECT cr{};
    GetClientRect(host.hwnd, &cr);
    host.clientW = std::max<int>(1, cr.right - cr.left);
    host.clientH = std::max<int>(1, cr.bottom - cr.top);

    bool uncapped = opt.benchmark;
    if (!host.renderer.Initialize(host.hwnd, host.clientW, host.clientH, shaderDir,
                                  host.sim.GetWorld(), uncapped, opt.quality)) {
        std::string err = "BREAKWATER failed to initialize Vulkan 1.3 renderer:\n" + host.renderer.LastError();
        std::fprintf(stderr, "[ERROR] %s\n", err.c_str());
        MessageBoxA(host.hwnd, err.c_str(), "BREAKWATER - Initialization Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    if (!opt.replayInputPath.empty()) {
        if (!host.sim.LoadInputReplay(opt.replayInputPath)) {
            std::fprintf(stderr, "[ERROR] Failed to load input replay file: %s\n", opt.replayInputPath.c_str());
        }
    } else if (!opt.recordInputPath.empty()) {
        if (opt.recordInputPath == "__DEFAULT_RECORD__") {
            opt.recordInputPath = exeDir + "\\recorded_input.txt";
        }
        host.sim.StartInputRecording(opt.recordInputPath);
        std::printf("[INFO] Recording player inputs to %s\n", opt.recordInputPath.c_str());
    }

    if (opt.benchmark || opt.captures) {
        host.sim.StartBenchmarkScene(opt.captures);
        host.renderer.NotifySceneReset();
    }
    if (opt.captures || opt.gameplayCaptures) {
        std::filesystem::create_directories(captureDir);
    }

    LARGE_INTEGER freqLI{}, prevLI{}, nowLI{};
    QueryPerformanceFrequency(&freqLI);
    QueryPerformanceCounter(&prevLI);
    const double invFreq = 1.0 / static_cast<double>(freqLI.QuadPart);

    FramePerfStats perf{};
    double smoothFps = 60.0;

    // Benchmark & Capture tracking (3.2 s warm-up strictly excluded from timed 60.0 s benchmark!)
    constexpr double kWarmupSec = 3.2;
    constexpr double kBenchmarkDurationSec = 60.0;
    double modeElapsedSec = 0.0;
    bool warmupDone = false;
    bool benchResetFramePending = false;
    double benchMeasureStartSec = 0.0;
    double benchTotalMeasuredSec = 0.0;
    std::vector<double> benchFrameMs;
    benchFrameMs.reserve(16000);

    // Required capture timestamps: 2, 9, 16, 25, 34, 41, 46, 51, 55, 59 seconds
    const std::array<double, 10> kCaptureTimes = {2.0, 9.0, 16.0, 25.0, 34.0, 41.0, 46.0, 51.0, 55.0, 59.0};
    size_t nextCaptureIdx = 0;

    // Automated real-physics gameplay capture helper (used ONLY with --gameplay-captures to verify live play!)
    double gameplayCapTimer = 0.0;
    int gameplayCapStage = 0;

    while (host.running && !host.requestExit) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                host.running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!host.running || host.requestExit) break;

        if (host.minimized) {
            Sleep(16);
            QueryPerformanceCounter(&prevLI);
            continue;
        }

        QueryPerformanceCounter(&nowLI);
        double frameDt = static_cast<double>(nowLI.QuadPart - prevLI.QuadPart) * invFreq;
        prevLI = nowLI;
        double cpuStartSec = static_cast<double>(nowLI.QuadPart) * invFreq;

        float aspect = static_cast<float>(host.clientW) / static_cast<float>(std::max(1, host.clientH));
        std::vector<uint8_t> capturePixels;
        int capW = 0, capH = 0;
        bool wantCaptureThisFrame = false;
        std::string captureFilename;

        if (opt.benchmark) {
            // Standardized 60-second real-time graphics benchmark (warm-up & reset frame excluded!)
            if (!warmupDone) {
                modeElapsedSec += frameDt;
                // Warm up renderer, pipelines, cubemap, shadows, clouds at t=0.2s
                host.sim.UpdateBenchmarkFrame(0.2, std::min(frameDt, 0.033), aspect);
                if (modeElapsedSec >= kWarmupSec) {
                    warmupDone = true;
                    benchResetFramePending = true;
                    host.sim.StartBenchmarkScene(false);
                    host.renderer.NotifySceneReset();
                    host.sim.UpdateBenchmarkFrame(0.0, 0.016, aspect);
                }
            } else if (benchResetFramePending) {
                // Reset frame just rendered (including 6-face cubemap reinit); start timed 60 s clock cleanly now!
                benchResetFramePending = false;
                benchMeasureStartSec = static_cast<double>(nowLI.QuadPart) * invFreq;
                host.sim.UpdateBenchmarkFrame(0.0, 0.008, aspect);
            } else {
                double nowSec = static_cast<double>(nowLI.QuadPart) * invFreq;
                double measuredElapsed = nowSec - benchMeasureStartSec;
                if (measuredElapsed >= kBenchmarkDurationSec) {
                    benchTotalMeasuredSec = measuredElapsed;
                    host.running = false;
                    break;
                }
                benchFrameMs.push_back(frameDt * 1000.0);
                host.sim.UpdateBenchmarkFrame(measuredElapsed, frameDt, aspect);
            }
        } else if (opt.captures) {
            // Separate capture mode stepping deterministically to capture exact frames at 2, 9, 16, 25, 34, 41, 46, 51, 55, 59 s
            constexpr double kStep = 1.0 / 30.0;
            if (!warmupDone) {
                modeElapsedSec += kStep;
                host.sim.UpdateBenchmarkFrame(0.1, kStep, aspect);
                if (modeElapsedSec >= kWarmupSec) {
                    warmupDone = true;
                    modeElapsedSec = 0.0;
                    host.sim.StartBenchmarkScene(true);
                    host.renderer.NotifySceneReset();
                }
            } else {
                modeElapsedSec += kStep;
                host.sim.UpdateBenchmarkFrame(modeElapsedSec, kStep, aspect);
                if (nextCaptureIdx < kCaptureTimes.size() && modeElapsedSec >= kCaptureTimes[nextCaptureIdx]) {
                    wantCaptureThisFrame = true;
                    char fname[128];
                    std::snprintf(fname, sizeof(fname), "%s\\bench_%02ds.bmp", captureDir.c_str(),
                                  static_cast<int>(kCaptureTimes[nextCaptureIdx]));
                    captureFilename = fname;
                    nextCaptureIdx++;
                }
                if (nextCaptureIdx >= kCaptureTimes.size()) {
                    // Finish right after writing the 59 s frame!
                }
            }
        } else if (opt.gameplayCaptures) {
            // Real-physics live gameplay verification captures (Runway READY, Takeoff/Climb, Combat, Landing)
            constexpr double kStep = 1.0 / 60.0;
            gameplayCapTimer += kStep;
            PlayerInputState autoIn{};
            if (gameplayCapStage == 0) {
                // Capture first playable frame on the runway BEFORE pressing Enter (shows READY panel + Kestrel + runway + lighthouse + clouds!)
                if (gameplayCapTimer >= 0.45 && gameplayCapTimer < 0.50) {
                    wantCaptureThisFrame = true;
                    captureFilename = captureDir + "\\gameplay_01_runway.bmp";
                    gameplayCapStage = 1;
                }
            } else if (gameplayCapStage == 1) {
                // Press Enter on first tick after READY capture, then fly real takeoff!
                if (host.sim.Phase() == MissionPhase::Ready) autoIn.pressEnter = true;
                // Real interactive takeoff roll -> climb over coastline -> capture airborne flight & Phase 2 combat!
                autoIn.throttleUp = (host.sim.Player().controls.throttle < 1.0f);
                float ias = host.sim.Player().indicatedAirspeed * 3.6f;
                if (ias > 162.0f && host.sim.Player().heightAGL < 180.0f) {
                    autoIn.pitchUp = (host.sim.Player().rot.Forward().y < 0.24f);
                }
                float bankR = -host.sim.Player().rot.Right().y;
                if (bankR < -0.04f) autoIn.rollRight = true;
                else if (bankR > 0.04f) autoIn.rollLeft = true;
                if (host.sim.Player().heightAGL > 22.0f && host.sim.Player().controls.gearDownCmd) autoIn.pressGear = true;
                if (host.sim.Player().heightAGL > 55.0f && host.sim.Player().controls.flapCmd != FlapSetting::Up) autoIn.pressFlaps = true;
                // Advance 4 physics steps per rendered frame in --gameplay-captures so Debug verification finishes briskly!
                for (int extra = 0; extra < 3; ++extra) {
                    host.sim.UpdateFrame(kStep, autoIn, aspect);
                    gameplayCapTimer += kStep;
                }
                if ((host.sim.Player().heightAGL > 130.0f && (-host.sim.Player().pos.z) > 1050.0f) || gameplayCapTimer > 42.0) {
                    wantCaptureThisFrame = true;
                    captureFilename = captureDir + "\\gameplay_02_flight_combat.bmp";
                    gameplayCapStage = 2;
                    gameplayCapTimer = 0.0;
                }
            } else if (gameplayCapStage == 2) {
                // Fire guns briefly during Phase 2 inbound encounter and capture cowling view!
                autoIn.fireGuns = (gameplayCapTimer < 0.8);
                if (gameplayCapTimer >= 0.5 && host.sim.GetCamera().PrimaryMode() == CameraMode::Chase) {
                    host.sim.GetCameraMut().TogglePrimaryMode();
                }
                if (gameplayCapTimer >= 0.9) {
                    wantCaptureThisFrame = true;
                    captureFilename = captureDir + "\\gameplay_03_cowling_combat.bmp";
                    gameplayCapStage = 3;
                    // Reset to clean runway final approach verification frame using real flight model
                    host.sim.GetCameraMut().SetMode(CameraMode::Chase);
                    host.sim.ForcePhaseForTest(MissionPhase::ReturnToBase);
                    host.sim.PlayerMut().InitAirborne(0, AircraftType::Kestrel, FromENU(0.0f, -1350.0f, 75.0f), 0.0f, 52.0f, true);
                    host.sim.PlayerMut().controls.gearDownCmd = true;
                    host.sim.PlayerMut().gearDeploy = 1.0f;
                    host.sim.PlayerMut().controls.flapCmd = FlapSetting::Landing;
                    host.sim.PlayerMut().flapDeploy = 1.0f;
                    host.sim.PlayerMut().controls.throttle = 0.25f;
                    host.sim.GetCameraMut().Reset(host.sim.Player(), aspect);
                    host.renderer.NotifySceneReset();
                    gameplayCapTimer = 0.0;
                }
            } else if (gameplayCapStage == 3) {
                if (gameplayCapTimer >= 0.6) {
                    wantCaptureThisFrame = true;
                    captureFilename = captureDir + "\\gameplay_04_landing_approach.bmp";
                    gameplayCapStage = 4;
                }
            }
            host.sim.UpdateFrame(kStep, autoIn, aspect);
        } else {
            // Normal interactive playable mission!
            host.GatherContinuousInput();
            host.sim.UpdateFrame(frameDt, host.pendingInput, aspect);
        }

        // Update smooth CPU frame time & FPS readout
        if (frameDt > 1e-5) {
            double instFps = 1.0 / frameDt;
            smoothFps = smoothFps * 0.92 + instFps * 0.08;
            perf.fps = static_cast<float>(smoothFps);
        }

        bool ok = host.renderer.RenderFrame(host.sim, host.ui, perf,
                                            wantCaptureThisFrame ? &capturePixels : nullptr,
                                            wantCaptureThisFrame ? &capW : nullptr,
                                            wantCaptureThisFrame ? &capH : nullptr);
        if (!ok) break;

        LARGE_INTEGER cpuEndLI{};
        QueryPerformanceCounter(&cpuEndLI);
        perf.cpuFrameMs = static_cast<float>((static_cast<double>(cpuEndLI.QuadPart) * invFreq - cpuStartSec) * 1000.0);

        if (wantCaptureThisFrame && !capturePixels.empty()) {
            if (WriteBMPFromRGBA8(captureFilename, capW, capH, capturePixels.data(), true)) {
                std::printf("[CAPTURE] Saved %s (%dx%d)\n", captureFilename.c_str(), capW, capH);
            }
            if (opt.captures && nextCaptureIdx >= kCaptureTimes.size()) {
                host.running = false;
            }
            if (opt.gameplayCaptures && gameplayCapStage >= 4) {
                host.running = false;
            }
        }
    }

    host.sim.StopInputRecording();

    // Write benchmark CSV & summary statistics if --benchmark completed
    if (opt.benchmark && !benchFrameMs.empty()) {
        std::string csvPath = exeDir + "\\benchmark_frames.csv";
        std::ofstream csv(csvPath, std::ios::trunc);
        csv << "frame_index,frame_time_ms\n";
        double sumMs = 0.0;
        for (size_t i = 0; i < benchFrameMs.size(); ++i) {
            csv << i << "," << benchFrameMs[i] << "\n";
            sumMs += benchFrameMs[i];
        }
        csv.close();

        std::vector<double> sorted = benchFrameMs;
        std::sort(sorted.begin(), sorted.end());
        double meanMs = sumMs / static_cast<double>(sorted.size());
        double meanFps = 1000.0 / std::max(0.001, meanMs);
        double medianMs = sorted[sorted.size() / 2];
        double p99Ms = sorted[std::min(sorted.size() - 1, static_cast<size_t>(static_cast<double>(sorted.size()) * 0.99))];

        std::string summaryPath = exeDir + "\\benchmark_summary.txt";
        std::ofstream sumF(summaryPath, std::ios::trunc);
        auto Emit = [&](const std::string& line) {
            std::printf("%s\n", line.c_str());
            if (sumF.is_open()) sumF << line << "\n";
        };
        Emit("======================================================================");
        Emit(" BREAKWATER - Standardized 60-Second Graphics Benchmark Results");
        Emit("======================================================================");
        Emit("GPU Device:       " + host.renderer.DeviceName());
        Emit("Vulkan API/Drv:   " + host.renderer.DriverInfo());
        Emit("Resolution:       " + std::to_string(host.renderer.SwapchainWidth()) + "x" + std::to_string(host.renderer.SwapchainHeight()));
        Emit(std::string("Present Mode:     ") + host.renderer.PresentModeName());
        Emit("Quality:          Shadow=" + std::to_string(opt.quality.shadowQuality) +
             " Cloud=" + std::to_string(opt.quality.cloudQuality) +
             " Reflection=" + std::to_string(opt.quality.reflectionQuality));
        Emit("Total Frames:     " + std::to_string(sorted.size()));
        char buf[128];
        std::snprintf(buf, sizeof(buf), "Measured Window:  %.3f s (after %.1f s warm-up)", benchTotalMeasuredSec, kWarmupSec); Emit(buf);
        std::snprintf(buf, sizeof(buf), "Mean FPS:         %.2f FPS", meanFps); Emit(buf);
        std::snprintf(buf, sizeof(buf), "Mean Frame Time:  %.3f ms", meanMs);  Emit(buf);
        std::snprintf(buf, sizeof(buf), "Median Frame Time:%.3f ms", medianMs); Emit(buf);
        std::snprintf(buf, sizeof(buf), "99th Pct Time:    %.3f ms", p99Ms);   Emit(buf);
        std::snprintf(buf, sizeof(buf), "Validation Errors:%u", host.renderer.ValidationErrorCount()); Emit(buf);
        Emit("Frame CSV:        " + csvPath);
        Emit("======================================================================");
    }

    host.renderer.Shutdown();
    if (host.hwnd) DestroyWindow(host.hwnd);
    return 0;
}

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
    return main(__argc, __argv);
}
