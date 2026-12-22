#include "app/window_check.h"

#include <chrono>
#include <coroutine>
#include <format>
#include <fstream>

#include "app/bitmap.h"
#include "core/log.h"

namespace bw {
namespace {

/// Sequence of actions that sleeps between them while the game keeps running: co_await seconds.
class Script {
public:
    struct promise_type {
        double pause{};
        Script get_return_object() { return Script(std::coroutine_handle<promise_type>::from_promise(*this)); }
        std::suspend_always initial_suspend() noexcept { return {}; }
        std::suspend_always final_suspend() noexcept { return {}; }
        std::suspend_always await_transform(double seconds) {
            pause = seconds;
            return {};
        }
        void return_void() {}
        void unhandled_exception() { throw; }
    };

    explicit Script(std::coroutine_handle<promise_type> handle) : handle_(handle) {}
    Script(const Script&) = delete;
    Script& operator=(const Script&) = delete;
    ~Script() { handle_.destroy(); }

    bool Done() const { return handle_.done(); }
    /// Runs to the next pause and returns its length in seconds.
    double Continue() {
        handle_.promise().pause = 0.0;
        handle_.resume();
        return handle_.promise().pause;
    }

private:
    std::coroutine_handle<promise_type> handle_;
};

class WindowCheck {
public:
    WindowCheck(Game& game, Window& window, Renderer& renderer, const std::filesystem::path& output) : game_(game), window_(window), renderer_(renderer), output_(output) {}

    Script Steps();
    void Check(const std::string& name, bool passed, const std::string& detail = {}) {
        const std::string line = std::format("[{}] {:<58} {}", passed ? "PASS" : "FAIL", name, detail);
        LogInfo("{}", line);
        report_ += line + "\n";
        ++count_;
        failures_ += passed ? 0 : 1;
    }
    int Finish() {
        report_ += std::format("\n{} checks, {} failed\n", count_, failures_);
        std::ofstream(output_ / "window_check.txt", std::ios::binary) << report_;
        LogInfo("{} window checks, {} failed", count_, failures_);
        return failures_ == 0 ? 0 : 1;
    }

private:
    /// Key messages take the same way as those of a keyboard. Only the scan code matters to the game.
    void Down(Scan key) { PostMessageW(window_.Handle(), WM_KEYDOWN, 0, Parameter(key)); }
    void Up(Scan key) { PostMessageW(window_.Handle(), WM_KEYUP, 0, Parameter(key) | static_cast<LPARAM>(3ull << 30)); }
    void Tap(Scan key) {
        Down(key);
        Up(key);
    }
    static LPARAM Parameter(Scan key) {
        const auto code = static_cast<LPARAM>(key);
        return 1 | ((code & 0xFF) << 16) | ((code & 0x100) << 16);
    }
    void Resize(int width, int height) {
        RECT area{0, 0, width, height};
        AdjustWindowRectExForDpi(&area, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(window_.Handle()));
        SetWindowPos(window_.Handle(), nullptr, 20, 20, area.right - area.left, area.bottom - area.top, SWP_NOZORDER | SWP_NOACTIVATE);
    }
    bool TargetMatches() const {
        const SwapchainInfo& target = renderer_.Device().Swapchain();
        return static_cast<int>(target.width) == window_.Width() && static_cast<int>(target.height) == window_.Height();
    }
    std::string TargetSize() const { return std::format("{} x {}", renderer_.Device().Swapchain().width, renderer_.Device().Swapchain().height); }
    /// Saves the frame requested a moment ago. Returns false when it is missing or shows a single color.
    bool Save(const std::string& name) {
        std::vector<uint8_t> pixels;
        uint32_t width{}, height{};
        if (!renderer_.Device().FetchReadback(pixels, width, height) || pixels.empty()) return false;
        SaveBitmap((output_ / std::format("window_check_{}.bmp", name)).string(), pixels, width, height);
        double sum = 0.0, squares = 0.0;
        size_t samples = 0;
        for (size_t i = 1; i < pixels.size(); i += 4 * 97, ++samples) {
            sum += pixels[i];
            squares += static_cast<double>(pixels[i]) * pixels[i];
        }
        const double mean = sum / static_cast<double>(samples);
        return squares / static_cast<double>(samples) - mean * mean > 60.0;
    }

