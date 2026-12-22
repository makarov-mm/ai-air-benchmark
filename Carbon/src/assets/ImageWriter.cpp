#include "assets/ImageWriter.h"
#include <fstream>
#include <vector>

namespace bw {

bool WriteBmp24(const std::string& filePath, int width, int height, const uint8_t* rgbaPixels, bool bgraInput) {
    if (width <= 0 || height <= 0 || !rgbaPixels) return false;
    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;

    const int rowStride = (width * 3 + 3) & ~3;
    const uint32_t imageSize = static_cast<uint32_t>(rowStride * height);
    const uint32_t fileSize = 54u + imageSize;

    uint8_t header[54] = {};
    header[0] = 'B';
    header[1] = 'M';
    header[2] = static_cast<uint8_t>(fileSize & 0xFFu);
    header[3] = static_cast<uint8_t>((fileSize >> 8u) & 0xFFu);
    header[4] = static_cast<uint8_t>((fileSize >> 16u) & 0xFFu);
    header[5] = static_cast<uint8_t>((fileSize >> 24u) & 0xFFu);
    header[10] = 54u;

    header[14] = 40u; // BITMAPINFOHEADER
    header[18] = static_cast<uint8_t>(width & 0xFF);
    header[19] = static_cast<uint8_t>((width >> 8) & 0xFF);
    header[20] = static_cast<uint8_t>((width >> 16) & 0xFF);
    header[21] = static_cast<uint8_t>((width >> 24) & 0xFF);

    header[22] = static_cast<uint8_t>(height & 0xFF);
    header[23] = static_cast<uint8_t>((height >> 8) & 0xFF);
    header[24] = static_cast<uint8_t>((height >> 16) & 0xFF);
    header[25] = static_cast<uint8_t>((height >> 24) & 0xFF);

    header[26] = 1u;  // Planes
    header[28] = 24u; // 24-bit BGR
    header[34] = static_cast<uint8_t>(imageSize & 0xFFu);
    header[35] = static_cast<uint8_t>((imageSize >> 8u) & 0xFFu);
    header[36] = static_cast<uint8_t>((imageSize >> 16u) & 0xFFu);
    header[37] = static_cast<uint8_t>((imageSize >> 24u) & 0xFFu);

    out.write(reinterpret_cast<const char*>(header), 54);

    std::vector<uint8_t> rowBuf(static_cast<size_t>(rowStride), 0u);
    // BMP stores bottom-up rows
    for (int y = height - 1; y >= 0; --y) {
        const uint8_t* srcRow = rgbaPixels + static_cast<size_t>(y * width * 4);
        for (int x = 0; x < width; ++x) {
            uint8_t c0 = srcRow[x * 4 + 0];
            uint8_t c1 = srcRow[x * 4 + 1];
            uint8_t c2 = srcRow[x * 4 + 2];
            if (bgraInput) {
                rowBuf[static_cast<size_t>(x * 3 + 0)] = c0;
                rowBuf[static_cast<size_t>(x * 3 + 1)] = c1;
                rowBuf[static_cast<size_t>(x * 3 + 2)] = c2;
            } else {
                rowBuf[static_cast<size_t>(x * 3 + 0)] = c2;
                rowBuf[static_cast<size_t>(x * 3 + 1)] = c1;
                rowBuf[static_cast<size_t>(x * 3 + 2)] = c0;
            }
        }
        out.write(reinterpret_cast<const char*>(rowBuf.data()), rowStride);
    }
    return out.good();
}

namespace {

uint32_t ComputeCrc32(const uint8_t* data, size_t len) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1u) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

void WriteBe32(std::vector<uint8_t>& buf, uint32_t v) {
    buf.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
    buf.push_back(static_cast<uint8_t>(v & 0xFFu));
}

void AppendPngChunk(std::vector<uint8_t>& fileBuf, const char type[4], const uint8_t* payload, size_t len) {
    WriteBe32(fileBuf, static_cast<uint32_t>(len));
    size_t crcStart = fileBuf.size();
    fileBuf.push_back(static_cast<uint8_t>(type[0]));
    fileBuf.push_back(static_cast<uint8_t>(type[1]));
    fileBuf.push_back(static_cast<uint8_t>(type[2]));
    fileBuf.push_back(static_cast<uint8_t>(type[3]));
    if (len > 0 && payload) {
        fileBuf.insert(fileBuf.end(), payload, payload + len);
    }
    uint32_t crc = ComputeCrc32(fileBuf.data() + crcStart, 4u + len);
    WriteBe32(fileBuf, crc);
}

} // namespace

