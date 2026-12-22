#pragma once

#include <cstdint>
#include <string>
#include <fstream>
#include <vector>

namespace bw {

// Original uncompressed 24-bit BMP writer (input: top-to-bottom RGBA8 pixels)
inline bool WriteBMPFromRGBA8(const std::string& path, int width, int height, const uint8_t* rgba, bool bgraInput = false) {
    if (width <= 0 || height <= 0 || !rgba) return false;
    const int rowStride = ((width * 3 + 3) / 4) * 4;
    const uint32_t pixelDataSize = static_cast<uint32_t>(rowStride * height);
    const uint32_t fileSize = 54u + pixelDataSize;

    uint8_t header[54] = {};
    header[0] = 'B';
    header[1] = 'M';
    header[2] = static_cast<uint8_t>(fileSize & 0xFF);
    header[3] = static_cast<uint8_t>((fileSize >> 8) & 0xFF);
    header[4] = static_cast<uint8_t>((fileSize >> 16) & 0xFF);
    header[5] = static_cast<uint8_t>((fileSize >> 24) & 0xFF);
    header[10] = 54;
    header[14] = 40;
    header[18] = static_cast<uint8_t>(width & 0xFF);
    header[19] = static_cast<uint8_t>((width >> 8) & 0xFF);
    header[20] = static_cast<uint8_t>((width >> 16) & 0xFF);
    header[21] = static_cast<uint8_t>((width >> 24) & 0xFF);
    header[22] = static_cast<uint8_t>(height & 0xFF);
    header[23] = static_cast<uint8_t>((height >> 8) & 0xFF);
    header[24] = static_cast<uint8_t>((height >> 16) & 0xFF);
    header[25] = static_cast<uint8_t>((height >> 24) & 0xFF);
    header[26] = 1;
    header[28] = 24;
    header[34] = static_cast<uint8_t>(pixelDataSize & 0xFF);
    header[35] = static_cast<uint8_t>((pixelDataSize >> 8) & 0xFF);
    header[36] = static_cast<uint8_t>((pixelDataSize >> 16) & 0xFF);
    header[37] = static_cast<uint8_t>((pixelDataSize >> 24) & 0xFF);

    std::ofstream f(path, std::ios::binary);
    if (!f.is_open()) return false;
    f.write(reinterpret_cast<const char*>(header), sizeof(header));

    std::vector<uint8_t> row(static_cast<size_t>(rowStride), 0);
    for (int y = height - 1; y >= 0; --y) {
        const uint8_t* src = rgba + static_cast<size_t>(y) * static_cast<size_t>(width) * 4u;
        for (int x = 0; x < width; ++x) {
            if (bgraInput) {
                row[static_cast<size_t>(x) * 3u + 0u] = src[static_cast<size_t>(x) * 4u + 0u];
                row[static_cast<size_t>(x) * 3u + 1u] = src[static_cast<size_t>(x) * 4u + 1u];
                row[static_cast<size_t>(x) * 3u + 2u] = src[static_cast<size_t>(x) * 4u + 2u];
            } else {
                row[static_cast<size_t>(x) * 3u + 0u] = src[static_cast<size_t>(x) * 4u + 2u];
                row[static_cast<size_t>(x) * 3u + 1u] = src[static_cast<size_t>(x) * 4u + 1u];
                row[static_cast<size_t>(x) * 3u + 2u] = src[static_cast<size_t>(x) * 4u + 0u];
            }
        }
        f.write(reinterpret_cast<const char*>(row.data()), rowStride);
    }
    return f.good();
}

} // namespace bw
