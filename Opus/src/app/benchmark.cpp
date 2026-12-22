#include "app/benchmark.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <format>
#include <fstream>
#include <memory>
#include <numeric>

#include "app/bitmap.h"
#include "app/director.h"
#include "core/log.h"

namespace bw {
namespace {

using SteadyClock = std::chrono::steady_clock;

struct FrameRecord {
    double start{};                 ///< Seconds since the beginning of the measurement
    double duration{};              ///< Milliseconds between two consecutive frames
    double cpu{};                   ///< Milliseconds of CPU work without waiting for the GPU or the display
    double gpu{};                   ///< Latest GPU time that was available, two frames old
};

struct Segment {
    double begin{}, end{};
    const char* name{};
};
constexpr Segment kSegments[] = {{0, 10, "Runway acceleration and liftoff"}, {10, 20, "Coastal pass"}, {20, 30, "Pursuit and gun burst"}, {30, 38, "Cowling view through a cloud"},
                                 {38, 48, "Rocket attack"}, {48, 56, "Breakup and water impact"}, {56, 60, "Harbor turn"}};
constexpr double kCaptureTimes[] = {2, 9, 16, 25, 34, 41, 46, 51, 55, 59};

double SecondsSince(SteadyClock::time_point begin) { return std::chrono::duration<double>(SteadyClock::now() - begin).count(); }

double Percentile(const std::vector<double>& sorted, double fraction) {
    const double position = fraction * static_cast<double>(sorted.size() - 1);
    const auto low = static_cast<size_t>(position);
    const size_t high = std::min(low + 1, sorted.size() - 1);
    return Lerp(sorted[low], sorted[high], position - static_cast<double>(low));
}

/// Simulation, presentation and staging of the sequence.
struct Stage {
    Stage(const World& world, const Font& font) : simulation(world), presentation(world, font), director(simulation, presentation) {
        view.clean = true;
    }
    /// Advances to a tick and prepares the frame that lies `alpha` ticks behind it.
    void Prepare(uint32_t tick, double alpha, double& displayed, const Renderer& renderer) {
        const double moment = (static_cast<double>(tick) - 1.0 + alpha) * kTick, dt = std::max(moment - displayed, 0.0);
        displayed = moment;
        presentation.Advance(dt);
        while (director.Tick() < tick) {
            director.Step();
            presentation.Observe(simulation, moment - director.Tick() * kTick);
        }
        view.cowling = director.Cowling();
        const SwapchainInfo& target = renderer.Target();
        presentation.Compose(simulation, view, alpha, dt, moment, std::max(target.width, 1u), std::max(target.height, 1u));
    }

