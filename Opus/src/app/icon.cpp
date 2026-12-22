#include "app/icon.h"

#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/math.h"

namespace bw {
namespace {

/// Eight-pointed star with long points along the axes. The coordinates run from -1 to 1.
bool InsideStar(float x, float y) {
    constexpr float kLong = 0.80f, kShort = 0.46f, kWaist = 0.28f, kSector = kPiF / 8.0f;
    const float r = std::sqrt(x * x + y * y);
    // The symmetry maps every direction to the sector between a long and a short point.
    float angle = std::fmod(std::abs(std::atan2(y, x)), kPiF * 0.5f);
    angle = std::min(angle, kPiF * 0.5f - angle);
    const Vec2 p{r * std::cos(angle), r * std::sin(angle)}, waist{kWaist * std::cos(kSector), kWaist * std::sin(kSector)};
    const Vec2 tip = angle < kSector ? Vec2{kLong, 0.0f} : Vec2{kShort * std::cos(2.0f * kSector), kShort * std::sin(2.0f * kSector)};
    const Vec2 a = angle < kSector ? tip : waist, b = angle < kSector ? waist : tip;
    return Cross(b - a, p - a) > 0.0f;
}

}  // namespace

HICON CreateEmblemIcon(int size) {
    constexpr int kSamples = 5;
    constexpr Vec3 kNavy{18.0f, 38.0f, 84.0f}, kWhite{244.0f, 244.0f, 238.0f};
    const auto side = static_cast<size_t>(size);
    const size_t maskRow = (side + 31) / 32 * 4;
    // Layout of an icon resource: header, color rows from the bottom up, transparency mask
    BITMAPINFOHEADER header{};
    header.biSize = sizeof(header);
    header.biWidth = size;
    header.biHeight = size * 2;
    header.biPlanes = 1;
    header.biBitCount = 32;
    std::vector<uint8_t> data(sizeof(header) + side * side * 4 + maskRow * side);
    std::memcpy(data.data(), &header, sizeof(header));
    uint8_t* pixel = data.data() + sizeof(header);
    for (int row = 0; row < size; ++row) {
        for (int column = 0; column < size; ++column, pixel += 4) {
            Vec3 sum;
            float covered = 0.0f;
            for (int i = 0; i < kSamples * kSamples; ++i) {
                const float x = (static_cast<float>(column) + (static_cast<float>(i % kSamples) + 0.5f) / kSamples) / static_cast<float>(size) * 2.0f - 1.0f;
                const float y = (static_cast<float>(row) + (static_cast<float>(i / kSamples) + 0.5f) / kSamples) / static_cast<float>(size) * 2.0f - 1.0f;
                const float r = std::sqrt(x * x + y * y);
                if (r > 0.98f) continue;
                covered += 1.0f;
                sum += r > 0.88f || InsideStar(x, y) ? kWhite : kNavy;
            }
            if (covered <= 0.0f) continue;
            const Vec3 color = sum * (1.0f / covered);
            pixel[0] = static_cast<uint8_t>(color.z);
            pixel[1] = static_cast<uint8_t>(color.y);
            pixel[2] = static_cast<uint8_t>(color.x);
            pixel[3] = static_cast<uint8_t>(covered / (kSamples * kSamples) * 255.0f);
        }
    }
    return CreateIconFromResourceEx(data.data(), static_cast<DWORD>(data.size()), TRUE, 0x00030000, size, size, LR_DEFAULTCOLOR);
}

}  // namespace bw
