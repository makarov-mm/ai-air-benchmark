// BREAKWATER - Win32 implementation of the platform layer (window, input, timing, files).
// Win32 is used only for the window, input, timing and system services; every pixel is drawn by Vulkan.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shellapi.h>

#include <cstdio>

#include "core/util.h"
#include "platform/platform.h"

namespace bw {

namespace {

HWND g_hwnd = nullptr;
HINSTANCE g_instance = nullptr;
std::vector<PlatformEvent>* g_events = nullptr;
std::vector<PlatformEvent> g_pending;
bool g_minimized = false;
LARGE_INTEGER g_freq{};
LARGE_INTEGER g_start{};
const wchar_t* kClassName = L"BreakwaterWindowClass";

void pushEvent(const PlatformEvent& e) {
    if (g_events) g_events->push_back(e);
    else g_pending.push_back(e);
}

// Maps a hardware scan code (set 1) to a game key. 'extended' distinguishes the arrow cluster.
KeyCode keyFromScanCode(unsigned scan, bool extended) {
    if (extended) {
        switch (scan) {
            case 0x48: return Key_Up;
            case 0x50: return Key_Down;
            case 0x4B: return Key_Left;
            case 0x4D: return Key_Right;
            case 0x1C: return Key_Enter; // keypad Enter
            default: return Key_Unknown;
        }
    }
    switch (scan) {
        case 0x11: return Key_W;
        case 0x1F: return Key_S;
        case 0x1E: return Key_A;
        case 0x20: return Key_D;
        case 0x10: return Key_Q;
        case 0x12: return Key_E;
        case 0x30: return Key_B;
        case 0x22: return Key_G;
        case 0x21: return Key_F;
        case 0x13: return Key_R;
        case 0x2E: return Key_C;
        case 0x2F: return Key_V;
        case 0x23: return Key_H;
        case 0x39: return Key_Space;
        case 0x0F: return Key_Tab;
        case 0x1C: return Key_Enter;
        case 0x01: return Key_Escape;
        case 0x3C: return Key_F2;
        case 0x3D: return Key_F3;
        case 0x48: return Key_Up;    // numeric keypad with NumLock off
        case 0x50: return Key_Down;
        case 0x4B: return Key_Left;
        case 0x4D: return Key_Right;
        default: return Key_Unknown;
    }
}

// Fallback for key messages that carry no scan code (some remote-control and accessibility tools inject
// only a virtual-key code). A physical keyboard always reports a scan code and never takes this path.
KeyCode keyFromVirtualKey(unsigned vk) {
    switch (vk) {
        case 0x57: return Key_W;
        case 0x53: return Key_S;
        case 0x41: return Key_A;
        case 0x44: return Key_D;
        case 0x51: return Key_Q;
        case 0x45: return Key_E;
        case 0x42: return Key_B;
        case 0x47: return Key_G;
        case 0x46: return Key_F;
        case 0x52: return Key_R;
        case 0x43: return Key_C;
        case 0x56: return Key_V;
        case 0x48: return Key_H;
        case 0x20: return Key_Space;
        case 0x09: return Key_Tab;
        case 0x0D: return Key_Enter;
        case 0x1B: return Key_Escape;
        case 0x71: return Key_F2;
        case 0x72: return Key_F3;
        case 0x26: return Key_Up;
        case 0x28: return Key_Down;
        case 0x25: return Key_Left;
        case 0x27: return Key_Right;
        default: return Key_Unknown;
    }
}

LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
    switch (msg) {
        case WM_CLOSE: {
            PlatformEvent e;
            e.type = PlatformEvent::Close;
            pushEvent(e);
            return 0;
        }
        case WM_DESTROY:
            return 0;
        case WM_SIZE: {
            PlatformEvent e;
            if (wparam == SIZE_MINIMIZED) {
                g_minimized = true;
                e.type = PlatformEvent::Minimized;
                pushEvent(e);
            } else {
                if (g_minimized) {
                    g_minimized = false;
                    PlatformEvent r;
                    r.type = PlatformEvent::Restored;
                    pushEvent(r);
                }
                e.type = PlatformEvent::Resize;
                e.width = static_cast<int>(LOWORD(lparam));
                e.height = static_cast<int>(HIWORD(lparam));
                pushEvent(e);
            }
            return 0;
        }
        case WM_KILLFOCUS: {
            PlatformEvent e;
            e.type = PlatformEvent::FocusLost;
            pushEvent(e);
            return 0;
        }
        case WM_SETFOCUS: {
            PlatformEvent e;
            e.type = PlatformEvent::FocusGained;
            pushEvent(e);
            return 0;
        }
        case WM_SYSKEYDOWN:
        case WM_KEYDOWN:
        case WM_SYSKEYUP:
        case WM_KEYUP: {
            unsigned scan = static_cast<unsigned>((lparam >> 16) & 0xFF);
            bool extended = ((lparam >> 24) & 1) != 0;
            bool down = (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN);
            KeyCode key = scan != 0 ? keyFromScanCode(scan, extended) : keyFromVirtualKey(static_cast<unsigned>(wparam));
            if (key != Key_Unknown) {
                PlatformEvent e;
                e.type = down ? PlatformEvent::KeyDown : PlatformEvent::KeyUp;
                e.key = key;
                e.repeat = down && ((lparam >> 30) & 1) != 0;
                pushEvent(e);
            }
            // Let Alt+F4 and the other system keys through; swallow the rest.
            if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) break;
            return 0;
        }
        case WM_ERASEBKGND:
            return 1; // nothing is ever drawn with GDI
        case WM_GETMINMAXINFO: {
            MINMAXINFO* info = reinterpret_cast<MINMAXINFO*>(lparam);
            info->ptMinTrackSize.x = 480;
            info->ptMinTrackSize.y = 360;
            return 0;
        }
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wparam, lparam);
}

} // namespace

