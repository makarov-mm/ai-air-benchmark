#include "app/game.h"

#include <chrono>
#include <format>

#include "app/benchmark.h"
#include "app/bitmap.h"
#include "core/log.h"

namespace bw {
namespace {

using SteadyClock = std::chrono::steady_clock;

double SecondsBetween(SteadyClock::time_point a, SteadyClock::time_point b) { return std::chrono::duration<double>(b - a).count(); }

std::string TimeStamp() {
    SYSTEMTIME t{};
    GetLocalTime(&t);
    return std::format("{:04}{:02}{:02}_{:02}{:02}{:02}", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
}

/// Seconds rendered before a snapshot so that temporal filters settle. Reduced assets are only used on slow software rasterizers.
double SnapshotLead(const Options& options) { return options.render.assetScale > 1 ? 0.09 : 0.35; }

}  // namespace

double FramePacer::Filter(double measured, double period) {
    if (period <= 0.0) {
        debt_ = 0.0;
        return measured;
    }
    const double ideal = std::max(std::round(measured / period), 1.0) * period;
    if (std::abs(measured - ideal) > 0.22 * period || ideal > 6.5 * period || std::abs(debt_) > period) {
        const double result = std::max(measured + debt_, 0.0);
        debt_ = 0.0;
        return result;
    }
    // The difference is paid back slowly so that the clocks stay together.
    debt_ += measured - ideal;
    const double repay = Clamp(debt_ * 0.08, -0.05 * period, 0.05 * period);
    debt_ -= repay;
    return ideal + repay;
}

Game::Game(Window& window, Renderer& renderer, const World& world, const Font& font, const Options& options, const std::filesystem::path& records,
           const std::filesystem::path& output)
    : window_(window), renderer_(renderer), options_(options), records_(records), output_(output), simulation_(world), presentation_(world, font) {
    best_.Load((records / "best_score.txt").string());
    view_.measurements.device = renderer.Device().Properties().deviceName;
    if (!options.replayInput.empty()) {
        replaying_ = input_.Load(options.replayInput);
        if (replaying_) LogInfo("Replaying the inputs in {}", options.replayInput);
        else LogError("The input recording {} could not be read. Starting normal play.", options.replayInput);
    }
    if (options.recordInput && !replaying_) {
        recording_ = true;
        recordingPath_ = options.recordInput->empty() ? records / std::format("input_{}.txt", TimeStamp()) : std::filesystem::path(*options.recordInput);
        LogInfo("Recording inputs to {}", recordingPath_.string());
    }
    view_.replay = replaying_;
}

void Game::Queue(Key key) {
    const auto bits = static_cast<unsigned>(key);
    int index = 0;
    while ((bits >> index) != 1u) ++index;
    ++pending_[static_cast<size_t>(index)];
}

void Game::SetPaused(bool paused) {
    if (paused_ == paused) return;
    paused_ = paused;
    view_.menuSelection = 0;
    window_.ClearKeys();
    pending_ = {};
}

void Game::Restart() {
    SaveRecording();
    ++flight_;
    simulation_.Reset();
    presentation_.Reset();
    frameClock_.Reset();
    pending_ = {};
    submitted_ = false;
    view_.newBest = false;
    input_.Rewind();
    if (recording_) input_.Clear();
    window_.ClearKeys();
    SetPaused(false);
}

void Game::SaveRecording() {
    if (!recording_ || input_.Empty()) return;
    std::filesystem::path path = recordingPath_;
    if (flight_ > 0) path.replace_filename(std::format("{}_{}{}", path.stem().string(), flight_ + 1, path.extension().string()));
    if (input_.Save(path.string())) LogInfo("Saved the inputs of flight {} to {} ({} ticks)", flight_ + 1, path.string(), input_.LastTick());
    else LogError("The input recording could not be written to {}", path.string());
}

void Game::HandleMenu(Scan key) {
    switch (key) {
    case Scan::Up: view_.menuSelection = (view_.menuSelection + Hud::kMenuItems - 1) % Hud::kMenuItems; break;
    case Scan::Down: view_.menuSelection = (view_.menuSelection + 1) % Hud::kMenuItems; break;
    case Scan::Escape: SetPaused(false); break;
    case Scan::Enter:
    case Scan::KeypadEnter:
        if (view_.menuSelection == 0) SetPaused(false);
        else if (view_.menuSelection == 1) Restart();
        else exit_ = true;
        break;
    default: break;
    }
}

void Game::HandleInput() {
    if (window_.ConsumeFocusLoss() && !options_.fastReplay && options_.snapshots.empty()) SetPaused(true);
    const std::vector<Scan> presses = window_.Presses();
    window_.EndInput();
    for (const Scan key : presses) {
        if (paused_) {
            HandleMenu(key);
            continue;
        }
        const Mission& mission = simulation_.MissionState();
        switch (key) {
        case Scan::Enter:
        case Scan::KeypadEnter:
            if (mission.Finished()) Restart();
            else if (mission.Phase() == MissionPhase::Ready) Queue(Key::Start);
            break;
        case Scan::G: Queue(Key::ToggleGear); break;
        case Scan::F: Queue(Key::CycleFlaps); break;
        case Scan::R: Queue(Key::FireRocket); break;
        case Scan::Tab: Queue(Key::NextTarget); break;
        case Scan::C: view_.cowling = !view_.cowling; break;
        case Scan::H: view_.controls = !view_.controls; break;
        case Scan::F2: view_.clean = !view_.clean; break;
        case Scan::F3: view_.diagnostics = !view_.diagnostics; break;
        case Scan::Escape: SetPaused(true); break;
        default: break;
        }
    }
    view_.rear = !paused_ && window_.Held(Scan::V);
}

PilotKeys Game::NextKeys() {
    if (replaying_) return input_.At(simulation_.Tick());
    PilotKeys keys;
    keys.Set(Key::ThrottleUp, window_.Held(Scan::W));
    keys.Set(Key::ThrottleDown, window_.Held(Scan::S));
    keys.Set(Key::PitchDown, window_.Held(Scan::Up));
    keys.Set(Key::PitchUp, window_.Held(Scan::Down));
    keys.Set(Key::RollLeft, window_.Held(Scan::A));
    keys.Set(Key::RollRight, window_.Held(Scan::D));
    keys.Set(Key::YawLeft, window_.Held(Scan::Q));
    keys.Set(Key::YawRight, window_.Held(Scan::E));
    keys.Set(Key::Brakes, window_.Held(Scan::B));
    keys.Set(Key::Fire, window_.Held(Scan::Space));
    for (size_t i = 0; i < pending_.size(); ++i) {
        if (pending_[i] == 0) continue;
        --pending_[i];
        keys.bits = static_cast<uint16_t>(keys.bits | (1u << i));
    }
    if (recording_) input_.Record(simulation_.Tick(), keys);
    return keys;
}

void Game::AfterTick() {
    const Mission& mission = simulation_.MissionState();
    if (submitted_ || !mission.Finished()) return;
    submitted_ = true;
    const MissionResult& r = mission.Result();
    if (mission.Phase() == MissionPhase::Complete && !replaying_) view_.newBest = best_.Submit(r.totalScore);
    LogInfo("{} after {:.1f} s: score {}, {} of {} opponents destroyed, accuracy {:.1f}%, rockets {} fired and {} hit, damage taken {:.0f}{}{}",
            mission.Phase() == MissionPhase::Complete ? "Mission complete" : "Mission failed", r.time, r.totalScore, mission.Destroyed(), Mission::kEnemyTotal, r.Accuracy() * 100.0, r.rocketsFired,
            r.rocketsHit, r.damageTaken, mission.Phase() == MissionPhase::Failed ? ", reason: " : "", mission.Phase() == MissionPhase::Failed ? FailureText(mission.Failure()) : "");
    LogInfo("State digest {:016x} at tick {}", simulation_.Digest(), simulation_.Tick());
}

int Game::Simulate(double seconds, double& dt) {
    const FrameClock::Slice slice = frameClock_.Advance(seconds);
    dt = slice.dt;
    presentation_.Advance(dt);
    for (int i = 0; i < slice.steps; ++i) {
        simulation_.Step(NextKeys());
        presentation_.Observe(simulation_, (slice.steps - 2 - i + slice.alpha) * kTick);
        AfterTick();
    }
    return slice.steps;
}

void Game::Measure(double frameTime) {
    windowTime_ += frameTime;
    ++windowFrames_;
    if (windowTime_ < 0.4) return;
    Diagnostics& d = view_.measurements;
    d.framesPerSecond = windowFrames_ / windowTime_;
    d.cpuMilliseconds = windowCpu_ / windowFrames_;
    d.gpuMilliseconds = renderer_.Device().GpuFrameMilliseconds();
    // Replays that skip pictures have no meaningful frame rate.
    if (options_.fastReplay && replaying_) d.framesPerSecond = d.cpuMilliseconds = -1.0;
    d.presentMode = PresentModeName(renderer_.Device().Swapchain().presentMode);
    windowTime_ = windowCpu_ = 0.0;
    windowFrames_ = 0;
}

void Game::ShowFrame(double dt, bool visible) {
    ViewState view = view_;
    view.paused = paused_;
    view.bestScore = best_.Value();
    Diagnostics& d = view.measurements;
    d.droppedSteps = frameClock_.DroppedSteps();
    d.particles = presentation_.ActiveEffects().ParticleCount() + presentation_.ActiveEffects().ChunkCount();
    d.triangles = renderer_.Statistics().triangles;
    d.drawCalls = renderer_.Statistics().drawCalls;

    bool capture = false;
    if (nextSnapshot_ < options_.snapshots.size()) {
        const SnapshotRequest& request = options_.snapshots[nextSnapshot_];
        const double time = simulation_.Time();
        if (time >= request.time - SnapshotLead(options_)) {
            view.cowling = request.cowling;
            view.rear = request.rear;
            view.clean = request.clean;
            view.diagnostics = request.diagnostics;
            view.controls = request.controls;
            view.paused = request.paused;
        }
        capture = time >= request.time;
    }
    const SwapchainInfo& target = renderer_.Device().Swapchain();
    presentation_.Compose(simulation_, view, frameClock_.Alpha(), dt, clock_, std::max(target.width, 1u), std::max(target.height, 1u));
    if (!visible) return;
    if (capture) renderer_.Device().RequestReadback();
    if (!renderer_.Render(presentation_.Scene(), presentation_.Overlay())) window_.Wait(20);
    if (capture) {
        snapshotPending_ = static_cast<int>(nextSnapshot_++);
        FinishSnapshots();
    }
}

void Game::FinishSnapshots() {
    // Frames are saved immediately because inspection runs do not depend on real time.
    std::vector<uint8_t> pixels;
    uint32_t width{}, height{};
    for (int i = 0; i < 8 && snapshotPending_ >= 0; ++i) {
        if (!renderer_.Device().FetchReadback(pixels, width, height)) {
            renderer_.Render(presentation_.Scene(), presentation_.Overlay());
            continue;
        }
        const std::string path = (output_ / std::format("snapshot_{:02}_{:06.1f}s.bmp", snapshotPending_, options_.snapshots[static_cast<size_t>(snapshotPending_)].time)).string();
        if (SaveBitmap(path, pixels, width, height)) LogInfo("Saved {}", path);
        else LogError("The frame could not be written to {}", path);
        snapshotPending_ = -1;
    }
}

Game::Status Game::State() const {
    const Mission& mission = simulation_.MissionState();
    return {simulation_.Tick(), mission.Phase(), mission.Time(), simulation_.Controls().Throttle(), paused_, view_};
}

int Game::Run(const std::function<void()>& observer) {
    const bool fast = options_.fastReplay && replaying_;
    const double period = options_.render.vsync && window_.RefreshRate() > 0 ? 1.0 / window_.RefreshRate() : 0.0;
    SteadyClock::time_point last = SteadyClock::now();
    bool skipped = false;
    while (window_.Pump() && !exit_) {
        if (observer) observer();
        if (window_.Minimized()) {
            if (!replaying_) SetPaused(true);
            window_.Wait(100);
            window_.EndInput();
            last = SteadyClock::now();
            continue;
        }
        const SteadyClock::time_point now = SteadyClock::now();
        const double measured = SecondsBetween(last, now);
        last = now;
        HandleInput();
        window_.UpdatePointer(!paused_);
        if (exit_) break;

        const VkPresentModeKHR mode = renderer_.Device().Swapchain().presentMode;
        double elapsed = pacer_.Filter(measured, mode == VK_PRESENT_MODE_FIFO_KHR ? period : 0.0);
        if (fast) elapsed = 1.0 / 60.0;
        clock_ += elapsed;
        double dt = 0.0;
        view_.measurements.physicsSteps = paused_ ? 0 : Simulate(elapsed, dt);

        // Fast inspection runs only draw the frames around the requested moments.
        bool visible = true;
        if (fast && !options_.snapshots.empty()) {
            visible = nextSnapshot_ < options_.snapshots.size() && simulation_.Time() >= options_.snapshots[nextSnapshot_].time - SnapshotLead(options_);
            if (visible && skipped) presentation_.Interrupt();
            skipped = !visible;
        }
        ShowFrame(dt, visible);
        windowCpu_ += SecondsBetween(now, SteadyClock::now()) * 1000.0 - renderer_.Device().ConsumeWaitMilliseconds();
        Measure(measured);

        if (fast) {
            const Mission& mission = simulation_.MissionState();
            const bool over = (mission.Finished() && mission.SinceFinished() > 8.0) || simulation_.Tick() > input_.LastTick() + 30u * kTicksPerSecond;
            const bool saved = nextSnapshot_ >= options_.snapshots.size();
            if (options_.snapshots.empty() ? over : saved) break;
        }
    }
    SaveRecording();
    if (frameClock_.DroppedSteps() > 0) LogInfo("Dropped physics steps: {}", frameClock_.DroppedSteps());
    return 0;
}

}  // namespace bw
