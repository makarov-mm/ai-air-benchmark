#include "app/Win32App.h"
#include "assets/ImageWriter.h"

#include <cstdio>
#include <cmath>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <numeric>

namespace bw {

namespace {

// IBM PC AT Set-1 Physical Hardware Scan Codes (layout-independent)
constexpr uint32_t kScanEsc   = 0x01;
constexpr uint32_t kScanTab   = 0x0F;
constexpr uint32_t kScanQ     = 0x10;
constexpr uint32_t kScanW     = 0x11;
constexpr uint32_t kScanE     = 0x12;
constexpr uint32_t kScanR     = 0x13;
constexpr uint32_t kScanEnter = 0x1C;
constexpr uint32_t kScanA     = 0x1E;
constexpr uint32_t kScanS     = 0x1F;
constexpr uint32_t kScanD     = 0x20;
constexpr uint32_t kScanF     = 0x21;
constexpr uint32_t kScanG     = 0x22;
constexpr uint32_t kScanH     = 0x23;
constexpr uint32_t kScanC     = 0x2E;
constexpr uint32_t kScanV     = 0x2F;
constexpr uint32_t kScanB     = 0x30;
constexpr uint32_t kScanSpace = 0x39;
constexpr uint32_t kScanF2    = 0x3C;
constexpr uint32_t kScanF3    = 0x3D;
constexpr uint32_t kScanF4    = 0x3E;
constexpr uint32_t kScanUp    = 0x48;
constexpr uint32_t kScanDown  = 0x50;

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto* cs = reinterpret_cast<CREATESTRUCTW*>(lParam);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
    }
    auto* app = reinterpret_cast<Win32App*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (app) {
        return app->HandleMessage(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int needed = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), needed, nullptr, nullptr);
    return out;
}

} // namespace

Win32App::~Win32App() {
    m_renderer.Shutdown(m_vk);
    m_vk.Shutdown();
}

void Win32App::ResolveExecutablePaths() {
    wchar_t modulePath[MAX_PATH * 2] = {};
    DWORD len = GetModuleFileNameW(nullptr, modulePath, static_cast<DWORD>(sizeof(modulePath) / sizeof(modulePath[0])));
    std::filesystem::path exeFsPath(std::wstring(modulePath, len));
    std::filesystem::path dir = exeFsPath.parent_path();
    m_exeDir = WideToUtf8(dir.wstring());
    m_shaderDir = WideToUtf8((dir / L"shaders").wstring());
}

void Win32App::ClearHeldInputs() {
    m_heldInput = PlayerInputState{};
}

