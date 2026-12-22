// Automated tests without a window or a graphics device.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>

#include "test_pilot.h"
#include "test_support.h"

namespace {

using namespace bw;

/// Writes the inputs of a complete scripted mission for demonstration replays.
int RecordMission(const World& world, const char* path) {
    for (uint32_t attempt = 1; attempt <= 12; ++attempt) {
        auto simulation = std::make_unique<Simulation>(world);
        TestPilotOptions options;
        options.seed = attempt;
        options.startDelay = 2.0 + 0.25 * attempt;
        TestPilot pilot(options);
        InputRecording recording;
        const MissionRun run = FlyMission(*simulation, pilot, &recording, 1300.0);
        std::printf("Attempt %u: %s after %.0f s, score %d, digest %016llx\n", attempt, run.complete ? "complete" : FailureText(run.failure), run.duration, run.score, static_cast<unsigned long long>(run.digest));
        if (run.complete) return recording.Save(path) ? 0 : 1;
    }
    return 1;
}

}  // namespace

int main(int argc, char** argv) {
    const char* record = nullptr;
    const char* only = nullptr;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--record-mission") == 0 && i + 1 < argc) {
            record = argv[++i];
        } else if (std::strcmp(argv[i], "--group") == 0 && i + 1 < argc) {
            only = argv[++i];
        } else {
            std::printf("BREAKWATER tests\n  --group world|flight|weapons|mission|replay   run a single group\n  --record-mission file                        store the inputs of a scripted mission\n");
            return std::strcmp(argv[i], "--help") == 0 ? 0 : 2;
        }
    }
    const auto begin = std::chrono::steady_clock::now();
    const auto world = std::make_unique<World>();
    world->Generate();
    if (record != nullptr) return RecordMission(*world, record);

    std::printf("BREAKWATER automated tests\n");
    std::printf("\"fixture\" marks isolated situations set up directly, \"gameplay\" marks flights with ordinary control inputs.\n");
    TestReport report;
    std::error_code error;
    std::string temporary = std::filesystem::temp_directory_path(error).string();
    if (error) temporary = ".";
    const auto wanted = [&](const char* name) { return only == nullptr || std::strcmp(only, name) == 0; };
    if (wanted("world")) TestWorld(report, *world);
    if (wanted("flight")) TestFlight(report, *world);
    if (wanted("weapons")) TestWeapons(report, *world);
    if (wanted("mission")) TestMission(report, *world, temporary);
    if (wanted("replay")) TestReplay(report, *world, temporary);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    std::printf("\n%d checks, %d failed, %.1f s\n", report.Count(), report.Failures(), seconds);
    return report.Failures() == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
