// Program entry: options, paths, world generation and the choice between play, benchmark and inspection modes.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <thread>

#include "app/benchmark.h"
#include "app/bitmap.h"
#include "app/game.h"
#include "app/options.h"
#include "app/scene_builder.h"
#include "app/window.h"
#include "app/window_check.h"
#include "core/log.h"
#include "world/world.h"

#include <shellapi.h>

namespace {

using namespace bw;

std::string ToUtf8(const wchar_t* text) {
    const int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<size_t>(std::max(length - 1, 0)), '\0');
    if (length > 1) WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), length, nullptr, nullptr);
    return out;
}

double SecondsSince(std::chrono::steady_clock::time_point begin) { return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count(); }

/// Messages appear in the console from which the program was started, unless the output is already redirected.
/// Returns false when nobody can read them.
bool AttachToConsole() {
    const HANDLE existing = GetStdHandle(STD_OUTPUT_HANDLE);
    if (existing != nullptr && existing != INVALID_HANDLE_VALUE && GetFileType(existing) != FILE_TYPE_UNKNOWN) return true;
    if (AttachConsole(ATTACH_PARENT_PROCESS) == 0) return false;
    FILE* stream = nullptr;
    return freopen_s(&stream, "CONOUT$", "w", stdout) == 0;
}

/// Shows aircraft designs relative to the photo camera. A single design flies level on heading 000 around which the camera can be placed.
void AddModels(SceneView& scene, const std::string& name, const std::string& state) {
    static std::vector<DamageMark> marks;
    const Quat q = scene.camera.orientation;
    const auto place = [&](AircraftType type, const Vec3d& position, const Quat& orientation) {
        AircraftView v;
        v.spec = &SpecOf(type);
        v.id = 1 + static_cast<int>(type);
        v.position = position;
        v.orientation = orientation;
        v.gear = state == "ground" ? 1.0f : (state == "gear" ? 0.62f : 0.0f);
        v.flap = state == "ground" ? 0.36f : 0.0f;
        v.propRpm.fill(state == "ground" ? 400.0f : 2400.0f);
        v.aileron = 0.35f;
        v.rockets.fill(true);
        v.integrity.fill(1.0f);
        if (state == "damaged") {
            v.lost[Index(Part::WingLeft)] = true;
            if (marks.empty()) {
                for (int i = 0; i < 24; ++i) {
                    const float t = static_cast<float>(i);
                    marks.push_back({{1.2f + 0.14f * t, 0.0f + 0.012f * t, -0.6f + 0.07f * t}, {0, 1, 0}, 0.045f, i % 5 == 0 ? MarkKind::Scorch : MarkKind::BulletHole, Part::WingRight});
                    if (i % 5 == 0) marks.back().radius = 0.5f;
                }
            }
            v.marks = marks.data();
            v.markCount = static_cast<int>(marks.size());
        }
        scene.aircraft.push_back(v);
        scene.focus = position;
    };
    if (name == "all") {
        const auto relative = [&](AircraftType type, Vec3 offset, float heading, float pitch, float bank) {
            place(type, scene.camera.position + Vec3d(q.Rotate(offset)), q * QuatFromHeadingPitchBank(Radians(heading), Radians(pitch), Radians(bank)));
        };
        relative(AircraftType::Manta, {2.0f, 5.0f, -38.0f}, 225.0f, 0.0f, 14.0f);
        relative(AircraftType::Viper, {7.5f, 0.8f, -18.0f}, 128.0f, 4.0f, -12.0f);
        relative(AircraftType::Kestrel, {-7.0f, -0.5f, -17.0f}, 200.0f, -6.0f, 12.0f);
        return;
    }
    const AircraftType type = name == "manta" ? AircraftType::Manta : (name == "viper" ? AircraftType::Viper : AircraftType::Kestrel);
    place(type, scene.camera.position + Vec3d(q.Forward()) * (type == AircraftType::Manta ? 24.0 : 15.0), {});
}

