// Repeatable check of everything around the flight: keys, cameras, pause, focus loss, window sizes, restart and exit.
#pragma once

#include <filesystem>

#include "app/game.h"

namespace bw {

/// Plays through window operations and key messages while the ordinary game loop runs.
/// Writes window_check.txt and one frame per window size. Returns zero when every step behaved as expected.
int RunWindowCheck(Game& game, Window& window, Renderer& renderer, const std::filesystem::path& output);

}  // namespace bw