bool platformCreateWindow(const WindowDesc& desc) {
    g_instance = GetModuleHandleW(nullptr);
    QueryPerformanceFrequency(&g_freq);
    QueryPerformanceCounter(&g_start);
    // Render at the requested pixel size regardless of the display scaling factor.
    SetProcessDPIAware();

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = windowProc;
    wc.hInstance = g_instance;
    wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512)); // standard arrow
    wc.lpszClassName = kClassName;
    if (!RegisterClassExW(&wc)) {
        logError("Window class registration failed. %s", platformLastErrorText().c_str());
        return false;
    }
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT rect{0, 0, desc.clientWidth, desc.clientHeight};
    AdjustWindowRect(&rect, style, FALSE);
    wchar_t title[128];
    int n = 0;
    for (; desc.title[n] && n < 126; ++n) title[n] = static_cast<wchar_t>(static_cast<unsigned char>(desc.title[n]));
    title[n] = 0;
    g_hwnd = CreateWindowExW(0, kClassName, title, style, CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
                             rect.bottom - rect.top, nullptr, nullptr, g_instance, nullptr);
    if (!g_hwnd) {
        logError("Window creation failed. %s", platformLastErrorText().c_str());
        return false;
    }
    // A window larger than the desktop is clamped by the system; request the exact client size again
    // without the size limit that applies to resizing by the user.
    SetWindowPos(g_hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                 SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
    ShowWindow(g_hwnd, SW_SHOW);
    SetForegroundWindow(g_hwnd);
    SetFocus(g_hwnd);
    return true;
}

void platformDestroyWindow() {
    if (g_hwnd) DestroyWindow(g_hwnd);
    g_hwnd = nullptr;
    UnregisterClassW(kClassName, g_instance);
}

void platformPumpEvents(std::vector<PlatformEvent>& out) {
    for (const PlatformEvent& e : g_pending) out.push_back(e);
    g_pending.clear();
    g_events = &out;
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_events = nullptr;
}

void platformClientSize(int& width, int& height) {
    RECT r{};
    if (g_hwnd && GetClientRect(g_hwnd, &r)) {
        width = static_cast<int>(r.right - r.left);
        height = static_cast<int>(r.bottom - r.top);
    } else {
        width = height = 0;
    }
}

bool platformSetClientSize(int width, int height) {
    if (!g_hwnd) return false;
    RECT rect{0, 0, width, height};
    AdjustWindowRect(&rect, static_cast<DWORD>(GetWindowLongPtrW(g_hwnd, GWL_STYLE)), FALSE);
    return SetWindowPos(g_hwnd, nullptr, 0, 0, rect.right - rect.left, rect.bottom - rect.top,
                        SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING) != 0;
}

void platformMinimize() { if (g_hwnd) ShowWindow(g_hwnd, SW_MINIMIZE); }
void platformRestore() { if (g_hwnd) ShowWindow(g_hwnd, SW_RESTORE); }
bool platformIsMinimized() { return g_minimized || (g_hwnd && IsIconic(g_hwnd)); }
bool platformIsForeground() { return g_hwnd != nullptr && GetForegroundWindow() == g_hwnd; }

