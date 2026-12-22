#include "app/options.h"

#include <algorithm>
#include <charconv>
#include <format>

namespace bw {
namespace {

bool ParseInt(const std::string& text, int lo, int hi, int& out) {
    int value{};
    const auto [end, code] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (code != std::errc{} || end != text.data() + text.size() || value < lo || value > hi) return false;
    out = value;
    return true;
}

bool ParseQuality(const std::string& text, Quality& out) {
    if (text == "low") out = Quality::Low;
    else if (text == "medium") out = Quality::Medium;
    else if (text == "high") out = Quality::High;
    else return false;
    return true;
}

bool ParsePhoto(const std::string& text, PhotoRequest& photo) {
    double* const fields[] = {&photo.east, &photo.north, &photo.altitude, &photo.heading, &photo.pitch, &photo.fov, &photo.time};
    size_t begin = 0, index = 0;
    while (begin <= text.size() && index < std::size(fields)) {
        const size_t comma = std::min(text.find(',', begin), text.size());
        const auto [end, code] = std::from_chars(text.data() + begin, text.data() + comma, *fields[index]);
        if (code != std::errc{} || end != text.data() + comma) return false;
        ++index;
        begin = comma + 1;
    }
    return index >= 5 && begin > text.size();
}

/// Comma separated list such as 5,42.5c,61v.
bool ParseSnapshots(const std::string& text, std::vector<SnapshotRequest>& out) {
    size_t begin = 0;
    while (begin < text.size()) {
        const size_t comma = std::min(text.find(',', begin), text.size());
        SnapshotRequest request;
        const char* const last = text.data() + comma;
        auto [end, code] = std::from_chars(text.data() + begin, last, request.time);
        if (code != std::errc{} || request.time < 0.0) return false;
        for (; end != last; ++end) {
            if (*end == 'c') request.cowling = true;
            else if (*end == 'v') request.rear = true;
            else if (*end == 'f') request.clean = true;
            else if (*end == 'd') request.diagnostics = true;
            else if (*end == 'h') request.controls = true;
            else if (*end == 'p') request.paused = true;
            else return false;
        }
        out.push_back(request);
        begin = comma + 1;
    }
    std::stable_sort(out.begin(), out.end(), [](const SnapshotRequest& a, const SnapshotRequest& b) { return a.time < b.time; });
    return !out.empty();
}

}  // namespace

std::string OptionsHelp() {
    return "BREAKWATER command line options\n"
           "  --width N --height N          client size in pixels, for example 1080 and 1920 for portrait.\n"
           "                                Default: 1920 x 1080 or the largest smaller size that fits the desktop\n"
           "  --benchmark                   run the standardized 60-second graphics benchmark\n"
           "  --captures                    save the ten standardized benchmark frames as BMP files\n"
           "  --at T[,T...]                 other moments for --captures in seconds\n"
           "  --record-input [file]         save the player's control changes by physics tick\n"
           "  --replay-input file           feed recorded controls through the normal simulation\n"
           "  --fast                        replay without waiting for real time and exit at the end\n"
           "  --snapshots T[,T...]          save frames at these simulation times in seconds, letters after a time select\n"
           "                                the view: c cowling, v rear, f clean display, d diagnostics, h controls,\n"
           "                                p pause menu\n"
           "  --window-check                test keys, menus, focus loss and window sizes in a running game and exit\n"
           "  --shadows low|medium|high     shadow map resolution and filtering\n"
           "  --clouds low|medium|high      cloud sampling density\n"
           "  --reflections low|medium|high reflection cube resolution\n"
           "  --samples 1|2|4|8             multisample count\n"
           "  --vsync on|off                synchronize presentation with the display\n"
           "  --validation                  enable the Vulkan validation layer when installed\n"
           "  --device N                    use the Nth Vulkan device\n"
           "  --photo E,N,ALT,HDG,PITCH[,FOV[,TIME]]  save one frame from a fixed camera and exit, may be repeated\n"
           "  --model name[:state]          show kestrel, viper, manta or all in front of the photo camera\n"
           "                                states: flight, ground, gear, damaged\n"
           "  --output directory            destination of benchmark results and saved frames\n"
           "  --help                        show this text\n";
}

std::string ParseOptions(const std::vector<std::string>& arguments, Options& options) {
    size_t i = 0;
    const auto next = [&](std::string& value) {
        if (i + 1 >= arguments.size()) return false;
        value = arguments[++i];
        return true;
    };
    for (; i < arguments.size(); ++i) {
        const std::string& name = arguments[i];
        std::string value;
        const std::string invalid = std::format("Invalid or missing value for {}.", name);
        if (name == "--width" || name == "--height") {
            if (!next(value) || !ParseInt(value, name == "--width" ? 320 : 240, 7680, name == "--width" ? options.width : options.height)) return invalid;
            options.sizeGiven = true;
        } else if (name == "--benchmark") {
            options.benchmark = true;
        } else if (name == "--captures") {
            options.captures = true;
        } else if (name == "--window-check") {
            options.windowCheck = true;
        } else if (name == "--at") {
            std::vector<SnapshotRequest> moments;
            if (!next(value) || !ParseSnapshots(value, moments)) return invalid;
            for (const SnapshotRequest& moment : moments) options.captureTimes.push_back(moment.time);
        } else if (name == "--record-input") {
            options.recordInput = "";
            if (i + 1 < arguments.size() && !arguments[i + 1].starts_with("--")) options.recordInput = arguments[++i];
        } else if (name == "--replay-input") {
            if (!next(options.replayInput)) return invalid;
        } else if (name == "--fast") {
            options.fastReplay = true;
        } else if (name == "--snapshots") {
            if (!next(value) || !ParseSnapshots(value, options.snapshots)) return invalid;
        } else if (name == "--shadows") {
            if (!next(value) || !ParseQuality(value, options.render.shadows)) return invalid;
        } else if (name == "--clouds") {
            if (!next(value) || !ParseQuality(value, options.render.clouds)) return invalid;
        } else if (name == "--reflections") {
            if (!next(value) || !ParseQuality(value, options.render.reflections)) return invalid;
        } else if (name == "--samples") {
            if (!next(value) || !ParseInt(value, 1, 8, options.render.samples) || (options.render.samples & (options.render.samples - 1)) != 0) return invalid;
        } else if (name == "--vsync") {
            if (!next(value) || (value != "on" && value != "off")) return invalid;
            options.render.vsync = value == "on";
            options.vsyncGiven = true;
        } else if (name == "--validation") {
            options.render.validation = true;
        } else if (name == "--device") {
            if (!next(value) || !ParseInt(value, 0, 64, options.render.device)) return invalid;
        } else if (name == "--asset-scale") {
            if (!next(value) || !ParseInt(value, 1, 16, options.render.assetScale)) return invalid;
        } else if (name == "--photo") {
            PhotoRequest photo;
            if (!next(value) || !ParsePhoto(value, photo)) return invalid;
            options.photos.push_back(photo);
        } else if (name == "--model") {
            if (!next(value)) return invalid;
            const size_t colon = value.find(':');
            options.model = value.substr(0, colon);
            options.modelState = colon == std::string::npos ? "flight" : value.substr(colon + 1);
        } else if (name == "--output") {
            if (!next(options.outputDirectory)) return invalid;
        } else if (name == "--help" || name == "-h" || name == "/?") {
            options.help = true;
        } else {
            return std::format("Unknown option {}. Use --help for a list.", name);
        }
    }
    // Both benchmark variants use full HD unless a size is given. The timed run is not capped by the display.
    if ((options.benchmark || options.captures) && !options.sizeGiven) {
        options.width = 1920;
        options.height = 1080;
    }
    if (options.benchmark && !options.vsyncGiven) options.render.vsync = false;
    return {};
}

}  // namespace bw
