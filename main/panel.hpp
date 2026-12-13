#pragma once
#include <cstdint>

namespace dial::panel {
constexpr int side = 466, rows = 12;
// Each transfer covers the widest chord in its strip with a 2 px margin.
// Check against pixel edges rather than centres. X/Y ends are exclusive.
constexpr int inset(int top, int bottom) {
    constexpr int r = side / 2;
    int dy = top >= r ? top - r : bottom <= r ? r - bottom : 0;
    int x = 0;
    while ((r - x) * (r - x) + dy * dy > r * r)
        x += 2;
    return x > 2 ? x - 4 : 0;
}
constexpr auto insets() {
    struct Table {
        uint8_t x[side]{};
    } t;
    for (int y = 0; y < side; y += rows) {
        int end = y + rows < side ? y + rows : side;
        int x = inset(y, end);
        for (int i = y; i < end; ++i)
            t.x[i] = uint8_t(x);
    }
    return t;
}
inline constexpr auto crop = insets();
static_assert(!(rows & 1) && !(side & 1));

constexpr int strips = (side + rows - 1) / rows;
struct Damage {
    uint32_t bits[strips]{};
    void mark(int y, int first, int end) {
        if (first >= end)
            return;
        int a = first < 0 ? 0 : first / 16, b = end > side ? 30 : (end + 15) / 16;
        if (a < b)
            bits[y / rows] |= (1u << b) - (1u << a);
    }
    void join(const Damage &other) {
        for (int i = 0; i < strips; i++)
            bits[i] |= other.bits[i];
    }
    // Split at the widest blank run. Small holes cost more transactions
    // than the pixels saved. Bounds are even and fit one DMA buffer.
    template <class F> void windows(int y, F f) const {
        auto mask = bits[y / rows];
        if (!mask)
            return;
        int i = __builtin_ctz(mask), j = 32 - __builtin_clz(mask);
        int gap = 4, start = i, mid = i;
        for (int k = i; k < j; k++) {
            if (mask & (1u << k)) {
                if (k - start > gap) {
                    gap = k - start;
                    mid = start;
                }
                start = k + 1;
            }
        }
        if (mid != i) {
            f(i * 16, mid * 16);
            i = mid + gap;
        }
        f(i * 16, j * 16 > side ? side : j * 16);
    }
};
// Two native RGB565 pixels to CO5300 wire order in a single transfer.
// The framebuffer, row length and column offset are all word aligned.
inline int pack(uint32_t *to, const uint16_t *src, int y, int h, int x, int end = -1) {
    typedef uint32_t Word __attribute__((may_alias));
    int width = end < 0 ? side - 2 * x : end - x;
    for (int i = 0; i < h; ++i) {
        auto *from = reinterpret_cast<const Word *>(src + (y + i) * side + x);
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 4
#endif
        for (int j = 0; j < width / 2; ++j) {
            uint32_t pair = from[j];
            *to++ = ((pair & 0xff00ff00u) >> 8) | ((pair & 0x00ff00ffu) << 8);
        }
    }
    return width;
}
} // namespace dial::panel
