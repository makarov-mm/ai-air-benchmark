// Win32 window with scan-code keyboard input.
#pragma once

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace bw {

/// Physical keys identified by set 1 scan codes, independent of the keyboard layout. Extended keys add 0x100.
enum class Scan : uint16_t {
    Escape = 0x01, Tab = 0x0F, Q = 0x10, W = 0x11, E = 0x12, R = 0x13, Enter = 0x1C, A = 0x1E, S = 0x1F, D = 0x20, F = 0x21, G = 0x22, H = 0x23,
    C = 0x2E, V = 0x2F, B = 0x30, Space = 0x39, F2 = 0x3C, F3 = 0x3D, F12 = 0x58, KeypadEnter = 0x11C, Up = 0x148, Left = 0x14B, Right = 0x14D, Down = 0x150
};

class Window {
public:
    /// Creates a hidden window whose client area has exactly the requested size when the desktop allows it.
    /// Zero selects 1920 x 1080 or the largest smaller size that fits the desktop.
    bool Create(HINSTANCE instance, int width, int height, std::string& error);
    void Show();
    void Destroy();
    /// Processes pending messages. Returns false after the window was closed.
    bool Pump();
    /// Sleeps until a message arrives or the timeout elapses.
    void Wait(uint32_t milliseconds) const;

    bool Held(Scan key) const { return held_[static_cast<size_t>(key)]; }
    /// Key presses since the last call to EndInput, in order and without auto-repeat.
    const std::vector<Scan>& Presses() const { return presses_; }
    bool Pressed(Scan key) const;
    void EndInput() { presses_.clear(); }
    void ClearKeys();
    /// Hides a resting mouse pointer above the picture while the game is not paused.
    void UpdatePointer(bool flying);

    bool Focused() const { return focused_; }
    bool Minimized() const { return minimized_; }
    /// True once after the window lost the input focus.
    bool ConsumeFocusLoss();
    bool ConsumeResize();
    HWND Handle() const { return window_; }
    HINSTANCE Instance() const { return instance_; }
    int Width() const { return width_; }
    int Height() const { return height_; }
    int RefreshRate() const;

private:
    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam);
    LRESULT Handle(UINT message, WPARAM wparam, LPARAM lparam);

    HWND window_{};
    HINSTANCE instance_{};
    std::array<bool, 0x200> held_{};
    std::vector<Scan> presses_;
    LPARAM mousePosition_{};
    ULONGLONG mouseMoved_{};
    bool pointerHidden_{};
    int width_{}, height_{};
    bool focused_{true}, minimized_{}, focusLost_{}, resized_{}, closed_{};
};

}  // namespace bw