int RunPhotos(Window& window, Renderer& renderer, const World& world, const Options& options, const std::filesystem::path& directory) {
    int index = 0;
    Simulation simulation(world);
    for (const PhotoRequest& photo : options.photos) {
        SceneView scene;
        scene.camera.position = FromEna(photo.east, photo.north, photo.altitude);
        scene.camera.orientation = Quat(QuatFromHeadingPitchBank(Radians(photo.heading), Radians(photo.pitch), 0.0));
        scene.camera.verticalFov = Radians(static_cast<float>(photo.fov));
        scene.focus = scene.camera.position;
        if (options.model.empty()) AddSimulation(scene, simulation, 1.0);
        else AddModels(scene, options.model, options.modelState);
        const int frames = options.render.assetScale > 1 ? 5 : 12;   // Temporal filters settle within a few frames.
        for (int i = 0; i < frames; ++i) {
            if (!window.Pump()) return 1;
            scene.time = photo.time + i / 60.0;
            scene.deltaTime = 1.0 / 60.0;
            scene.camera.cut = i == 0;
            scene.rebuildEnvironment = i == 0;
            if (i == frames - 1) renderer.Device().RequestReadback();
            renderer.Render(scene);
        }
        std::vector<uint8_t> pixels;
        uint32_t width{}, height{};
        for (int i = 0; i < 8 && !renderer.Device().FetchReadback(pixels, width, height); ++i) renderer.Render(scene);
        const std::string file = (directory / std::format("photo_{:02}.bmp", index++)).string();
        if (!SaveBitmap(file, pixels, width, height)) LogError("The frame could not be written to {}", file);
        else LogInfo("Saved {}", file);
        for (const GpuTiming& timing : renderer.Device().Timings()) LogInfo("  {:<16} {:.2f} ms", timing.name, timing.milliseconds);
        LogInfo("  GPU frame {:.2f} ms, {} triangles, {} draw calls", renderer.Device().GpuFrameMilliseconds(), renderer.Statistics().triangles, renderer.Statistics().drawCalls);
    }
    return 0;
}

/// Start-up picture with a progress bar.
class LoadingScreen {
public:
    LoadingScreen(Window& window, Renderer& renderer, const Font& font) : window_(window), renderer_(renderer), canvas_(font) {}

    /// Returns false when the player closed the window.
    bool Show(double progress) {
        progress_ = std::max(progress_, progress);
        if (!window_.Pump()) closed_ = true;
        if (closed_ || window_.Minimized()) return !closed_;
        const SwapchainInfo& target = renderer_.Device().Swapchain();
        const float w = static_cast<float>(std::max(target.width, 1u)), h = static_cast<float>(std::max(target.height, 1u)), u = std::min(w / 1080.0f, h / 1080.0f);
        canvas_.Begin(w, h);
        canvas_.Panel(0, 0, w, h, 0, {0.022f, 0.036f, 0.055f, 1.0f});
        canvas_.Text(w * 0.5f, h * 0.47f, 46.0f * u, "BREAKWATER", {0.965f, 0.940f, 0.880f, 1.0f}, Align::Center, 0.0f);
        canvas_.Text(w * 0.5f, h * 0.47f + 40.0f * u, 15.0f * u, "HARBOR PATROL", {1.0f, 0.735f, 0.270f, 1.0f}, Align::Center, 0.0f);
        const float bar = 360.0f * u, x = (w - bar) * 0.5f, y = h * 0.47f + 78.0f * u;
        canvas_.Panel(x, y, bar, 5.0f * u, 2.5f * u, {1.0f, 1.0f, 1.0f, 0.12f});
        canvas_.Panel(x, y, std::max(bar * static_cast<float>(progress_), 5.0f * u), 5.0f * u, 2.5f * u, {1.0f, 0.735f, 0.270f, 0.9f});
        canvas_.Text(w * 0.5f, y + 32.0f * u, 11.0f * u, "PREPARING THE PATROL AREA", {0.965f, 0.940f, 0.880f, 0.55f}, Align::Center, 0.0f);
        renderer_.RenderPlain(canvas_);
        return true;
    }
    bool Closed() const { return closed_; }

private:
    Window& window_;
    Renderer& renderer_;
    Canvas canvas_;
    double progress_{};
    bool closed_{};
};