void Win32App::HandlePhysicalScanCodeKey(uint32_t scanCode, bool isExtended, bool isDown, bool wasDown) {
    (void)isExtended;
    const bool firstPress = isDown && !wasDown;

    // Function & overlay toggles work anytime
    if (firstPress) {
        if (scanCode == kScanF2) {
            m_cleanCaptureModeF2 = !m_cleanCaptureModeF2;
            return;
        }
        if (scanCode == kScanF3) {
            m_showDiagnosticsF3 = !m_showDiagnosticsF3;
            return;
        }
        if (scanCode == kScanF4) {
            m_renderer.CycleQualityPreset(m_vk);
            return;
        }
        if (scanCode == kScanH) {
            m_showControlsHelpH = !m_showControlsHelpH;
            return;
        }
        if (scanCode == kScanEsc) {
            if (m_config.benchmarkMode || m_config.capturesMode) {
                m_running = false;
                return;
            }
            // Do not open pause menu on READY or Results screens unless desired; Esc toggles pause cleanly
            if (m_sim.IsPaused()) {
                m_sim.SetPaused(false);
            } else {
                ClearHeldInputs();
                m_sim.SetPaused(true);
                m_sim.SetPauseMenuIndex(0);
            }
            return;
        }
    }

    // Pause menu navigation (Up / Down and Enter)
    if (m_sim.IsPaused()) {
        if (firstPress) {
            if (scanCode == kScanUp) {
                m_sim.SetPauseMenuIndex((m_sim.GetPauseMenuIndex() + 2) % 3);
            } else if (scanCode == kScanDown) {
                m_sim.SetPauseMenuIndex((m_sim.GetPauseMenuIndex() + 1) % 3);
            } else if (scanCode == kScanEnter) {
                int sel = m_sim.GetPauseMenuIndex();
                if (sel == 0) {
                    m_sim.SetPaused(false);
                } else if (sel == 1) {
                    m_sim.RestartMission();
                    m_renderer.NotifyMissionRestart();
                } else if (sel == 2) {
                    m_running = false;
                }
            }
        }
        return;
    }

    // Continuous flight & weapon controls
    switch (scanCode) {
        case kScanW:     m_heldInput.throttleUp   = isDown; break;
        case kScanS:     m_heldInput.throttleDown = isDown; break;
        case kScanUp:    m_heldInput.pitchDown    = isDown; break; // Up arrow: pitch nose down
        case kScanDown:  m_heldInput.pitchUp      = isDown; break; // Down arrow: pull nose up
        case kScanA:     m_heldInput.rollLeft     = isDown; break;
        case kScanD:     m_heldInput.rollRight    = isDown; break;
        case kScanQ:     m_heldInput.yawLeft      = isDown; break;
        case kScanE:     m_heldInput.yawRight     = isDown; break;
        case kScanB:     m_heldInput.wheelBrakes  = isDown; break;
        case kScanSpace: m_heldInput.fireGuns     = isDown; break;
        case kScanV:     m_heldInput.holdLookBack = isDown; break;
        default: break;
    }

    // One-shot action presses
    if (firstPress) {
        switch (scanCode) {
            case kScanEnter:
                if (m_sim.GetPhase() == MissionPhase::MissionComplete ||
                    m_sim.GetPhase() == MissionPhase::MissionFailed) {
                    m_renderer.NotifyMissionRestart();
                }
                m_edgeInput.pressEnter = true;
                break;
            case kScanG:     m_edgeInput.pressGear         = true; break;
            case kScanF:     m_edgeInput.pressFlaps        = true; break;
            case kScanR:     m_edgeInput.pressRocket       = true; break;
            case kScanTab:   m_edgeInput.pressCycleTarget  = true; break;
            case kScanC:     m_edgeInput.pressToggleCamera = true; break;
            default: break;
        }
    }
}

LRESULT Win32App::HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CLOSE:
        case WM_DESTROY:
            m_running = false;
            PostQuitMessage(0);
            return 0;

        case WM_GETMINMAXINFO: {
            // Allow tall portrait windows (e.g. --width 1080 --height 1920) even on 1080p landscape monitors!
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lParam);
            mmi->ptMaxTrackSize.x = 4096;
            mmi->ptMaxTrackSize.y = 4096;
            mmi->ptMaxSize.x = 4096;
            mmi->ptMaxSize.y = 4096;
            return 0;
        }

        case WM_SIZE: {
            uint32_t nw = LOWORD(lParam);
            uint32_t nh = HIWORD(lParam);
            if (wParam == SIZE_MINIMIZED || nw == 0 || nh == 0) {
                m_minimized = true;
            } else {
                m_minimized = false;
                if (nw != m_clientWidth || nh != m_clientHeight) {
                    m_clientWidth = nw;
                    m_clientHeight = nh;
                    m_pendingResize = true;
                }
            }
            return 0;
        }

        case WM_KILLFOCUS:
        case WM_ACTIVATE: {
            bool lostFocus = (msg == WM_KILLFOCUS) || (LOWORD(wParam) == WA_INACTIVE);
            if (lostFocus) {
                ClearHeldInputs();
                // Pause automatically on focus loss in normal interactive play
                if (!m_config.benchmarkMode && !m_config.capturesMode && m_config.gameplayCapturesDir.empty() &&
                    m_sim.GetPhase() != MissionPhase::Ready &&
                    m_sim.GetPhase() != MissionPhase::MissionComplete &&
                    m_sim.GetPhase() != MissionPhase::MissionFailed) {
                    m_sim.SetPaused(true);
                }
            }
            return 0;
        }

        case WM_KEYDOWN:
        case WM_SYSKEYDOWN: {
            uint32_t scanCode = (static_cast<uint32_t>(lParam) >> 16u) & 0xFFu;
            bool extended = ((static_cast<uint32_t>(lParam) >> 24u) & 1u) != 0u;
            bool wasDown  = ((static_cast<uint32_t>(lParam) >> 30u) & 1u) != 0u;
            HandlePhysicalScanCodeKey(scanCode, extended, true, wasDown);
            return 0;
        }

        case WM_KEYUP:
        case WM_SYSKEYUP: {
            uint32_t scanCode = (static_cast<uint32_t>(lParam) >> 16u) & 0xFFu;
            bool extended = ((static_cast<uint32_t>(lParam) >> 24u) & 1u) != 0u;
            HandlePhysicalScanCodeKey(scanCode, extended, false, true);
            return 0;
        }

        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void Win32App::SaveCapturedFrame(uint32_t swapchainImageIndex, const std::string& basePathNoExt) {
    std::vector<uint8_t> pixels;
    bool isBgra = false;
    if (!m_vk.ReadbackSwapchainImage(swapchainImageIndex, pixels, isBgra)) {
        std::fprintf(stderr, "[CAPTURE ERROR] Failed to read back swapchain image for %s\n", basePathNoExt.c_str());
        return;
    }
    VkExtent2D ext = m_vk.GetSwapchainExtent();
    WriteBmp24(basePathNoExt + ".bmp", static_cast<int>(ext.width), static_cast<int>(ext.height), pixels.data(), isBgra);
    WritePngUncompressed(basePathNoExt + ".png", static_cast<int>(ext.width), static_cast<int>(ext.height), pixels.data(), isBgra);
    std::printf("[CAPTURE] Saved %ux%u frame to %s.bmp\n", ext.width, ext.height, basePathNoExt.c_str());
}

