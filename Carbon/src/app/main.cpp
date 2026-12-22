#include "app/Win32App.h"
#include <shellapi.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

namespace {

std::string WideArgToUtf8(const wchar_t* w) {
    if (!w) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (len <= 1) return {};
    std::string out(static_cast<size_t>(len - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), len - 1, nullptr, nullptr);
    return out;
}

void TryAttachParentConsole() {
    if (AttachConsole(ATTACH_PARENT_PROCESS)) {
        FILE* fp = nullptr;
        freopen_s(&fp, "CONOUT$", "w", stdout);
        freopen_s(&fp, "CONOUT$", "w", stderr);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR lpCmdLine, int nCmdShow) {
    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nCmdShow;

    TryAttachParentConsole();

    int argc = 0;
    LPWSTR* argvW = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::string> args;
    if (argvW) {
        for (int i = 0; i < argc; ++i) {
            args.push_back(WideArgToUtf8(argvW[i]));
        }
        LocalFree(argvW);
    }

    bw::AppConfig cfg{};
    for (size_t i = 1; i < args.size(); ++i) {
        const std::string& a = args[i];
        if (a == "--benchmark") {
            cfg.benchmarkMode = true;
        } else if (a == "--captures") {
            cfg.capturesMode = true;
        } else if (a == "--clean-hud") {
            cfg.startCleanHudF2 = true;
        } else if (a == "--diagnostics") {
            cfg.startDiagnosticsF3 = true;
        } else if (a == "--verify-window-lifecycle") {
            cfg.verifyWindowLifecycle = true;
        } else if (a == "--width" && i + 1 < args.size()) {
            cfg.width = static_cast<uint32_t>(std::clamp(std::atoi(args[++i].c_str()), 320, 4096));
            cfg.explicitDimensions = true;
        } else if (a == "--height" && i + 1 < args.size()) {
            cfg.height = static_cast<uint32_t>(std::clamp(std::atoi(args[++i].c_str()), 320, 4096));
            cfg.explicitDimensions = true;
        } else if (a == "--record-input" && i + 1 < args.size()) {
            cfg.recordInputPath = args[++i];
        } else if (a == "--replay-input" && i + 1 < args.size()) {
            cfg.replayInputPath = args[++i];
        } else if (a == "--gameplay-captures" && i + 1 < args.size()) {
            cfg.gameplayCapturesDir = args[++i];
        } else if (a == "--duration" && i + 1 < args.size()) {
            cfg.maxRunDurationSec = static_cast<float>(std::atof(args[++i].c_str()));
        }
    }

    bw::Win32App app;
    int exitCode = app.Run(cfg);
    std::fflush(stdout);
    std::fflush(stderr);
    return exitCode;
}
