#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#include <vector>
#include <cstdint>

#include "core/GameSim.h"
#include "core/BenchmarkScript.h"
#include "render/VulkanContext.h"
#include "render/Renderer.h"

namespace bw {

struct AppConfig {
    uint32_t width = 1920;
    uint32_t height = 1080;
    bool explicitDimensions = false;
    bool benchmarkMode = false;
    bool capturesMode = false;
    bool startCleanHudF2 = false;
    bool startDiagnosticsF3 = false;
    bool verifyWindowLifecycle = false;
    float maxRunDurationSec = 0.0f; // Optional automated replay exit timer
    std::string recordInputPath;
    std::string replayInputPath;
    std::string gameplayCapturesDir; // Optional live-gameplay screenshot output folder
};

class Win32App {
public:
    Win32App() = default;
    ~Win32App();

    int Run(const AppConfig& config);

    LRESULT HandleMessage(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

private:
    void ResolveExecutablePaths();
    void ClearHeldInputs();
    void HandlePhysicalScanCodeKey(uint32_t scanCode, bool isExtended, bool isDown, bool wasDown);
    void WriteBenchmarkReports(const std::vector<double>& frameDurationsMs) const;
    void SaveCapturedFrame(uint32_t swapchainImageIndex, const std::string& basePathNoExt);

    AppConfig m_config{};
    std::string m_exeDir;
    std::string m_shaderDir;

    HWND m_hwnd = nullptr;
    uint32_t m_clientWidth = 1920;
    uint32_t m_clientHeight = 1080;
    bool m_running = true;
    bool m_minimized = false;
    bool m_pendingResize = false;

    bool m_cleanCaptureModeF2 = false;
    bool m_showControlsHelpH = false;
    bool m_showDiagnosticsF3 = false;

    PlayerInputState m_heldInput{};
    PlayerInputState m_edgeInput{};

    VulkanContext m_vk;
    Renderer m_renderer;
    GameSim m_sim;
    BenchmarkDirector m_benchmarkDirector;
};

} // namespace bw