void Win32App::WriteBenchmarkReports(const std::vector<double>& frameDurationsMs) const {
    if (frameDurationsMs.empty()) return;

    const std::string csvPath = m_exeDir + "/benchmark_frames.csv";
    const std::string summaryPath = m_exeDir + "/benchmark_summary.txt";

    {
        std::ofstream csv(csvPath, std::ios::trunc);
        if (csv.is_open()) {
            csv << "frame_index,frame_duration_ms\n";
            for (size_t i = 0; i < frameDurationsMs.size(); ++i) {
                char line[64];
                std::snprintf(line, sizeof(line), "%zu,%.4f\n", i, frameDurationsMs[i]);
                csv << line;
            }
        }
    }

    std::vector<double> sorted = frameDurationsMs;
    std::sort(sorted.begin(), sorted.end());

    double totalMs = std::accumulate(frameDurationsMs.begin(), frameDurationsMs.end(), 0.0);
    double meanFrameMs = totalMs / static_cast<double>(frameDurationsMs.size());
    double meanFps = (totalMs > 0.0) ? (static_cast<double>(frameDurationsMs.size()) * 1000.0 / totalMs) : 0.0;
    double medianMs = sorted[sorted.size() / 2];
    size_t idx99 = std::min(sorted.size() - 1, static_cast<size_t>(std::ceil(static_cast<double>(sorted.size()) * 0.99)) - 1);
    double p99Ms = sorted[idx99];

    VkExtent2D ext = m_vk.GetSwapchainExtent();
    const char* qNames[3] = {"Low", "Medium", "High (Default)"};

    char report[1024];
    std::snprintf(
        report, sizeof(report),
        "=== BREAKWATER 60-Second Standardized Graphics Benchmark ===\n"
        "GPU: %s\n"
        "Resolution: %u x %u\n"
        "Presentation Mode: %s\n"
        "Quality Preset: %s\n"
        "Fixed Seed: %u\n"
        "Total Timed Frames: %zu\n"
        "Total Timed Elapsed Sec: %.3f s\n"
        "Mean FPS: %.2f FPS\n"
        "Mean Frame Time: %.3f ms\n"
        "Median Frame Time: %.3f ms\n"
        "99th Percentile Frame Time: %.3f ms\n"
        "CSV Frame Log: %s\n",
        m_vk.GetGpuName().c_str(),
        ext.width, ext.height,
        m_vk.GetPresentModeName(),
        qNames[std::clamp(m_renderer.GetQualityPreset(), 0, 2)],
        kFixedWorldSeed,
        frameDurationsMs.size(),
        totalMs / 1000.0,
        meanFps,
        meanFrameMs,
        medianMs,
        p99Ms,
        csvPath.c_str());

    std::printf("\n%s\n", report);
    std::ofstream sumOut(summaryPath, std::ios::trunc);
    if (sumOut.is_open()) {
        sumOut << report;
    }
}

