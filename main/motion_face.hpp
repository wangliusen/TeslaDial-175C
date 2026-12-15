#pragma once
#include "faces.hpp"
#include <cmath>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "halo_worker.hpp"
#include "panel.hpp"
#endif

// Included by faces.cpp only. Both native and WASM use this scanline renderer.
// All user-supplied values have passed FacePack::valid before reaching this file.
namespace dial::kinetic {
static constexpr uint16_t outline[12 * 320][6] = {
#include "round.inc"
};
static inline uint16_t blend(uint16_t a, uint16_t b, unsigned amount) {
    constexpr uint32_t mask = 0x07e0f81f;
    uint32_t x = (uint32_t(a) * 0x10001) & mask, y = (uint32_t(b) * 0x10001) & mask;
    uint32_t z = ((x * (32 - amount) + y * amount) >> 5) & mask;
    return uint16_t(z | (z >> 16));
}
static uint16_t tint(const MotionSpec &m, unsigned v) {
    for (unsigned i = 1; i < m.stops; ++i) {
        auto a = m.colors[i - 1], b = m.colors[i];
        if (v < b.speed)
            return blend(rgb(a.color), rgb(b.color), 32 * (v - a.speed) / (b.speed - a.speed));
    }
    return rgb(m.colors[m.stops - 1].color);
}
static constexpr uint8_t material[diameter * diameter] = {
#include "summer_material.inc"
};

static inline uint16_t rgb8(unsigned r, unsigned g, unsigned b) {
    return uint16_t(((r * 31 + 127) / 255 << 11) | ((g * 63 + 127) / 255 << 5) | ((b * 31 + 127) / 255));
}
static uint16_t ramp(uint16_t a, uint16_t b, int t, int n) {
    return blend(a, b, unsigned(std::clamp((32 * t + n / 2) / n, 0, 32)));
}
static void palette(uint16_t *table, uint16_t accent, const MotionSpec &m) {
    for (int i = 0; i < 64; i++)
        table[i] = m.blackBase ? black : rgb8(i * 4 + 3, i * 4 + 2, i * 4 + 4);
    // Hue-preserving core, saturated shoulder and narrow warm/cool white lip.
    auto cool = (accent & 31) > (accent >> 11);
    uint16_t edge = blend(accent, cool ? rgb(0x396fff) : rgb(0xff3c16), 6);
    for (int i = 0; i <= 191; i++) {
        // Suppress the dim side spill in the black variant. Keep the
        // saturated lower light guide and the narrow lip at full intensity.
        const int emission = m.blackBase ? std::max(0, (i - 32) * 191 / 159) : i;
        int k = (emission * int(m.glow) + 50) / 100;
        uint16_t c;
        if (k < 22)
            c = black;
        else if (k < 114)
            c = ramp(black, accent, (k - 22) * (k - 22), 92 * 92);
        else if (k < 151)
            c = ramp(accent, edge, k - 114, 37);
        else if (k < 173)
            c = ramp(edge, blend(accent, snow, 8), k - 151, 22);
        else
            c = ramp(blend(accent, snow, 8), snow, k - 173, 18);
        table[64 + i] = c;
    }
}
// Remember just the needle pixels, so a speed change can restore the scale
// without repainting the bezel. A radial line spans <= 124 major-axis steps.
struct Trail {
    struct Entry {
        uint16_t x, y, ink;
    };
    Entry points[520];
    unsigned used = 0;
    uint16_t edge[panel::strips]{};
    void record(int x, int y, uint16_t ink) {
        auto &limit = edge[y / panel::rows];
        limit = std::max<int>(limit, std::min(x + 1, diameter - x));
        if (used < 520)
            points[used++] = {uint16_t(x), uint16_t(y), ink};
    }
    void undo(Paint &g, panel::Damage &mask) {
        while (used) {
            auto p = points[--used];
            g.frameBuffer()[p.y * g.rowStride() + p.x] = p.ink;
            mask.mark(p.y, p.x, p.x + 1);
        }
    }
};
static void spoke(Paint &g, float angle, int low, int high, uint16_t color, bool needle, Trail *save = nullptr,
                  int begin = 0, int end = diameter) {
    float u = std::sin(angle), v = -std::cos(angle);
    // Antialias across the minor axis, walking the major axis exactly once.
    bool vertical = std::abs(v) >= std::abs(u);
    float major = vertical ? v : u, slope = (vertical ? u : v) / major;
    int sign = major < 0 ? -1 : 1;
    int first = int(low * std::abs(major) + .5f), last = int(high * std::abs(major) + .5f);
    for (int i = first; i <= last; i++) {
        int a = 233 + sign * i;
        int q = int((233 + sign * i * slope) * 32);
        int b = q >> 5;
        int alpha = needle ? 12 + (i - first) * 20 / (last - first + 1) : 30;
        for (int k = -1; k <= 2; k++) {
            int w = std::clamp(45 - std::abs((b + k) * 32 - q), 0, 32);
            if (!w)
                continue;
            int x = vertical ? b + k : a, y = vertical ? a : b + k;
            if (y < begin || y >= end)
                continue;
            auto &p = g.frameBuffer()[y * g.rowStride() + x];
            if (save)
                save->record(x, y, p);
            p = blend(p, color, w * alpha / 32);
        }
    }
}
template <class F> static void bands(F fn) {
#ifdef ESP_PLATFORM
    HaloWorker::dispatch([](void *ctx, unsigned part) { (*static_cast<F *>(ctx))(part); }, &fn);
#else
    fn(0);
    fn(1);
#endif
}
static void baseLayer(Paint &g, const MotionSpec &m, uint16_t accent) {
    uint16_t table[256];
    palette(table, accent, m);
    bands([&](int part) {
        for (int y = part * 233; y < (part + 1) * 233; y++) {
            auto row = g.frameBuffer() + y * g.rowStride();
            if (m.blackBase && y < 233) {
                std::memset(row, 0, diameter * sizeof(*row));
                continue;
            }
            auto map = material + y * diameter;
            for (int x = 0; x < diameter; x += 2) {
                uint32_t pair = table[map[x]] | (uint32_t(table[map[x + 1]]) << 16);
                std::memcpy(row + x, &pair, 4);
            }
        }
    });
}
static void ticks(Paint &g, const MotionSpec &m, int begin = 0, int end = diameter) {
    constexpr float half = 1.81514242f;
    for (unsigned i = 0; i < m.ticks; i++) {
        float a = m.ticks == 1 ? 0 : -half + 2 * half * i / (m.ticks - 1);
        if (begin > 0 && std::abs(a) < 1.43f)
            continue;
        auto base = blend(black, rgb(m.scale), int(7 + 25 * std::max(0.f, std::cos(a))));
        spoke(g, a, 183, 201, base, false, nullptr, begin, end);
    }
}
static void hand(Paint &g, const MotionSpec &m, int key, uint16_t accent, Trail *save) {
    if (save)
        std::fill_n(save->edge, panel::strips, 0);
    if (!m.needle || key == 1000 || key < 0)
        return;
    constexpr float half = 1.81514242f;
    float theta = -half + 2 * half * std::clamp(key, 0, int(m.maxSpeed)) / m.maxSpeed;
    float n = std::clamp((std::abs(theta) - .35f) / .31f, 0.f, 1.f);
    spoke(g, theta, 181 - int(86 * n * n * (3 - 2 * n)), 218, blend(accent, snow, 28), true, save);
}
#if defined(ESP_PLATFORM) || defined(TEST_INCREMENTAL)
// Repaint contiguous bands of the light guide over eight frames. The current
// target replaces an old target without restarting an unfinished sweep.
static void relight(Paint &g, const MotionSpec &m, uint16_t accent, int part, panel::Damage &extra) {
    constexpr int edges[] = {216, 288, 324, 348, 372, 396, 420, 444, 466};
    int top = edges[part], bottom = edges[part + 1];
    if (m.blackBase && top == 216)
        top = 233;
    uint16_t table[256];
    palette(table, accent, m);
    for (int y = top; y < bottom; y++) {
        auto row = g.frameBuffer() + y * g.rowStride();
        auto map = material + y * diameter;
        int l = panel::crop.x[y], end = y < 264   ? 72
                                        : y < 288 ? 98
                                        : y < 312 ? 117
                                        : y < 324 ? 139
                                        : y < 348 ? 167
                                                  : 233;
        // Below the scale, only the outer material can emit colored light.
        if (m.blackBase && part)
            end = std::min(end, y < 312 ? 80 : y < 336 ? 104 : y < 360 ? 136 : y < 372 ? 152 : y < 384 ? 176 : 233);
        for (int x = l; x < end; x++) {
            row[x] = table[map[x]];
            row[465 - x] = table[map[465 - x]];
        }
        extra.mark(y, l, end);
        extra.mark(y, 466 - end, 466 - l);
    }
    if (part == 0)
        ticks(g, m, top, bottom);
}
#endif
// The UI task owns the cache. An untransformed home frame can leave the
// stationary outer region in the LCD's GRAM. Switching screens, losing data,
// changing face/needle/paint, or turning the panel invalidates the shortcut.
static const uint16_t *background(Paint &g, const MotionSpec &m, uint16_t accent, int speed, bool parked,
                                  const FacePack &pack, FaceAnimation *state, panel::Damage &extra) {
#if defined(ESP_PLATFORM) || defined(TEST_INCREMENTAL)
    if (g.incremental && state) {
#ifdef TEST_INCREMENTAL
        static uint16_t backing[diameter * diameter];
        auto *plate = backing;
#else
        static auto *plate = static_cast<uint16_t *>(
            heap_caps_aligned_alloc(64, diameter * diameter * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#endif
        if (plate) {
            static Trail trail;
            static int sweep = 0;
            static uint16_t lastTint = 0;
            int key = parked ? 1000 : speed;
            bool reuse = state->cached && state->plateCRC == pack.crc;
            Paint back(plate, diameter);
            if (!reuse) {
                baseLayer(back, m, accent);
                ticks(back, m);
                state->cached = true;
                state->plateCRC = pack.crc;
                state->bandsLeft = 0;
                lastTint = accent;
                trail.used = 0;
                sweep = 0;
                hand(back, m, key, accent, &trail);
            } else {
                bool changed = state->plateSpeed != key;
                if (lastTint != accent) {
                    state->bandsLeft = 8;
                    lastTint = accent;
                }
                bool pointer = changed || (state->bandsLeft && sweep == 0);
                if (pointer)
                    trail.undo(back, extra);
                if (state->bandsLeft) {
                    relight(back, m, accent, sweep, extra);
                    sweep = (sweep + 1) % 8;
                    --state->bandsLeft;
                }
                if (pointer) {
                    hand(back, m, key, accent, &trail);
                    for (unsigned i = 0; i < trail.used; i++) {
                        auto &p = trail.points[i];
                        extra.mark(p.y, p.x, p.x + 1);
                    }
                }
            }
            state->needleEdges = trail.edge;
            state->plateSpeed = key;
            state->partial = reuse;
            // Composite into row-local RAM. The panel owns untouched regions.
            if (!reuse)
                std::memcpy(g.frameBuffer(), plate, diameter * diameter * 2);
            return plate;
        }
    }
#endif
    (void)pack;
    (void)extra;
    if (state)
        state->cached = state->partial = false;
    baseLayer(g, m, accent);
    ticks(g, m);
    hand(g, m, parked ? 1000 : speed, accent, nullptr);
    if (state)
        state->bandsLeft = 0;
    return nullptr;
}
struct Digit {
    int x, y, code; // Q4 origin, integer glyph id
};
struct Reading {
    int count, height, width;
    Digit digits[3];
};
static Reading layout(int speed, const MotionSpec &m, float phase, float bank) {
    int n = speed == 1000 ? 1 : speed >= 100 ? 3 : speed >= 10 ? 2 : 1;
    int h = n == 3 ? m.triple : m.height;
    Reading result{n, h, 0, {}};
    int width = 0;
    // The same pair spacing and 538/800 span limit as the SVG master.
    for (int j = n - 1; j >= 0; --j) {
        int code = speed == 1000 ? 10 : speed % 10;
        speed /= 10;
        int w = code == 1 && !m.custom ? 119 : 250;
        float z = j - (n - 1) * .5f;
        float wave = std::sin(phase - .42f * z);
        float bob = wave * m.amplitude * .076f;
        float step = n == 3 ? m.stagger * .39f : float(m.stagger);
        int center = m.reverseLayout ? 229 : code == 10 ? 253 : 260;
        if (m.custom)
            center = 233;
        width += w;
        result.digits[j] = {-width, int(std::lround(16 * (center - h * .5f - z * step + bob))), code};
        if (j) {
            int left = speed % 10;
            width += m.custom                                                                     ? 12
                     : code == 1 || left == 1                                                     ? 14
                     : code == 2 || code == 3 || code == 4 || code == 5 || code == 9 || left == 4 ? -21
                                                                                                  : -39;
        }
    }
    result.width = std::min(250 * h / 320, 313 * 250 / width);
    float sway = std::sin(phase + .24f) * m.amplitude * .035f;
    sway += bank * 1.4f;
    for (int j = 0; j < n; j++) {
        auto &d = result.digits[j];
        d.x = int(std::lround(
            16 * (233 + sway + bank * (j - (n - 1) * .5f) + (d.x + width * .5f) * result.width / 250)));
    }
    return result;
}
// Horizontal scan coverage with subpixel boundaries.
static inline void span(uint16_t *row, int a, int b, uint16_t ink, unsigned alpha = 32) {
    a = std::max(0, a);
    b = std::min(16 * diameter, b);
    if (a >= b || !alpha)
        return;
    int i = a >> 4, j = b >> 4;
    if (i == j) {
        row[i] = blend(row[i], ink, alpha * (b - a) / 16);
        return;
    }
    if (a & 15) {
        row[i] = blend(row[i], ink, alpha * (16 - (a & 15)) / 16);
        ++i;
    }
    if (alpha == 32)
        std::fill(row + i, row + j, ink);
    else
        for (; i < j; i++)
            row[i] = blend(row[i], ink, alpha);
    if (b & 15)
        row[j] = blend(row[j], ink, alpha * (b & 15) / 16);
}
static void stroke(uint16_t *row, int y, const FacePack &pack, bool custom, Digit d, int h, int w, uint16_t ink,
                   unsigned alpha = 32) {
    int local = y * 16 + 8 - d.y;
    if (unsigned(local) >= unsigned(h * 16))
        return;
    if (custom) {
        auto bits = pack.mask(d.code, local * 20 / (16 * h));
        for (int k = 0; k < 16;) {
            if (!(bits & (0x8000 >> k))) {
                ++k;
                continue;
            }
            int a = k;
            while (k < 16 && (bits & (0x8000 >> k)))
                ++k;
            span(row, d.x + a * w, d.x + k * w, ink, alpha);
        }
    } else {
        const auto &edges = outline[d.code * 320 + local * 20 / h];
        for (int k = 0; k < 6 && edges[k + 1]; k += 2)
            span(row, d.x + edges[k] * w / 250, d.x + edges[k + 1] * w / 250, ink, alpha);
    }
}
static uint16_t faceInk(const MotionSpec &m, int t, int y, uint16_t accent) {
    auto base = rgb(m.top);
    auto pearl = blend(base, rgb(0xeedff1), 4);
    auto mid = blend(black, base, 28);
    auto end = blend(rgb(m.bottom), accent, 6);
    auto ink = t < 9    ? ramp(blend(base, black, 8), mid, t, 9)
               : t < 24 ? ramp(mid, pearl, t - 9, 15)
               : t < 52 ? pearl
                        : ramp(pearl, end, t - 52, 48);
    // The reflection lies in dial space, so staggered glyphs meet the same light.
    if (y > 291) {
        int weight = y < 336 ? (y - 291) * 4 / 45 : y < 378 ? 4 + (y - 336) * 12 / 42 : 16 + (y - 378) * 8 / 32;
        auto glow = blend(black, accent, 23);
        ink = blend(ink, glow, std::min(weight, 25));
    }
    return ink;
}
// The two opacity masks change color only at stroke boundaries. Composite
// their sorted horizontal runs, keeping the cost proportional to the number
// of edges rather than the area of the speed field.
struct Runs {
    struct Run {
        int a, b;
        uint16_t color;
    };
    Run r[24];
    int n = 0;
    void append(int a, int b, uint16_t color) {
        while (n && r[n - 1].a >= a)
            --n;
        if (n && r[n - 1].b > a)
            r[n - 1].b = a;
        r[n++] = {a, b, color};
    }
    void line(int y, const Reading &v, const MotionSpec &m, uint16_t accent, const FacePack &pack, int dx,
              int dy, bool back) {
        n = 0;
        for (int j = 0; j < v.count; j++) {
            auto d = v.digits[j];
            int local = (y - dy) * 16 + 8 - d.y;
            if (unsigned(local) >= unsigned(v.height * 16))
                continue;
            int t = local * 100 / (v.height * 16);
            auto ink = back ? blend(rgb(0x44434e), accent, t < 66 ? 1 : 7) : faceInk(m, t, y, accent);
            // Vertical perspective and depth-dependent lateral parallax.
            int x = d.x + dx * 16;
            // A raised right-hand digit casts a contact shadow on the one below.
            if (!m.custom && !back && j && n && m.depth) {
                const auto &e = outline[d.code * 320 + local * 20 / v.height];
                int edge = x + e[0] * v.width / 250;
                if (e[1] && r[n - 1].b >= edge - 8 && r[n - 1].a < edge - 40) {
                    int l = std::max(r[n - 1].a + 1, edge - 144);
                    auto c = r[n - 1].color;
                    for (int k = 0; k < 3; k++) {
                        int u = l + (edge - l) * k / 3;
                        int vEnd = l + (edge - l) * (k + 1) / 3;
                        append(u, vEnd,
                               blend(c, rgb(0x252331), std::min(24u, unsigned(m.depth) * (3 + 5 * k) / 100)));
                    }
                }
            }
            if (m.custom) {
                auto bits = pack.mask(d.code, local * 20 / (16 * v.height));
                for (int k = 0; k < 16;) {
                    if (!(bits & (0x8000 >> k))) {
                        ++k;
                        continue;
                    }
                    int a = k;
                    while (k < 16 && (bits & (0x8000 >> k)))
                        ++k;
                    append(x + a * v.width, x + k * v.width, ink);
                }
            } else {
                const auto &edges = outline[d.code * 320 + local * 20 / v.height];
                for (int k = 0; k < 6 && edges[k + 1]; k += 2)
                    append(x + edges[k] * v.width / 250, x + edges[k + 1] * v.width / 250, ink);
            }
        }
    }
};
static inline void solid(uint16_t *row, int a, int b, uint16_t c) {
    span(row, a, b, c);
}
static void drawRuns(uint16_t *row, const Runs &old, const Runs &next, unsigned weight) {
    if (weight == 32 || !weight) {
        const auto &src = weight ? next : old;
        for (int i = 0; i < src.n; i++)
            solid(row, src.r[i].a, src.r[i].b, src.r[i].color);
        return;
    }
    int i = 0, j = 0;
    int x = 0;
    while (i < old.n || j < next.n) {
        constexpr int stop = diameter * 16;
        bool from = i < old.n && old.r[i].a <= x;
        bool to = j < next.n && next.r[j].a <= x;
        int u = i == old.n ? stop : from ? old.r[i].b : old.r[i].a;
        int v = j == next.n ? stop : to ? next.r[j].b : next.r[j].a;
        int end = std::min(u, v);
        if (from && to)
            solid(row, x, end, old.r[i].color == next.r[j].color ? old.r[i].color
                                  : blend(old.r[i].color, next.r[j].color, weight));
        else if (from || to) {
            uint16_t ink = from ? old.r[i].color : next.r[j].color;
            unsigned w = from ? 32 - weight : weight;
            // Sample the plate under the stroke in small blocks.
            for (int a = x; a < end; a += 256) {
                int b = std::min(a + 256, end);
                solid(row, a, b, blend(row[(a + b) >> 5], ink, w));
            }
        }
        if (from && u == end)
            ++i;
        if (to && v == end)
            ++j;
        x = end;
    }
}
static void reading(Paint &g, const FacePack &pack, const MotionSpec &m, uint16_t accent, int code, int prev,
                    unsigned weight, float phase, const uint16_t *plate, FaceAnimation *state,
                    panel::Damage &mask, const panel::Damage &extra) {
    const int lateral = std::clamp(g.tiltX, -340, 340);
    const int longitudinal = std::clamp(g.tiltY, -340, 340);
    float bank = lateral * int(m.depth) * .00012f;
    auto next = layout(code, m, phase, m.digitsOnly ? 0.f : bank);
    Reading old{};
    if (weight != 32)
        old = layout(prev, m, phase, m.digitsOnly ? 0.f : bank);
    if (m.digitsOnly) {
        // Both sides of a crossfade follow the same damped IMU sample.
        // Use Q4 coordinates, keeping the string inside the fixed scale and
        // the 84..419 compositor even at the tallest allowed glyph size.
        auto move = [&](Reading &v) {
            for (int i = 0; i < v.count; i++) {
                auto &d = v.digits[i];
                d.x -= lateral;
                const int roll = (2 * i - v.count + 1) * lateral / 8;
                const int top = m.reverseLayout || m.custom ? 90 : 122;
                const int bottom = m.reverseLayout || m.custom ? 358 : 400;
                d.y = std::clamp(d.y - longitudinal + roll, 16 * top, 16 * (bottom - v.height));
            }
        };
        move(next);
        if (weight != 32)
            move(old);
    }
    int dx = int(bank) - int(m.depth) / 85;
    int dy = std::clamp(1 + int(m.depth) / 42 + std::clamp(g.tiltY, -300, 300) * int(m.depth) / 15000, 1, 9);
    bool patch = plate && state && state->partial;
    bands([&](int part) {
        Runs a, b;
        alignas(16) uint16_t scratch[diameter];
        for (int top = 84 + part * 168; top < 252 + part * 168; top += 12) {
            // Bound every changed span before copying any PSRAM, including
            // the previous frame so that disappearing strokes are erased.
            panel::Damage area{};
            auto bound = [&](const Reading &v, bool prior) {
                for (int j = 0; j < v.count; j++) {
                    auto d = v.digits[j];
                    if (prior && v.width == next.width && v.height == next.height && j < next.count &&
                        d.x == next.digits[j].x && d.y == next.digits[j].y && d.code == next.digits[j].code)
                        continue;
                    int y0 = std::max(top, d.y / 16);
                    int y1 = std::min(top + 12, (d.y + 15) / 16 + v.height + dy);
                    if (y0 >= y1)
                        continue;
                    if (m.custom) {
                        area.mark(top, d.x / 16 - 14, d.x / 16 + v.width + 14);
                        continue;
                    }
                    // Use the actual scanlines for corners and counters.
                    int base = std::max(0, y0 - dy - d.y / 16);
                    int end = std::min(v.height, y1 - d.y / 16 + 1);
                    for (int k = base; k <= end; k++) {
                        int idx = std::clamp(((k + d.y / 16) * 16 + 8 - d.y) * 20 / v.height, 0, 319);
                        auto &e = outline[d.code * 320 + idx];
                        for (int q = 0; q < 6 && e[q + 1]; q += 2) {
                            int l = (d.x + e[q] * v.width / 250) / 16;
                            int r = (d.x + e[q + 1] * v.width / 250 + 15) / 16;
                            area.mark(top, l + std::min(dx, 0) - 1, r + std::max(dx, 0) + 1);
                        }
                    }
                }
            };
            bound(next, false);
            if (weight != 32)
                bound(old, true);
            auto id = top / panel::rows;
            mask.bits[id] |= area.bits[id];
            area.bits[id] = mask.bits[id] | extra.bits[id] | (patch ? state->previousMask.bits[id] : 0);
            if (!area.bits[id])
                continue;
            struct Region {
                int x, len;
            };
            Region regions[2];
            int regionsUsed = 0;
            area.windows(top, [&](int l, int r) { regions[regionsUsed++] = {l, r - l}; });
            // In the black theme the ticks lie outside radius 180 and the
            // light guide is dark in the center. Restore that interval from
            // RAM zeros, stopping before the actual needle in each strip.
            int edge = 233;
            if (patch && m.blackBase) {
                int distance = std::max(233 - top, top + 11 - 233);
                int scale = distance <= 90 ? 80 : distance <= 120 ? 104 : 144;
                int light = top < 300 ? 72 : top < 324 ? 88 : top < 348 ? 112 :
                            top < 360 ? 128 : top < 372 ? 144 : top < 384 ? 176 : 233;
                edge = std::max<int>(std::max(scale, light), state->needleEdges[id]);
            }
            for (int y = top; y < top + 12; y++) {
                auto row = g.frameBuffer() + y * g.rowStride();
                const auto src = patch ? plate + y * diameter : row;
                for (int q = 0; q < regionsUsed; ++q) {
                    int x = regions[q].x, len = regions[q].len;
                    int lo = std::max(x, edge), hi = std::min(x + len, diameter - edge);
                    if (hi <= lo) {
                        std::memcpy(scratch + x, src + x, len * 2);
                    } else {
                        if (lo > x)
                            std::memcpy(scratch + x, src + x, (lo - x) * 2);
                        std::memset(scratch + lo, 0, (hi - lo) * 2);
                        if (hi < x + len)
                            std::memcpy(scratch + hi, src + hi, (x + len - hi) * 2);
                    }
                }
                for (int back = m.depth ? 1 : 0; back >= 0; --back) {
                    b.line(y, next, m, accent, pack, dx * back, dy * back, back);
                    if (weight != 32)
                        a.line(y, old, m, accent, pack, dx * back, dy * back, back);
                    drawRuns(scratch, a, b, weight);
                }
                for (int q = 0; q < regionsUsed; ++q) {
                    int x = regions[q].x, len = regions[q].len;
                    std::memcpy(row + x, scratch + x, len * 2);
                }
            }
        }
    });
}
static void charge(Paint &g, const FacePack &pack, int center, int value, int size, uint16_t ink) {
    int h = size * 3 / 4;
    int n = value >= 100 ? 3 : value >= 10 ? 2 : 1;
    Digit parts[4]{};
    parts[n].code = 11;
    int width = 231;
    for (int j = n - 1; j >= 0; j--) {
        int c = value % 10;
        value /= 10;
        width += (c == 1 ? 119 : 250) + 34;
        parts[j].code = c;
    }
    int cursor = 0;
    for (int j = 0; j <= n; j++) {
        auto &d = parts[j];
        d.x = 233 * 16 + (2 * cursor - width) * h / 40;
        d.y = center * 16 - h * 8;
        cursor += (d.code == 1 ? 119 : 250) + 34;
    }
    for (int y = center - h / 2 - 1; y <= center + h / 2 + 1; y++) {
        auto row = g.frameBuffer() + y * g.rowStride();
        auto shade = ramp(blend(ink, snow, 12), ink, y - center + h / 2, h);
        for (int j = 0; j <= n; j++) {
            const auto &d = parts[j];
            int w = (h * 25 + 16) / 32;
            stroke(row, y, pack, false, {d.x, d.y + 14, d.code}, h, w, ink, 9);
            stroke(row, y, pack, false, d, h, w, shade);
        }
    }
}
static EnergyArea draw(Paint &g, const Snapshot &s, const FacePack &pack, bool range, FaceAnimation *a,
                       int64_t now, uint32_t fixedColor) {
    const auto m = pack.spec();
    const auto &d = s.drive;
    const bool parked = m.park && d.gear == 'P' && d.speed <= 0;
    const int speed = d.speed >= 0 && d.speed <= 999 ? d.speed : missing;
    const int code = parked ? 1000 : speed;
    int previous = code;
    unsigned weight = 32;
    if (a) {
        if (a->gear != d.gear || code == missing || a->current == missing || now < a->start || !m.fadeMs) {
            a->previous = a->current = code;
        } else if (a->current != code) {
            a->previous = a->current;
            a->current = code;
            a->start = now;
        }
        a->fading = false;
        if (a->previous != code) {
            if (now - a->start >= m.fadeMs)
                a->previous = code;
            else {
                previous = a->previous;
                weight = unsigned((now - a->start) * 32 / m.fadeMs);
                a->fading = true;
            }
        }
        a->gear = d.gear;
        a->floating = m.amplitude && code != missing;
    }
    uint16_t accent = fixedColor ? rgb(fixedColor) : tint(m, std::max(speed, 0));
    panel::Damage extra{};
    auto plate = background(g, m, accent, speed, parked, pack, a, extra);
    panel::Damage mask{};
    const bool patch = plate && a->partial;
    // Track the brightness badge as foreground so previousMask erases it on expiry.
    if (a && a->lightBadge)
        for (int y = 24; y < 84; y += panel::rows)
            mask.mark(y, 166, 300);
    // Energy, gear and demo marker. Their extents stay outside the central
    // scanline compositor when no speed is available.
    float phase = float(now % 3000) * .002094395102f;
    int labelOffset = m.digitsOnly ? 0 : int(std::lround(std::sin(phase + .85f) * m.amplitude * .038f));
    bool fullLabel = g.level || m.reverseLayout || m.custom || range || m.energySize == 52 || code == missing;
    if (!patch || a->lastGear != d.gear || a->lastRange != range)
        fullLabel = true;
    bool labelChange = !patch || fullLabel || a->lastGear != d.gear || a->lastTint != accent ||
                       a->labelY != labelOffset || a->lastValue != s.battery.soc || a->lastRange != range;
    if (a) {
        a->lastGear = d.gear;
        a->lastRange = range;
        a->lastValue = s.battery.soc;
        a->labelY = labelOffset;
        a->lastTint = accent;
    }
    if (fullLabel || !patch || a->plateSpeed == missing) {
        for (int y = 48; y < 132; y += 12)
            extra.mark(y, 104, 384);
    } else if (labelChange) {
        for (int y = 60; y < 120; y += 12)
            extra.mark(y, 168, 302);
    }
    // When the new speed covers part of a label strip, the label must
    // be recomposited even when its own value did not change.
    // Only the marker overlaps the top edge of the largest glyphs.
    for (int y = 108; y < 144; y += 12)
        mask.mark(y, 305, 380);
    if (m.reverseLayout || m.custom)
        for (int y = 348; y < 420; y += 12)
            mask.mark(y, 102, 364);
    if (code == missing)
        for (int y = 132; y < 336; y += 12)
            mask.mark(y, 100, 366);
    if (patch) {
        auto outside = extra;
        outside.join(mask);
        outside.join(a->previousMask);
        for (int y = 0; y < diameter; y += panel::rows) {
            if (code != missing && y >= 84 && y < 420)
                continue;
            outside.windows(y, [&](int l, int end) {
                for (int i = y; i < std::min(diameter, y + panel::rows); i++) {
                    std::memcpy(g.frameBuffer() + i * diameter + l, plate + i * diameter + l, 2 * (end - l));
                }
            });
        }
    }
    if (code == missing)
        g.label(233, 233, "--", 160, grey);
    else
        reading(g, pack, m, accent, code, previous, weight, phase, plate, a, mask, extra);
    if (a) {
        a->updateMask = mask;
        a->updateMask.join(extra);
        a->updateMask.join(a->previousMask);
        a->previousMask = mask;
    }
    const bool round = !m.custom && !m.reverseLayout;
    int ey = m.reverseLayout ? 388 : round ? 94 : 82;
    if (!parked) {
        const bool reverse = d.gear == 'R';
        int gx = round ? 330 : 233, gy = m.reverseLayout ? 82 : round ? 103 : 388;
        if (reverse)
            g.rect(gx - 20, gy - 18, 40, 36, 11, amber);
        g.label(gx, gy, std::string(1, d.gear), round ? 24 : 40, reverse ? black : d.gear == '-' ? grey : snow);
    }
    int value = range ? s.battery.km : s.battery.soc;
    auto ink = value == missing                           ? grey
               : s.battery.soc >= 0 && s.battery.soc < 15 ? amber
                                                          : blend(accent, snow, 7);
    if (round && value == missing)
        g.label(233, ey, range ? "续航待更新" : "电量待更新", 18, grey);
    else if (round && !range && value >= 0 && value <= 100)
        charge(g, pack, ey + labelOffset, value, m.energySize, ink);
    else {
        auto label = (value == missing ? "-" : std::to_string(value)) + (range ? " km" : "%");
        g.label(233, ey, label, m.energySize, ink, m.energySize == 52 ? -1 : 0);
    }
    return {ey, m.energySize == 52 ? 115 : 94, 36, 233};
}
} // namespace dial::kinetic
