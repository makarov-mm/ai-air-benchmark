// Command line options.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "render/renderer.h"

namespace bw {

/// Fixed camera for a single inspection frame: east, north, altitude, heading, pitch, field of view.
struct PhotoRequest {
    double east{}, north{}, altitude{};
    double heading{}, pitch{}, fov{50.0};
    double time{};
};

/// Frame saved during play or a replay. Letters after the time select the view: c cowling, v rear, f clean, d diagnostics, h controls, p pause menu.
struct SnapshotRequest {
    double time{};
    bool cowling{}, rear{}, clean{}, diagnostics{}, controls{}, paused{};
};

struct Options {
    int width{}, height{};      ///< Client size, zero selects the largest common size that fits the desktop
    bool sizeGiven{}, vsyncGiven{};
    bool benchmark{};
    bool captures{};
    bool windowCheck{};
    bool help{};
    std::optional<std::string> recordInput;   ///< Empty string selects a time-stamped file name
    std::string replayInput;
    bool fastReplay{};                        ///< Runs a replay as fast as possible without waiting for real time
    std::vector<PhotoRequest> photos;
    std::vector<double> captureTimes;         ///< Replaces the standard moments of --captures
    std::vector<SnapshotRequest> snapshots;   ///< Sorted by time
    std::string outputDirectory;
    std::string model;                        ///< Photo mode shows kestrel, viper, manta or all three designs in front of the camera
    std::string modelState;                   ///< flight, ground, damaged or gear
    RenderSettings render;
};

/// Parses the UTF-8 arguments without the program name. Returns an English error text or an empty string.
std::string ParseOptions(const std::vector<std::string>& arguments, Options& options);
std::string OptionsHelp();

}  // namespace bw