int Win32App::Run(const AppConfig& config) {
    m_config = config;
    m_cleanCaptureModeF2 = config.startCleanHudF2;
    m_showDiagnosticsF3 = config.startDiagnosticsF3;

    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    ResolveExecutablePaths();
    m_sim.SetBestScoreFilePath(m_exeDir + "/best_score.txt");

    if (!m_config.recordInputPath.empty()) {
        m_sim.StartRecordingInputs();
    }
    if (!m_config.replayInputPath.empty()) {
        if (!m_sim.LoadReplayInputs(m_config.replayInputPath)) {
            std::fprintf(stderr, "[ERROR] Failed to load input replay file: %s\n", m_config.replayInputPath.c_str());
            return 2;
        }
    }

    m_clientWidth = m_config.width;
    m_clientHeight = m_config.height;

    HINSTANCE hInst = GetModuleHandleW(nullptr);
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"BreakwaterVulkanWindowClass";
    RegisterClassExW(&wc);

    // Use borderless popup if requested resolution matches or exceeds desktop monitor height so exact client pixels are guaranteed!
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    bool usePopupForExactOversize = m_config.explicitDimensions &&
        (static_cast<int>(m_clientWidth) >= screenW || static_cast<int>(m_clientHeight) >= screenH);

    DWORD style = usePopupForExactOversize ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    RECT wr{0, 0, static_cast<LONG>(m_clientWidth), static_cast<LONG>(m_clientHeight)};
    AdjustWindowRectEx(&wr, style, FALSE, 0);

    int winW = wr.right - wr.left;
    int winH = wr.bottom - wr.top;
    int posX = usePopupForExactOversize ? 0 : std::max(0, (screenW - winW) / 2);
    int posY = usePopupForExactOversize ? 0 : std::max(0, (screenH - winH) / 2);

    m_hwnd = CreateWindowExW(
        0,
        wc.lpszClassName,
        L"BREAKWATER - Harbor Patrol",
        style,
        posX, posY, winW, winH,
        nullptr, nullptr, hInst, this);

    if (!m_hwnd) {
        DWORD errCode = GetLastError();
        std::fprintf(stderr, "[WIN32 ERROR] CreateWindowExW failed with numeric error code %lu.\n", static_cast<unsigned long>(errCode));
        return 3;
    }

    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);

    std::string initErr;
    bool uncapped = m_config.benchmarkMode || m_config.capturesMode || !m_config.gameplayCapturesDir.empty();
    if (!m_vk.Initialize(m_hwnd, m_clientWidth, m_clientHeight, uncapped, initErr)) {
        std::fprintf(stderr, "[VULKAN ERROR] %s\n", initErr.c_str());
        MessageBoxA(m_hwnd, initErr.c_str(), "BREAKWATER - Vulkan Initialization Error", MB_ICONERROR | MB_OK);
        return 4;
    }

    if (!m_renderer.Initialize(m_vk, m_sim.GetWorld(), m_shaderDir, initErr)) {
        std::fprintf(stderr, "[RENDERER ERROR] %s\n", initErr.c_str());
        MessageBoxA(m_hwnd, initErr.c_str(), "BREAKWATER - Renderer Error", MB_ICONERROR | MB_OK);
        return 5;
    }

    if (m_config.benchmarkMode || m_config.capturesMode) {
        m_benchmarkDirector.Initialize(m_sim);
    }

    // High-resolution QPC timer
    LARGE_INTEGER qpcFreq{}, qpcPrev{};
    QueryPerformanceFrequency(&qpcFreq);
    QueryPerformanceCounter(&qpcPrev);
    const double invFreq = 1.0 / static_cast<double>(qpcFreq.QuadPart);

    // Benchmark & Capture tracking
    double benchmarkElapsedSec = -BenchmarkDirector::kWarmupDurationSec;
    LARGE_INTEGER benchMeasureStartQpc{};
    bool benchTimerStarted = false;
    std::vector<double> benchmarkFrameTimesMs;
    if (m_config.benchmarkMode) {
        benchmarkFrameTimesMs.reserve(16384);
    }

    static constexpr int kCaptureTimestampsSec[10] = {2, 9, 16, 25, 34, 41, 46, 51, 55, 59};
    size_t nextCaptureIdx = 0;
    std::string capturesDir = m_exeDir + "/captures";
    if (m_config.capturesMode) {
        std::filesystem::create_directories(capturesDir);
    }
    if (!m_config.gameplayCapturesDir.empty()) {
        std::filesystem::create_directories(m_config.gameplayCapturesDir);
    }
    bool capRunwayReady = false;
    bool capTakeoffFlight = false;
    bool capWave1Combat = false;
    bool capCowlingView = false;
    bool capWave2Intercept = false;
    bool capLandingApproach = false;
    bool capLandingRollout = false;
    bool capMissionComplete = false;
    int lifecycleStage = 0;

    float smoothedFps = 60.0f;
    float smoothedCpuMs = 16.6f;
    float lastGpuMs = -1.0f;
    double totalRunSec = 0.0;

    while (m_running) {
        MSG msg{};
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                m_running = false;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!m_running) break;

        if (m_minimized) {
            if (m_config.verifyWindowLifecycle && lifecycleStage == 3) {
                Sleep(120);
                ShowWindow(m_hwnd, SW_RESTORE);
                std::printf("[LIFECYCLE] Window restored from minimized state.\n");
                lifecycleStage = 4;
            } else {
                Sleep(10);
            }
            QueryPerformanceCounter(&qpcPrev);
            continue;
        }

        if (m_pendingResize) {
            m_pendingResize = false;
            std::string resizeErr;
            if (!m_vk.RecreateSwapchain(m_clientWidth, m_clientHeight, resizeErr) ||
                !m_renderer.OnResize(m_vk, resizeErr)) {
                std::fprintf(stderr, "[RESIZE ERROR] %s\n", resizeErr.c_str());
                return 6;
            }
            QueryPerformanceCounter(&qpcPrev);
        }

        LARGE_INTEGER qpcNow{};
        QueryPerformanceCounter(&qpcNow);
        double rawDtSec = static_cast<double>(qpcNow.QuadPart - qpcPrev.QuadPart) * invFreq;
        qpcPrev = qpcNow;

        float frameDt = static_cast<float>(std::clamp(rawDtSec, 0.0001, 0.25));
        totalRunSec += frameDt;
        float instCpuMs = static_cast<float>(rawDtSec * 1000.0);
        smoothedCpuMs = Lerp(smoothedCpuMs, instCpuMs, 0.10f);
        smoothedFps   = (smoothedCpuMs > 0.01f) ? (1000.0f / smoothedCpuMs) : 0.0f;

        VkExtent2D scExt = m_vk.GetSwapchainExtent();
        if (scExt.width == 0 || scExt.height == 0) {
            Sleep(10);
            continue;
        }
        float aspect = static_cast<float>(scExt.width) / static_cast<float>(scExt.height);

        // Update Simulation or Benchmark / Captures Scene
        bool doCaptureThisFrame = false;
        std::string captureBaseName;

        if (m_config.benchmarkMode) {
            if (!benchTimerStarted) {
                benchmarkElapsedSec += rawDtSec;
                if (benchmarkElapsedSec >= 0.0) {
                    benchTimerStarted = true;
                    QueryPerformanceCounter(&benchMeasureStartQpc);
                    benchmarkElapsedSec = 0.0;
                }
            } else {
                // Benchmark time strictly uses elapsed real wall-clock time!
                double realBenchmarkElapsed = static_cast<double>(qpcNow.QuadPart - benchMeasureStartQpc.QuadPart) * invFreq;
                double frameMeasuredMs = rawDtSec * 1000.0;
                benchmarkFrameTimesMs.push_back(frameMeasuredMs);
                benchmarkElapsedSec = realBenchmarkElapsed;
            }

            m_benchmarkDirector.UpdateToTime(m_sim, static_cast<float>(benchmarkElapsedSec), frameDt, aspect);
            if (benchTimerStarted && benchmarkElapsedSec >= BenchmarkDirector::kMeasuredDurationSec) {
                m_running = false;
            }
        } else if (m_config.capturesMode) {
            // Step at crisp 60 Hz increments so physics/particles/clouds evolve identically and capture exact target timestamps
            const double stepSec = 1.0 / 60.0;
            benchmarkElapsedSec += stepSec;
            m_benchmarkDirector.UpdateToTime(m_sim, static_cast<float>(benchmarkElapsedSec), static_cast<float>(stepSec), aspect);

            if (nextCaptureIdx < 10 && benchmarkElapsedSec >= static_cast<double>(kCaptureTimestampsSec[nextCaptureIdx])) {
                char nameBuf[128];
                std::snprintf(nameBuf, sizeof(nameBuf), "%s/benchmark_%02ds", capturesDir.c_str(), kCaptureTimestampsSec[nextCaptureIdx]);
                captureBaseName = nameBuf;
                doCaptureThisFrame = true;
                nextCaptureIdx++;
            }
            if (nextCaptureIdx >= 10 && benchmarkElapsedSec >= 59.5) {
                m_running = false;
            }
        } else {
            // Normal Interactive Play / Deterministic Input Replay
            PlayerInputState combined = m_heldInput;
            combined.pressEnter        = m_edgeInput.pressEnter;
            combined.pressGear         = m_edgeInput.pressGear;
            combined.pressFlaps        = m_edgeInput.pressFlaps;
            combined.pressRocket       = m_edgeInput.pressRocket;
            combined.pressCycleTarget  = m_edgeInput.pressCycleTarget;
            combined.pressToggleCamera = m_edgeInput.pressToggleCamera;
            m_edgeInput = PlayerInputState{};

            // During automated gameplay capture inspection, step at 1/60s so screenshots occur at reproducible moments
            float simStepDt = (!m_config.gameplayCapturesDir.empty() && m_sim.IsReplayingInputs()) ? (1.0f / 60.0f) : frameDt;
            m_sim.UpdateFrame(simStepDt, combined, aspect);

            if (!m_config.gameplayCapturesDir.empty()) {
                const AircraftState& pl = m_sim.GetPlayer();
                GeoPos plGeo = WorldToGeo(pl.position);
                auto triggerMilestone = [&](bool& flag, const char* tag) {
                    if (!flag && !doCaptureThisFrame) {
                        flag = true;
                        char nameBuf[256];
                        std::snprintf(nameBuf, sizeof(nameBuf), "%s/%s_t%03ds",
                                      m_config.gameplayCapturesDir.c_str(),
                                      tag,
                                      static_cast<int>(m_sim.GetSimTimeSec()));
                        captureBaseName = nameBuf;
                        doCaptureThisFrame = true;
                    }
                };

                if (m_sim.GetPhase() == MissionPhase::Ready && m_sim.GetSimTimeSec() >= 0.4f) {
                    triggerMilestone(capRunwayReady, "01_runway_ready");
                }
                if (!pl.weightOnWheels && pl.altitudeM > 55.0f && m_sim.GetSimTimeSec() >= 15.0f) {
                    triggerMilestone(capTakeoffFlight, "02_airborne_flight");
                }
                if (m_sim.GetPhase() == MissionPhase::ClearChannel && (combined.fireGuns || m_sim.GetEnemiesDestroyed() >= 1)) {
                    triggerMilestone(capWave1Combat, "03_wave1_combat");
                }
                if (m_sim.GetCamera().GetPrimaryMode() == CameraMode::Cowling) {
                    triggerMilestone(capCowlingView, "04_cowling_camera");
                }
                if (m_sim.GetPhase() == MissionPhase::InterceptStrike && (combined.fireGuns || combined.pressRocket || m_sim.GetEnemiesDestroyed() >= 3)) {
                    triggerMilestone(capWave2Intercept, "05_wave2_combat");
                }
                if (m_sim.GetPhase() == MissionPhase::ReturnToBase && !pl.weightOnWheels && pl.altitudeM < 95.0f && std::fabs(plGeo.north) < 1500.0f) {
                    triggerMilestone(capLandingApproach, "06_landing_approach");
                }
                if (m_sim.GetPhase() == MissionPhase::ReturnToBase && pl.weightOnWheels && pl.mainWheelsOnRunway) {
                    triggerMilestone(capLandingRollout, "07_runway_touchdown");
                }
                if (m_sim.GetPhase() == MissionPhase::MissionComplete) {
                    triggerMilestone(capMissionComplete, "08_mission_complete");
                }
            }

            if (m_config.verifyWindowLifecycle) {
                if (lifecycleStage == 0 && totalRunSec > 0.35) {
                    m_edgeInput.pressEnter = true;
                    m_heldInput.throttleUp = true;
                    std::printf("[LIFECYCLE] Started mission from READY.\n");
                    lifecycleStage = 1;
                } else if (lifecycleStage == 1 && totalRunSec > 0.75) {
                    m_edgeInput.pressToggleCamera = true;
                    m_heldInput.holdLookBack = true;
                    m_sim.SetPaused(true);
                    std::printf("[LIFECYCLE] Toggled camera, rear look, and paused simulation (paused=%d).\n", m_sim.IsPaused() ? 1 : 0);
                    lifecycleStage = 2;
                } else if (lifecycleStage == 2 && totalRunSec > 1.05) {
                    m_sim.SetPaused(false);
                    m_heldInput.holdLookBack = false;
                    m_edgeInput.pressToggleCamera = true;
                    std::printf("[LIFECYCLE] Resumed simulation and minimizing window...\n");
                    lifecycleStage = 3;
                    ShowWindow(m_hwnd, SW_MINIMIZE);
                } else if (lifecycleStage == 4 && totalRunSec > 1.45) {
                    RECT rc{0, 0, 1280, 720};
                    AdjustWindowRectEx(&rc, GetWindowLong(m_hwnd, GWL_STYLE), FALSE, 0);
                    SetWindowPos(m_hwnd, nullptr, 40, 40, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER);
                    std::printf("[LIFECYCLE] Resized client area to 1280x720.\n");
                    lifecycleStage = 5;
                } else if (lifecycleStage == 5 && totalRunSec > 1.95) {
                    RECT rc{0, 0, 1600, 900};
                    AdjustWindowRectEx(&rc, GetWindowLong(m_hwnd, GWL_STYLE), FALSE, 0);
                    SetWindowPos(m_hwnd, nullptr, 40, 40, rc.right - rc.left, rc.bottom - rc.top, SWP_NOZORDER);
                    m_sim.RestartMission();
                    std::printf("[LIFECYCLE] Resized client area to 1600x900 and restarted mission (phase=%d).\n", static_cast<int>(m_sim.GetPhase()));
                    lifecycleStage = 6;
                } else if (lifecycleStage == 6 && totalRunSec > 2.50) {
                    std::printf("[LIFECYCLE] Completed resize/minimize/restore/pause/camera/restart/exit checks cleanly.\n");
                    m_running = false;
                }
            }

            if (m_config.maxRunDurationSec > 0.0f && m_sim.GetSimTimeSec() >= m_config.maxRunDurationSec) {
                m_running = false;
            }
            if (!m_config.gameplayCapturesDir.empty() && capMissionComplete && m_config.maxRunDurationSec <= 0.0f) {
                m_running = false;
            }
        }

        // Render Frame through Vulkan 1.3
        uint32_t swapchainImgIdx = 0;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        if (!m_vk.BeginFrame(swapchainImgIdx, cmd, lastGpuMs)) {
            m_pendingResize = true;
            continue;
        }

        m_renderer.RenderFrame(
            m_vk, cmd, swapchainImgIdx, m_sim,
            m_cleanCaptureModeF2, m_showControlsHelpH, m_showDiagnosticsF3,
            m_config.benchmarkMode || m_config.capturesMode,
            static_cast<float>(benchmarkElapsedSec),
            frameDt, smoothedFps, smoothedCpuMs, lastGpuMs);

        bool needsRecreate = false;
        m_vk.EndFrameAndPresent(swapchainImgIdx, cmd, needsRecreate);
        if (needsRecreate) {
            m_pendingResize = true;
        }

        if (doCaptureThisFrame) {
            SaveCapturedFrame(swapchainImgIdx, captureBaseName);
            // Reset QPC delta after screenshot disk write so frame pacing stays smooth
            QueryPerformanceCounter(&qpcPrev);
        }
    }

    if (m_config.benchmarkMode) {
        WriteBenchmarkReports(benchmarkFrameTimesMs);
    }
    if (!m_config.recordInputPath.empty()) {
        m_sim.SaveRecordedInputs(m_config.recordInputPath);
        std::printf("[RECORD] Saved input recording to %s\n", m_config.recordInputPath.c_str());
    }

    if (m_vk.ValidationLayersActive()) {
        std::printf("[VULKAN] Validation layers active; total validation errors: %llu\n",
                    static_cast<unsigned long long>(m_vk.GetValidationErrorCount()));
    }

    return 0;
}

} // namespace bw
