// Standardized 60-second graphics benchmark and its screenshot capture variant.
#pragma once

#include <filesystem>

#include "app/options.h"
#include "app/window.h"

namespace bw {

class Font;
struct World;

/// Runs the timed sequence with real elapsed time and writes frame times and a summary. Returns the process exit code.
int RunBenchmark(Window& window, Renderer& renderer, const World& world, const Font& font, const Options& options, const std::filesystem::path& output);

/// Renders the ten standardized moments and saves them as BMP files. Nothing is timed.
int RunCaptures(Window& window, Renderer& renderer, const World& world, const Font& font, const Options& options, const std::filesystem::path& output);

const char* PresentModeName(VkPresentModeKHR mode);

}  // namespace bw
