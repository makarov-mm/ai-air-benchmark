#include "app/window.h"

#include <algorithm>
#include <format>
#include <utility>

#include "app/icon.h"

namespace bw {
namespace {
constexpr wchar_t kClassName[] = L"BreakwaterWindow";
constexpr DWORD kStyle = WS_OVERLAPPEDWINDOW;

/// Outer size of a window with the given client size
SIZE OuterSize(int width, int height) {
    RECT area{0, 0, width, height};
    AdjustWindowRectExForDpi(&area, kStyle, FALSE, 0, GetDpiForSystem());
    return {area.right - area.left, area.bottom - area.top};
}

/// Completes a size of which one or both sides were not specified.
void ChooseSize(int& width, int& height, const RECT& work) {
    if (width > 0 && height > 0) return;
    if (width > 0) {
        height = width * 9 / 16;
    } else if (height > 0) {
        width = height * 16 / 9;
    } else {
        for (const SIZE size : {SIZE{1920, 1080}, SIZE{1600, 900}, SIZE{1280, 720}, SIZE{960, 540}}) {
            width = size.cx;
            height = size.cy;
            const SIZE outer = OuterSize(width, height);
            if (outer.cx <= work.right - work.left && outer.cy <= work.bottom - work.top) break;
        }
    }
}
}  // namespace

bool Window::Create(HINSTANCE instance, int width, int height, std::string& error) {
    instance_ = instance;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    WNDCLASSEXW definition{sizeof(definition)};
    definition.style = CS_HREDRAW | CS_VREDRAW;
    definition.lpfnWndProc = Procedure;
    definition.hInstance = instance;
    definition.hCursor = LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
    definition.hIcon = CreateEmblemIcon(GetSystemMetrics(SM_CXICON));
    definition.hIconSm = CreateEmblemIcon(GetSystemMetrics(SM_CXSMICON));
    definition.lpszClassName = kClassName;
    if (RegisterClassExW(&definition) == 0) {
        error = std::format("The window class could not be registered (Windows error {}).", GetLastError());
        return false;
    }
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    ChooseSize(width, height, work);
    const SIZE outer = OuterSize(width, height);
    const LONG x = std::max(work.left, work.left + (work.right - work.left - outer.cx) / 2), y = std::max(work.top, work.top + (work.bottom - work.top - outer.cy) / 2);
    window_ = CreateWindowExW(0, kClassName, L"BREAKWATER", kStyle, x, y, outer.cx, outer.cy, nullptr, nullptr, instance, this);
    if (window_ == nullptr) {
        error = std::format("The game window could not be created (Windows error {}).", GetLastError());
        return false;
    }
    RECT client{};
    GetClientRect(window_, &client);
    width_ = client.right;
    height_ = client.bottom;
    return true;
}

void Window::Show() {
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
    focused_ = GetForegroundWindow() == window_;
    focusLost_ = false;
}

void Window::Destroy() {
    if (window_ != nullptr) DestroyWindow(window_);
    window_ = nullptr;
    UnregisterClassW(kClassName, instance_);
}

bool Window::Pump() {
    MSG message;
    while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
        if (message.message == WM_QUIT) closed_ = true;
        DispatchMessageW(&message);
    }
    return !closed_;
}

void Window::Wait(uint32_t milliseconds) const { MsgWaitForMultipleObjects(0, nullptr, FALSE, milliseconds, QS_ALLINPUT); }

bool Window::Pressed(Scan key) const { return std::find(presses_.begin(), presses_.end(), key) != presses_.end(); }

void Window::ClearKeys() {
    held_.fill(false);
    presses_.clear();
}

bool Window::ConsumeFocusLoss() { return std::exchange(focusLost_, false); }
bool Window::ConsumeResize() { return std::exchange(resized_, false); }

void Window::UpdatePointer(bool flying) {
    constexpr ULONGLONG kRest = 1500;
    const bool hidden = flying && focused_ && GetTickCount64() - mouseMoved_ > kRest;
    if (hidden == pointerHidden_) return;
    pointerHidden_ = hidden;
    POINT p{};
    RECT client{};
    if (!GetCursorPos(&p) || WindowFromPoint(p) != window_ || !ScreenToClient(window_, &p) || !GetClientRect(window_, &client) || !PtInRect(&client, p)) return;
    SetCursor(hidden ? nullptr : LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW)));
}

int Window::RefreshRate() const {
    MONITORINFOEXW monitor{};
    monitor.cbSize = sizeof(monitor);
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (GetMonitorInfoW(MonitorFromWindow(window_, MONITOR_DEFAULTTONEAREST), &monitor) && EnumDisplaySettingsW(monitor.szDevice, ENUM_CURRENT_SETTINGS, &mode)) {
        return static_cast<int>(mode.dmDisplayFrequency);
    }
    return 0;
}

LRESULT CALLBACK Window::Procedure(HWND window, UINT message, WPARAM wparam, LPARAM lparam) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lparam);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        static_cast<Window*>(create->lpCreateParams)->window_ = window;
    }
    auto* self = reinterpret_cast<Window*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    return self != nullptr ? self->Handle(message, wparam, lparam) : DefWindowProcW(window, message, wparam, lparam);
}

LRESULT Window::Handle(UINT message, WPARAM wparam, LPARAM lparam) {
    switch (message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: {
        const auto code = static_cast<size_t>(((lparam >> 16) & 0xFF) | ((lparam & (1ll << 24)) != 0 ? 0x100 : 0));
        if (message == WM_SYSKEYDOWN && wparam == VK_F4) break;
        const bool repeated = (lparam & (1ll << 30)) != 0;
        if (!repeated) {
            held_[code] = true;
            presses_.push_back(static_cast<Scan>(code));
        }
        return 0;
    }
    case WM_KEYUP:
    case WM_SYSKEYUP:
        held_[static_cast<size_t>(((lparam >> 16) & 0xFF) | ((lparam & (1ll << 24)) != 0 ? 0x100 : 0))] = false;
        return 0;
    case WM_MOUSEMOVE:
        // Windows repeats this message without any motion.
        if (lparam != mousePosition_) mouseMoved_ = GetTickCount64();
        mousePosition_ = lparam;
        return 0;
    case WM_SETCURSOR:
        if (LOWORD(lparam) != HTCLIENT || !pointerHidden_) break;
        SetCursor(nullptr);
        return TRUE;
    case WM_SETFOCUS:
        focused_ = true;
        return 0;
    case WM_KILLFOCUS:
        focused_ = false;
        focusLost_ = true;
        ClearKeys();
        return 0;
    case WM_SIZE:
        minimized_ = wparam == SIZE_MINIMIZED;
        if (!minimized_) {
            width_ = LOWORD(lparam);
            height_ = HIWORD(lparam);
            resized_ = true;
        }
        return 0;
    case WM_GETMINMAXINFO:
        reinterpret_cast<MINMAXINFO*>(lparam)->ptMinTrackSize = {640, 400};
        // Larger than the desktop is allowed so that portrait and capture sizes work on small screens.
        reinterpret_cast<MINMAXINFO*>(lparam)->ptMaxTrackSize = {8192, 8192};
        return 0;
    case WM_ERASEBKGND:
        return 1;
    case WM_SYSCOMMAND:
        // The Alt key must not open the window menu in the middle of a flight.
        if ((wparam & 0xFFF0) == SC_KEYMENU) return 0;
        break;
    case WM_CLOSE:
        closed_ = true;
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    default:
        break;
    }
    return DefWindowProcW(window_, message, wparam, lparam);
}

}  // namespace bw