bool platformInjectKey(unsigned scanCode, bool extended, bool down) {
    if (!platformIsForeground()) return false;
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wScan = static_cast<WORD>(scanCode);
    in.ki.dwFlags = KEYEVENTF_SCANCODE | (extended ? KEYEVENTF_EXTENDEDKEY : 0u) | (down ? 0u : KEYEVENTF_KEYUP);
    return SendInput(1, &in, sizeof(INPUT)) == 1;
}
void* platformWindowHandle() { return g_hwnd; }
void* platformModuleHandle() { return g_instance; }

double platformTime() {
    if (g_freq.QuadPart == 0) {
        QueryPerformanceFrequency(&g_freq);
        QueryPerformanceCounter(&g_start);
    }
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart - g_start.QuadPart) / static_cast<double>(g_freq.QuadPart);
}

void platformSleepMs(int ms) { Sleep(static_cast<DWORD>(ms < 0 ? 0 : ms)); }

double platformProcessCpuSeconds() {
    FILETIME created{}, exited{}, kernel{}, user{};
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) return 0.0;
    auto ticks = [](const FILETIME& f) { return (static_cast<uint64_t>(f.dwHighDateTime) << 32) | static_cast<uint64_t>(f.dwLowDateTime); };
    return static_cast<double>(ticks(kernel) + ticks(user)) * 1e-7; // FILETIME counts 100 ns units
}

namespace {

std::string utf8FromWide(const wchar_t* text, int length) {
    if (!text || length <= 0) return std::string();
    int bytes = WideCharToMultiByte(CP_UTF8, 0, text, length, nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return std::string();
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, length, out.data(), bytes, nullptr, nullptr);
    return out;
}

} // namespace

std::string platformExecutableDir() {
    std::vector<wchar_t> path(32768);
    DWORD len = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
    if (len == 0 || len >= path.size()) return std::string(".\\");
    std::string s = utf8FromWide(path.data(), static_cast<int>(len));
    size_t pos = s.find_last_of("\\/");
    return pos == std::string::npos ? std::string(".\\") : s.substr(0, pos + 1);
}

std::vector<std::string> platformCommandLine() {
    std::vector<std::string> args;
    int count = 0;
    LPWSTR* wide = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!wide) return args;
    for (int i = 0; i < count; ++i) args.push_back(utf8FromWide(wide[i], lstrlenW(wide[i])));
    LocalFree(wide);
    return args;
}

void platformAttachParentConsole() {
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    bool usable = out != nullptr && out != INVALID_HANDLE_VALUE && GetFileType(out) != FILE_TYPE_UNKNOWN;
    if (usable) return; // already a console, a file or a pipe
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return; // started without a console (for example from Explorer)
    FILE* stream = nullptr;
    if (freopen_s(&stream, "CONOUT$", "w", stdout) != 0) return;
    freopen_s(&stream, "CONOUT$", "w", stderr);
}

std::string platformLastErrorText() {
    DWORD code = GetLastError();
    // The system message would be localized, so only the numeric code is reported with an English label.
    return formatString("Windows error code %lu", static_cast<unsigned long>(code));
}

std::string platformSystemSummary() {
    SYSTEM_INFO si{};
    GetNativeSystemInfo(&si);
    MEMORYSTATUSEX ms{};
    ms.dwLength = sizeof(ms);
    GlobalMemoryStatusEx(&ms);
    // Processor name from the registry (plain ASCII brand string).
    char cpu[128] = "unknown CPU";
    HKEY key;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        DWORD size = sizeof(cpu) - 1, type = 0;
        if (RegQueryValueExA(key, "ProcessorNameString", nullptr, &type, reinterpret_cast<LPBYTE>(cpu), &size) != ERROR_SUCCESS || type != REG_SZ)
            std::snprintf(cpu, sizeof(cpu), "unknown CPU");
        cpu[sizeof(cpu) - 1] = 0;
        RegCloseKey(key);
    }
    char build[64] = "unknown";
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", 0, KEY_READ, &key) == ERROR_SUCCESS) {
        DWORD size = sizeof(build) - 1, type = 0;
        if (RegQueryValueExA(key, "CurrentBuildNumber", nullptr, &type, reinterpret_cast<LPBYTE>(build), &size) != ERROR_SUCCESS || type != REG_SZ)
            std::snprintf(build, sizeof(build), "unknown");
        build[sizeof(build) - 1] = 0;
        RegCloseKey(key);
    }
    return formatString("Windows build %s, %s, %lu logical processors, %.1f GB RAM", build, cpu,
                        static_cast<unsigned long>(si.dwNumberOfProcessors),
                        static_cast<double>(ms.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0));
}

} // namespace bw
