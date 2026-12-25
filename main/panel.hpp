#pragma once
#include <cstdint>
#include <cstring>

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
// Keep the same logical strip boundaries in HUD. Send the short last
// strip first when mirrored, so physical panel addresses always increase.
constexpr int stripY(int index, bool reverse) {
    return (reverse ? strips - 1 - index : index) * rows;
}
// Keep precise logical extents until after projection. Rotating a mask of
// 16 x 12 tiles and then rounding to tiles again can double the transfer.
struct Instruments {
    float angle = 0;
    bool valid = false, moved = false;
    int x = 0, y = 0, step = 0, width = 0, height = 0;
    unsigned wheels = 0;
};
struct Damage {
    uint32_t bits[strips]{};
    void mark(int y, int first, int end) {
        if (first >= end)
            return;
        int a = first < 0 ? 0 : first / 16, b = end > side ? 30 : (end + 15) / 16;
        if (a < b)
            bits[y / rows] |= (1u << b) - (1u << a);
    }
    bool empty() const {
        for (auto mask : bits)
            if (mask)
                return false;
        return true;
    }
    // The LCD has to accept CASET, RASET and RAMWR before a new rectangle.
    // A lab8.0 full transfer took 22.65 ms for 39 strips at 40 MHz x 4,
    // about 130 us (1300 pixels) per window above payload time. Combine
    // adjacent regions only when a larger payload costs less than a restart.
    static constexpr int overhead = 1300;
    static constexpr int capacity = side * rows;

    template<class Emit>
    static int band(uint32_t mask, int top, int bottom, int margin, Emit emit) {
        int cost = 0;
        const int h = bottom - top;
        const int limit = (capacity / h) & ~1;
        while (mask) {
            int x = __builtin_ctz(mask) * 16;
            int end = x + 16;
            mask &= mask - 1;
            while (mask) {
                const int next = __builtin_ctz(mask) * 16;
                if ((next - end) * h > overhead) break;
                end = next + 16;
                mask &= mask - 1;
            }
            if (x < margin) x = margin;
            if (end > side - margin) end = side - margin;
            for (; x < end; x += limit) {
                const int w = end - x > limit ? limit : end - x;
                cost += overhead + w * h;
                emit(x, top, w, h);
            }
        }
        return cost;
    }
    template<class Emit>
    void rectangles(bool full, bool reverse, Emit emit) const {
        if (full) {
            for (int i = 0; i < strips; ++i) {
                const int y = stripY(i, reverse), margin = crop.x[y];
                emit(margin, y, side - 2 * margin, y + rows > side ? side - y : rows);
            }
            return;
        }
        // A shortest path through 39 logical strips. Every proposed grouping
        // includes all damaged cells and fits the original internal DMA buffers.
        int best[strips+1];
        uint8_t prev[strips+1];
        best[0] = 0;
        for (int j = 1; j <= strips; ++j) {
            const int bottom = j == strips ? side : j * rows;
            best[j] = 0x3fffffff;
            uint32_t merged = 0;
            int margin = side;
            for (int i = j-1; i >= 0 && j-i <= 4; --i) {
                const int top = i*rows;
                merged |= bits[i];
                if (margin > crop.x[top]) margin = crop.x[top];
                const int cost = best[i] + band(merged, top, bottom, margin, [](int,int,int,int){});
                if (cost < best[j]) {
                    best[j] = cost;
                    prev[j] = uint8_t(i);
                }
                if (!merged) break;
            }
        }
        uint8_t ends[strips];
        int n = 0;
        for (int j = strips; j; j = prev[j]) ends[n++] = uint8_t(j);
        for (int k = 0; k < n; ++k) {
            const int j = ends[reverse ? k : n-1-k];
            const int i = prev[j];
            uint32_t merged = 0;
            int margin = side;
            for (int a = i; a < j; ++a) {
                merged |= bits[a];
                if (margin > crop.x[a*rows]) margin = crop.x[a*rows];
            }
            band(merged, i*rows, j == strips ? side : j*rows, margin, emit);
        }
    }
};
// Two native RGB565 pixels to CO5300 wire order in a single transfer.
// The framebuffer, row length and column offset are all word aligned.
// Reflect both the strip's destination and its row order. This also
// works for the 10-row final strip and disjoint partial update windows.
constexpr int panelY(int y, int h, bool hud) {
    return hud ? side - y - h : y;
}
inline int pack(uint32_t *to, const uint16_t *src, int y, int h, int x, int end = -1, bool hud = false) {
    typedef uint32_t Word __attribute__((may_alias));
    int width = end < 0 ? side - 2 * x : end - x;
    int row = hud ? y + h - 1 : y;
    for (int i = 0; i < h; ++i, row += hud ? -1 : 1) {
        auto *from = reinterpret_cast<const Word *>(src + row * side + x);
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
// A zero border lets the interpolator read the last row and column
// without a per-pixel branch. R, G and B each own a ten-bit lane. In
// each lane four 8-bit intensities can be summed without carrying.
constexpr int pitch=side/2+1;
constexpr uint32_t lanes(unsigned r,unsigned g,unsigned b) {
    return r<<20 | g<<10 | b;
}
template<int shift> inline uint16_t to565(uint32_t v) {
    return ((v>>(12+shift))&0xf800) | ((v>>(7+shift))&0x07e0) | ((v>>(3+shift))&31);
}
struct Quad { uint16_t tl,tr,bl,br; };
// Interpolate in source space, then round once to RGB565. A fixed
// ordered pattern adds intermediate levels on the OLED. At 0 all four
// pixels remain exactly black. The pattern never changes between frames.
inline Quad sampleMovieQuad(const uint32_t *p) {
    const uint32_t a=p[0], b=p[1], c=p[pitch], d=p[pitch+1];
    return {to565<0>(a+lanes(1,0,1)),
            to565<1>(a+b+lanes(10,4,10)),
            to565<1>(a+c+lanes(14,6,14)),
            to565<2>(a+b+c+d+lanes(12,4,12))};
}
inline uint32_t wire(uint16_t l,uint16_t r) {
    return __builtin_bswap32((uint32_t(l)<<16)|r);
}
inline void packMovie(uint32_t *dst, const uint16_t *source, int x, int y, int w, int h, bool hud) {
    typedef uint32_t Sample __attribute__((may_alias));
    const int stride=w/2;
    const int row=hud?(y+h)/2-1:y/2;
    auto src=reinterpret_cast<const Sample*>(source)+row*pitch+x/2;
    for (int k=0;k<h;k+=2) {
        auto *first=hud?dst+stride:dst;
        auto *second=hud?dst:dst+stride;
        for (int i=0;i<stride;++i) {
            const auto q=sampleMovieQuad(src+i);
            first[i]=wire(q.tl,q.tr);
            second[i]=wire(q.bl,q.br);
        }
        if(k+2<h)src+=hud?-pitch:pitch;
        dst+=w;
    }
}
} // namespace dial::panel