    Game& game_;
    Window& window_;
    Renderer& renderer_;
    std::filesystem::path output_;
    std::string report_;
    int count_{}, failures_{};
};

Script WindowCheck::Steps() {
    co_await 1.0;
    Check("READY panel is shown and the mission clock stands still", game_.State().phase == MissionPhase::Ready && game_.State().missionTime == 0.0);
    Tap(Scan::Enter);
    co_await 0.4;
    Check("Enter starts the mission", game_.State().phase == MissionPhase::TakeOff && game_.State().missionTime > 0.0);
    Down(Scan::W);
    co_await 1.2;
    Up(Scan::W);
    co_await 0.3;
    const double throttle = game_.State().throttle;
    Check("Holding W raises the throttle", throttle > 0.25 && throttle < 0.60, std::format("{:.0f} percent after 1.2 s", throttle * 100.0));
    Down(Scan::B);

    Tap(Scan::C);
    co_await 0.3;
    Check("C selects the cowling view", game_.State().view.cowling);
    renderer_.Device().RequestReadback();
    co_await 0.3;
    Check("Cowling view is drawn", Save("cowling"));
    Tap(Scan::C);
    Down(Scan::V);
    co_await 0.3;
    Check("C returns to the chase view, V looks back while held", !game_.State().view.cowling && game_.State().view.rear);
    renderer_.Device().RequestReadback();
    co_await 0.3;
    Check("Rear view is drawn", Save("rear"));
    Up(Scan::V);
    Tap(Scan::H);
    Tap(Scan::F2);
    Tap(Scan::F3);
    co_await 0.3;
    const ViewState shown = game_.State().view;
    Check("H, F2 and F3 switch controls, clean display and diagnostics on", !shown.rear && shown.controls && shown.clean && shown.diagnostics);
    Tap(Scan::H);
    Tap(Scan::F2);
    Tap(Scan::F3);
    co_await 0.2;
    const ViewState hidden = game_.State().view;
    Check("The same keys switch them off", !hidden.controls && !hidden.clean && !hidden.diagnostics);

    Tap(Scan::Escape);
    co_await 0.2;
    uint32_t tick = game_.State().tick;
    renderer_.Device().RequestReadback();
    co_await 1.0;
    Check("Esc pauses and freezes the simulation", game_.State().paused && game_.State().tick == tick, std::format("tick {}", tick));
    Check("Pause menu is drawn", Save("pause"));
    Tap(Scan::Escape);
    co_await 0.4;
    Check("Esc resumes", !game_.State().paused && game_.State().tick > tick);

    Down(Scan::S);
    co_await 0.2;
    SendMessageW(window_.Handle(), WM_KILLFOCUS, 0, 0);
    co_await 0.2;
    tick = game_.State().tick;
    co_await 0.5;
    Check("Losing the focus pauses and clears held keys", game_.State().paused && game_.State().tick == tick && !window_.Held(Scan::S) && !window_.Held(Scan::B));
    SendMessageW(window_.Handle(), WM_SETFOCUS, 0, 0);
    co_await 0.2;
    Check("Regaining the focus keeps the pause", game_.State().paused);
    Tap(Scan::Enter);
    co_await 0.3;
    Check("Enter on Resume continues", !game_.State().paused && game_.State().tick > tick);

    // Somebody may use the desktop during the check. A lost focus pauses the game as intended and the check resumes it.
    const auto interrupted = [&] {
        if (!game_.State().paused) return false;
        LogInfo("Another window took the focus, the check resumes the flight.");
        Tap(Scan::Escape);
        return true;
    };
    const int width = window_.Width(), height = window_.Height();
    constexpr std::array<std::array<int, 2>, 5> kSizes{{{1280, 720}, {1920, 1080}, {1080, 1920}, {2560, 1440}, {720, 480}}};
    for (const auto& [w, h] : kSizes) {
        Resize(w, h);
        co_await 0.6;
        if (interrupted()) co_await 0.3;
        const bool matches = TargetMatches() && window_.Width() == w && window_.Height() == h;
        renderer_.Device().RequestReadback();
        co_await 0.4;
        const bool drawn = Save(std::format("{}x{}", w, h));
        Check(std::format("Window size {} x {}", w, h), matches && drawn && !game_.State().paused, std::format("image {}", TargetSize()));
    }
    ShowWindow(window_.Handle(), SW_MAXIMIZE);
    co_await 0.6;
    Check("Maximize", TargetMatches(), std::format("image {}", TargetSize()));
    ShowWindow(window_.Handle(), SW_RESTORE);
    Resize(width, height);
    co_await 0.6;
    Check("Restore the original size", TargetMatches() && window_.Width() == width, std::format("image {}", TargetSize()));

    ShowWindow(window_.Handle(), SW_MINIMIZE);
    co_await 0.5;
    tick = game_.State().tick;
    co_await 1.0;
    Check("Minimizing pauses the simulation", window_.Minimized() && game_.State().paused && game_.State().tick == tick);
    ShowWindow(window_.Handle(), SW_RESTORE);
    co_await 0.6;
    renderer_.Device().RequestReadback();
    co_await 0.4;
    const bool restored = Save("restored");
    Check("Restoring shows the pause menu again", restored && !window_.Minimized() && game_.State().paused && TargetMatches());
    Tap(Scan::Escape);
    co_await 0.4;
    if (interrupted()) co_await 0.3;
    Check("Flight continues after restoring", !game_.State().paused && game_.State().tick > tick);

    Tap(Scan::Escape);
    Tap(Scan::Down);
    co_await 0.2;
    Check("Down moves the menu selection", game_.State().paused && game_.State().view.menuSelection == 1);
    tick = game_.State().tick;
    Tap(Scan::Enter);
    co_await 0.3;
    const Game::Status fresh = game_.State();
    Check("Restart Mission returns to READY with the initial state", !fresh.paused && fresh.phase == MissionPhase::Ready && fresh.tick < tick && fresh.throttle == 0.0 && fresh.missionTime == 0.0,
          std::format("tick {} after {}", fresh.tick, tick));

    Tap(Scan::Escape);
    Tap(Scan::Up);
    co_await 0.2;
    Check("Up wraps around to Exit", game_.State().paused && game_.State().view.menuSelection == 2);
    Tap(Scan::Enter);
    co_await 5.0;
    Check("Exit ends the program", false, "the game is still running after 5 s");
    game_.RequestExit();
}

}  // namespace

int RunWindowCheck(Game& game, Window& window, Renderer& renderer, const std::filesystem::path& output) {
    WindowCheck check(game, window, renderer, output);
    Script script = check.Steps();
    using Clock = std::chrono::steady_clock;
    Clock::time_point next = Clock::now();
    bool finished = false;
    int loops = 0;
    game.Run([&] {
        // Slow devices get enough frames to process the messages and to deliver the requested picture.
        constexpr int kMinimumLoops = 6;
        if (finished || ++loops < kMinimumLoops || Clock::now() < next) return;
        const double pause = script.Continue();
        finished = script.Done();
        loops = 0;
        next = Clock::now() + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(pause));
    });
    if (!finished) check.Check("Exit in the pause menu ends the game loop", true);
    return check.Finish();
}

}  // namespace bw
