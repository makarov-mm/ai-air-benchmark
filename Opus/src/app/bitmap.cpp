#include "app/bitmap.h"

#include <fstream>
#include <vector>

namespace bw {

bool SaveBitmap(const std::string& path, std::span<const uint8_t> bgra, uint32_t width, uint32_t height) {
    if (bgra.size() < static_cast<size_t>(width) * height * 4) return false;
    const uint32_t stride = (width * 3 + 3) & ~3u, imageSize = stride * height;
    std::vector<uint8_t> out;
    out.reserve(54 + imageSize);
    const auto put16 = [&](uint32_t v) {
        out.push_back(static_cast<uint8_t>(v));
        out.push_back(static_cast<uint8_t>(v >> 8));
    };
    const auto put32 = [&](uint32_t v) {
        put16(v & 0xFFFF);
        put16(v >> 16);
    };
    put16(0x4D42);
    put32(54 + imageSize);
    put32(0);
    put32(54);
    put32(40);
    put32(width);
    put32(height);
    put16(1);
    put16(24);
    put32(0);
    put32(imageSize);
    put32(3780);
    put32(3780);
    put32(0);
    put32(0);
    for (uint32_t row = 0; row < height; ++row) {
        const uint8_t* source = bgra.data() + static_cast<size_t>(height - 1 - row) * width * 4;
        for (uint32_t x = 0; x < width; ++x) out.insert(out.end(), {source[x * 4], source[x * 4 + 1], source[x * 4 + 2]});
        out.resize(54 + static_cast<size_t>(row + 1) * stride);
    }
    std::ofstream file(path, std::ios::binary);
    file.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return file.good();
}

}  // namespace bw
