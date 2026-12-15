#pragma once
#include <algorithm>
#include <cstdint>

namespace dial::picker {
// Zero means the original palette. The field always has one channel at full intensity.
constexpr int left = 53, top = 143, width = 360, height = 80;
constexpr uint32_t presets[] = {0xff3053, 0xff8012, 0xffd321, 0x24ef8c,
                                0x00dbff, 0x407aff, 0xb15aff, 0xffffff};
constexpr bool inside(int x, int y) {
    return x >= left && x < left + width && y >= top && y < top + height;
}
constexpr uint32_t color(int x, int y) {
    int hue = std::clamp(x - left, 0, width - 1);
    int base = 210 * std::clamp(y - top, 0, height - 1) / (height - 1);
    auto channel = [=](int offset) {
        int a = (hue + offset) % 360;
        int distance = a < 180 ? 180 - a : a - 180;
        return base + (255 - base) * std::clamp(distance - 60, 0, 60) / 60;
    };
    return (channel(0) << 16) | (channel(240) << 8) | channel(120);
}
} // namespace dial::picker
