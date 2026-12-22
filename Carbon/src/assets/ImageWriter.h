#pragma once

#include <string>
#include <cstdint>

namespace bw {

// Original uncompressed 24-bit BMP and uncompressed PNG image writers (zero external libraries).
bool WriteBmp24(const std::string& filePath, int width, int height, const uint8_t* rgbaPixels, bool bgraInput = false);
bool WritePngUncompressed(const std::string& filePath, int width, int height, const uint8_t* rgbaPixels, bool bgraInput = false);

} // namespace bw