int Run(HINSTANCE instance) {
    std::vector<std::string> arguments;
    int count = 0;
    if (wchar_t** list = CommandLineToArgvW(GetCommandLineW(), &count); list != nullptr) {
        for (int i = 1; i < count; ++i) arguments.push_back(ToUtf8(list[i]));
        LocalFree(list);
    }
    std::array<wchar_t, 32768> module{};
    GetModuleFileNameW(nullptr, module.data(), static_cast<DWORD>(module.size()));
    const std::filesystem::path root = std::filesystem::path(module.data()).parent_path();
    const std::filesystem::path records = root / "records";
    std::error_code ignored;
    std::filesystem::create_directories(records, ignored);
    const bool console = AttachToConsole();
    OpenLog((records / "breakwater.log").string());

    Options options;
    if (const std::string error = ParseOptions(arguments, options); !error.empty()) {
        LogError("{}", error);
        if (!console) MessageBoxW(nullptr, L"The command line is not valid. Run run.bat --help for a list of options.", L"BREAKWATER", MB_OK | MB_ICONERROR);
        return 2;
    }
    if (options.help) {
        LogInfo("{}", OptionsHelp());
        return 0;
    }
    const std::filesystem::path output = options.outputDirectory.empty() ? records : std::filesystem::path(options.outputDirectory);
    std::filesystem::create_directories(output, ignored);

    // The window opens first so that the player sees progress while the world is generated.
    const auto begin = std::chrono::steady_clock::now();
    const auto fail = [](const std::string& message) {
        LogError("{}", message);
        const std::wstring text(message.begin(), message.end());
        MessageBoxW(nullptr, text.c_str(), L"BREAKWATER", MB_OK | MB_ICONERROR);
        return 1;
    };
    Window window;
    std::string error;
    if (!window.Create(instance, options.width, options.height, error)) return fail(error);
    const Font font;
    Renderer renderer;
    error = renderer.Initialize(instance, window.Handle(), font, options.render, {(root / "shaders").string(), (records / "pipeline.cache").string()});
    if (!error.empty()) return fail(error);
    LoadingScreen loading(window, renderer, font);
    loading.Show(0.02);
    window.Show();

    const auto world = std::make_unique<World>();
    {
        std::atomic<bool> ready{};
        std::jthread worker([&] {
            world->Generate();
            ready = true;
        });
        while (!ready && loading.Show(0.05 + 0.40 * (1.0 - std::exp(-SecondsSince(begin) / 2.5)))) window.Wait(16);
    }
    if (loading.Closed()) {
        renderer.Shutdown();
        window.Destroy();
        return 0;
    }
    renderer.CreateAssets(*world, [&](double progress) { loading.Show(0.45 + 0.55 * progress); });
    LogInfo("Ready after {:.1f} s", SecondsSince(begin));

    int result = 0;
    if (!loading.Closed()) {
        if (!options.photos.empty()) {
            result = RunPhotos(window, renderer, *world, options, output);
        } else if (options.benchmark) {
            result = RunBenchmark(window, renderer, *world, font, options, output);
        } else if (options.captures) {
            result = RunCaptures(window, renderer, *world, font, options, output);
        } else {
            const auto game = std::make_unique<Game>(window, renderer, *world, font, options, records, output);
            result = options.windowCheck ? RunWindowCheck(*game, window, renderer, output) : game->Run();
        }
    }
    renderer.Shutdown();
    window.Destroy();
    return result;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, wchar_t*, int) {
    try {
        return Run(instance);
    } catch (const std::system_error& failure) {
        // The text of system errors depends on the language of Windows, the number does not.
        LogError("Unexpected system error {} in category {}", failure.code().value(), failure.code().category().name());
    } catch (const std::bad_alloc&) {
        LogError("The system ran out of memory.");
    } catch (const std::exception& failure) {
        LogError("Unexpected failure: {}", failure.what());
    }
    return 3;
}
