// BREAKWATER - platform layer interface: window, physical-key input, timing and paths.
// The only implementation is Win32 (src/platform/win32_platform.cpp).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace bw {

// Physical keys, identified by scan code so that the layout of the keyboard does not matter.
enum KeyCode : int {
    Key_Unknown = 0,
    Key_W, Key_S, Key_A, Key_D, Key_Q, Key_E, Key_B, Key_G, Key_F, Key_R, Key_C, Key_V, Key_H,
    Key_Space, Key_Tab, Key_Enter, Key_Escape, Key_Up, Key_Down, Key_Left, Key_Right, Key_F2, Key_F3,
    Key_Count
};

struct PlatformEvent {
    enum Type { KeyDown, KeyUp, Resize, FocusLost, FocusGained, Minimized, Restored, Close } type = Close;
    KeyCode key = Key_Unknown;
    bool repeat = false;
    int width = 0, height = 0;
};

struct WindowDesc {
    const char* title = "BREAKWATER";
    int clientWidth = 1280;
    int clientHeight = 720;
};

bool platformCreateWindow(const WindowDesc& desc);
void platformDestroyWindow();
// Collects pending window and keyboard events (non-blocking).
void platformPumpEvents(std::vector<PlatformEvent>& out);
void platformClientSize(int& width, int& height);
bool platformSetClientSize(int width, int height);
void platformMinimize();
void platformRestore();
bool platformIsMinimized();
// True while the game window is the foreground window (the one that receives keyboard input).
bool platformIsForeground();
// Self-test only: sends one key event with a hardware scan code through the operating system's input
// queue, the way a physical keyboard does. Does nothing and returns false unless the game window is the
// foreground window, so that no key ever reaches another application.
bool platformInjectKey(unsigned scanCode, bool extended, bool down);
void* platformWindowHandle();   // HWND
void* platformModuleHandle();   // HINSTANCE
// High resolution monotonic time in seconds.
double platformTime();
void platformSleepMs(int ms);
// Processor time this process has used so far, all threads, user and kernel mode, in seconds (0 if unknown).
double platformProcessCpuSeconds();
// Directory that contains the executable, with a trailing separator (UTF-8).
std::string platformExecutableDir();
// Command line arguments as UTF-8 strings; the first entry is the program name.
std::vector<std::string> platformCommandLine();
// A program built for the window subsystem has no console of its own: when it was started from a
// command prompt or a batch file, connect the standard output to that console so that reports are visible.
void platformAttachParentConsole();
// Describes the last system error in English, keeping the numeric code.
std::string platformLastErrorText();
// Operating system and CPU summary for reports.
std::string platformSystemSummary();

} // namespace bw