    Simulation simulation;
    Presentation presentation;
    Director director;
    ViewState view;
};

void WriteSummary(const Renderer& renderer, const Options& options, const std::vector<FrameRecord>& frames, double elapsed, double warmup, const std::filesystem::path& output) {
    std::vector<double> sorted;
    sorted.reserve(frames.size());
    for (const FrameRecord& f : frames) sorted.push_back(f.duration);
    std::sort(sorted.begin(), sorted.end());
    double cpu = 0.0, gpu = 0.0;
    for (const FrameRecord& f : frames) {
        cpu += f.cpu;
        gpu += f.gpu;
    }
    const auto count = static_cast<double>(frames.size());
    const SwapchainInfo& target = renderer.Target();
    std::string text = std::format(
        "BREAKWATER graphics benchmark\n"
        "Graphics device:      {}\n"
        "Driver:               {}\n"
        "Resolution:           {} x {}\n"
        "Presentation mode:    {}\n"
        "Quality:              shadows {}, clouds {}, reflections {}, {}x multisampling\n"
        "Warm-up:              {:.1f} s, not included\n"
        "Measured time:        {:.3f} s\n"
        "Frames:               {}\n"
        "Mean frame rate:      {:.1f} FPS\n"
        "Median frame time:    {:.3f} ms\n"
        "99th percentile:      {:.3f} ms\n"
        "Longest frame:        {:.3f} ms\n"
        "Mean CPU work:        {:.3f} ms\n"
        "Mean GPU time:        {:.3f} ms\n\n"
        "Scene                               Frames   Mean FPS   Median ms   99th ms\n",
        renderer.Device().Properties().deviceName, renderer.Device().DriverDescription(), target.width, target.height, PresentModeName(target.presentMode), QualityName(options.render.shadows),
        QualityName(options.render.clouds), QualityName(options.render.reflections), renderer.Samples(), warmup, elapsed, frames.size(), count / elapsed, Percentile(sorted, 0.5), Percentile(sorted, 0.99),
        sorted.back(), cpu / count, gpu / count);
    for (const Segment& segment : kSegments) {
        std::vector<double> part;
        for (const FrameRecord& f : frames) {
            if (f.start >= segment.begin && f.start < segment.end) part.push_back(f.duration);
        }
        if (part.empty()) continue;
        std::sort(part.begin(), part.end());
        const double total = std::accumulate(part.begin(), part.end(), 0.0);
        text += std::format("{:<34} {:>7} {:>10.1f} {:>11.3f} {:>9.3f}\n", segment.name, part.size(), static_cast<double>(part.size()) * 1000.0 / total, Percentile(part, 0.5), Percentile(part, 0.99));
    }
    LogInfo("{}", text);
    std::ofstream summary(output / "benchmark_summary.txt", std::ios::trunc);
    summary << text;
    std::ofstream csv(output / "benchmark_frames.csv", std::ios::trunc);
    csv << "frame,start_seconds,frame_ms,cpu_ms,gpu_ms\n";
    for (size_t i = 0; i < frames.size(); ++i) csv << std::format("{},{:.6f},{:.4f},{:.4f},{:.4f}\n", i, frames[i].start, frames[i].duration, frames[i].cpu, frames[i].gpu);
    if (!summary || !csv) LogError("The benchmark results could not be written to {}", output.string());
    else LogInfo("Frame times were written to {}", (output / "benchmark_frames.csv").string());
}

}  // namespace

const char* PresentModeName(VkPresentModeKHR mode) {
    switch (mode) {
    case VK_PRESENT_MODE_IMMEDIATE_KHR: return "IMMEDIATE";
    case VK_PRESENT_MODE_MAILBOX_KHR: return "MAILBOX";
    case VK_PRESENT_MODE_FIFO_KHR: return "FIFO";
    case VK_PRESENT_MODE_FIFO_RELAXED_KHR: return "FIFO RELAXED";
    default: return "OTHER";
    }
}

int RunBenchmark(Window& window, Renderer& renderer, const World& world, const Font& font, const Options& options, const std::filesystem::path& output) {
    const auto stage = std::make_unique<Stage>(world, font);
    double displayed = 0.0;

    // The warm-up touches every scene once so that no resource is used for the first time during the measurement.
    const SteadyClock::time_point warm = SteadyClock::now();
    for (const double time : {1.0, 12.0, 24.5, 33.0, 41.2, 48.6, 54.8, 0.0}) {
        stage->director.Seek(static_cast<uint32_t>(time * kTicksPerSecond));
        displayed = time;
        const SteadyClock::time_point begin = SteadyClock::now();
        uint32_t tick = stage->director.Tick();
        do {
            if (!window.Pump()) return 1;
            tick += 2;
            stage->Prepare(tick, 1.0, displayed, renderer);
            renderer.Render(stage->presentation.Scene(), stage->presentation.Overlay());
        } while (SecondsSince(begin) < 0.55);
    }
    const double warmup = SecondsSince(warm);
    stage->director.Seek(0);
    displayed = 0.0;
    stage->Prepare(1, 0.0, displayed, renderer);
    for (int i = 0; i < 3; ++i) renderer.Render(stage->presentation.Scene(), stage->presentation.Overlay());
    renderer.Device().ConsumeWaitMilliseconds();

    std::vector<FrameRecord> frames;
    frames.reserve(200000);
    const SteadyClock::time_point begin = SteadyClock::now();
    double start = 0.0;
    while (start < Director::kDuration) {
        if (!window.Pump()) {
            LogWarning("The benchmark was closed after {:.1f} s. No results were written.", start);
            return 1;
        }
        const double position = start * kTicksPerSecond;
        const uint32_t tick = std::min(static_cast<uint32_t>(position) + 1u, Director::kTicks);
        stage->Prepare(tick, position - std::floor(position), displayed, renderer);
        const bool drawn = renderer.Render(stage->presentation.Scene(), stage->presentation.Overlay());
        const double now = SecondsSince(begin);
        const double wait = renderer.Device().ConsumeWaitMilliseconds();
        if (drawn) frames.push_back({start, (now - start) * 1000.0, std::max((now - start) * 1000.0 - wait, 0.0), std::max(renderer.Device().GpuFrameMilliseconds(), 0.0)});
        else window.Wait(10);
        start = now;
    }
    if (frames.empty()) {
        LogError("The window had no visible area during the benchmark.");
        return 1;
    }
    WriteSummary(renderer, options, frames, start, warmup, output);
    return 0;
}

int RunCaptures(Window& window, Renderer& renderer, const World& world, const Font& font, const Options& options, const std::filesystem::path& output) {
    const auto stage = std::make_unique<Stage>(world, font);
    const std::filesystem::path directory = output / "captures";
    std::error_code ignored;
    std::filesystem::create_directories(directory, ignored);
    // Temporal filters receive a short run-up before every saved frame.
    const uint32_t lead = options.render.assetScale > 1 ? 12u : 60u;
    int failures = 0;
    for (const double time : options.captureTimes.empty() ? std::vector<double>(std::begin(kCaptureTimes), std::end(kCaptureTimes)) : options.captureTimes) {
        const auto last = static_cast<uint32_t>(time * kTicksPerSecond + 0.5);
        const uint32_t first = last > lead ? last - lead : 0u;
        stage->director.Seek(first);
        double displayed = first * kTick;
        bool interrupted = true;
        for (uint32_t tick = first + 2; tick <= last; tick += 2) {
            if (!window.Pump()) return 1;
            if (interrupted) stage->presentation.Interrupt();
            interrupted = false;
            stage->Prepare(tick, 1.0, displayed, renderer);
            if (tick + 2 > last) renderer.Device().RequestReadback();
            renderer.Render(stage->presentation.Scene(), stage->presentation.Overlay());
        }
        std::vector<uint8_t> pixels;
        uint32_t width{}, height{};
        bool saved = false;
        for (int i = 0; i < 8 && !saved; ++i) {
            if (renderer.Device().FetchReadback(pixels, width, height)) {
                const std::string path = (directory / std::format("capture_{:04.1f}s.bmp", time)).string();
                saved = SaveBitmap(path, pixels, width, height);
                if (saved) LogInfo("Saved {} ({} x {})", path, width, height);
            } else {
                renderer.Render(stage->presentation.Scene(), stage->presentation.Overlay());
            }
        }
        if (!saved) {
            LogError("The frame at {:.1f} s could not be saved.", time);
            ++failures;
        }
    }
    return failures == 0 ? 0 : 1;
}

}  // namespace bw