bool WritePngUncompressed(const std::string& filePath, int width, int height, const uint8_t* rgbaPixels, bool bgraInput) {
    if (width <= 0 || height <= 0 || !rgbaPixels) return false;

    // Build raw scanlines (filter byte 0 + RGB triples)
    const size_t scanlineLen = 1u + static_cast<size_t>(width) * 3u;
    std::vector<uint8_t> raw(scanlineLen * static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        uint8_t* dst = raw.data() + static_cast<size_t>(y) * scanlineLen;
        dst[0] = 0u; // Filter None
        const uint8_t* src = rgbaPixels + static_cast<size_t>(y * width * 4);
        for (int x = 0; x < width; ++x) {
            if (bgraInput) {
                dst[1 + x * 3 + 0] = src[x * 4 + 2];
                dst[1 + x * 3 + 1] = src[x * 4 + 1];
                dst[1 + x * 3 + 2] = src[x * 4 + 0];
            } else {
                dst[1 + x * 3 + 0] = src[x * 4 + 0];
                dst[1 + x * 3 + 1] = src[x * 4 + 1];
                dst[1 + x * 3 + 2] = src[x * 4 + 2];
            }
        }
    }

    // Wrap raw scanlines in RFC 1950 zlib stream with uncompressed DEFLATE blocks (65535 bytes max per block)
    std::vector<uint8_t> zlibStream;
    zlibStream.reserve(raw.size() + (raw.size() / 65535u + 2u) * 5u + 8u);
    zlibStream.push_back(0x78u);
    zlibStream.push_back(0x01u);

    uint32_t s1 = 1u;
    uint32_t s2 = 0u;
    for (size_t i = 0; i < raw.size(); ++i) {
        s1 = (s1 + raw[i]) % 65521u;
        s2 = (s2 + s1) % 65521u;
    }

    size_t offset = 0;
    while (offset < raw.size()) {
        size_t chunk = std::min<size_t>(65535u, raw.size() - offset);
        bool isLast = (offset + chunk == raw.size());
        zlibStream.push_back(isLast ? 0x01u : 0x00u);
        uint16_t len16 = static_cast<uint16_t>(chunk);
        uint16_t nlen16 = static_cast<uint16_t>(~len16);
        zlibStream.push_back(static_cast<uint8_t>(len16 & 0xFFu));
        zlibStream.push_back(static_cast<uint8_t>((len16 >> 8u) & 0xFFu));
        zlibStream.push_back(static_cast<uint8_t>(nlen16 & 0xFFu));
        zlibStream.push_back(static_cast<uint8_t>((nlen16 >> 8u) & 0xFFu));
        zlibStream.insert(zlibStream.end(), raw.data() + offset, raw.data() + offset + chunk);
        offset += chunk;
    }
    WriteBe32(zlibStream, (s2 << 16u) | s1);

    std::vector<uint8_t> png;
    const uint8_t sig[8] = {137u, 80u, 78u, 71u, 13u, 10u, 26u, 10u};
    png.insert(png.end(), sig, sig + 8);

    std::vector<uint8_t> ihdr;
    WriteBe32(ihdr, static_cast<uint32_t>(width));
    WriteBe32(ihdr, static_cast<uint32_t>(height));
    ihdr.push_back(8u); // Bit depth 8
    ihdr.push_back(2u); // Color type 2 = Truecolor RGB
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    ihdr.push_back(0u);
    AppendPngChunk(png, "IHDR", ihdr.data(), ihdr.size());
    AppendPngChunk(png, "IDAT", zlibStream.data(), zlibStream.size());
    AppendPngChunk(png, "IEND", nullptr, 0u);

    std::ofstream out(filePath, std::ios::binary | std::ios::trunc);
    if (!out.is_open()) return false;
    out.write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    return out.good();
}

} // namespace bw
