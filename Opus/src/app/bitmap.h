// Minimal BMP writer for captured frames.
#pragma once

#include <cstdint>
#include <span>
#include <string>

namespace bw {

/// Writes 32-bit BGRA pixels, top row first, as a 24-bit bitmap file.
bool SaveBitmap(const std::string& path, std::span<const uint8_t> bgra, uint32_t width, uint32_t height);

}  // namespace bw
