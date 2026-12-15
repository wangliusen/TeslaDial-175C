#pragma once
#include "faces.hpp"
#include <cmath>
#include <string>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#endif

namespace dial::retro {
struct Letter {
    char key;
    uint8_t height, width;
    uint16_t offset;
};
struct DrumRow {
    int16_t offset;
    uint16_t base;
    uint8_t light;
};
#include "retro.inc"
static_assert([] {
    int count = 0;
    for (auto code : dialMask)
        count += code < 128 ? 1 : code - 127;
    return count == diameter * diameter;
}());

constexpr uint32_t original = 0x00dcff;
constexpr uint16_t ivory = rgb(0xfffcee);
constexpr float axis = (diameter - 1) / 2.f;

inline float radians(float speed) {
    return (2.f * std::clamp(speed, 0.f, maxKmh) / maxKmh - 1.f) * (halfSweep * .01745329252f);
}
inline uint16_t mix(uint16_t a, uint16_t b, int t) {
    const unsigned n = std::clamp(t, 0, 64);
    // Red and blue are 11 bits apart, enough for two independent
    // five-bit channels with six fractional bits and rounding.
    constexpr unsigned rb = 0xf81f, green = 0x07e0;
    const unsigned purple = ((a & rb) * (64 - n) + (b & rb) * n + 0x10020) >> 6;
    const unsigned g = ((a & green) * (64 - n) + (b & green) * n + 0x400) >> 6;
    return uint16_t((purple & rb) | (g & green));
}
inline const Letter &find(char key, int height) {
    for (auto &letter : letters)
        if (letter.key == key && letter.height == height)
            return letter;
    return letters[0];
}
inline void text(Paint &g, const std::string &s, int cx, int cy, int h, uint16_t ink, int space = 1) {
    int width = -space;
    for (char c : s)
        width += find(c, h).width + space;
    int x = cx - width / 2;
    for (char c : s) {
        auto &letter = find(c, h);
        auto *mask = alpha + letter.offset;
        for (int i = 0; i < h + 2; ++i) {
            auto *out = g.frameBuffer() + (cy - h / 2 - 1 + i) * g.rowStride() + x;
            for (int j = 0; j < letter.width; ++j) {
                int a = *mask++;
                if (a)
                    out[j] = mix(out[j], ink, (a + 2) >> 2);
            }
        }
        x += letter.width + space;
    }
}

// Bit 6 selects the inner MPH scale. Keep both scales in one mask.
inline void plate(Paint &g, uint16_t tint, uint16_t outer = ivory) {
    uint16_t lut[128];
    for (int n = 0; n < 64; ++n) {
        lut[n] = mix(black, outer, n + (n >> 5));
        lut[n + 64] = mix(black, tint, n + (n >> 5));
    }
    g.rect(0, 0, diameter, diameter, 0, black);
    auto *row = g.frameBuffer();
    int x = 0;
    for (auto code : dialMask) {
        if (code < 128)
            row[x++] = lut[code];
        else
            x += code - 127;
        if (x >= diameter) {
            x -= diameter;
            row += g.rowStride();
        }
    }
}
inline void spindle(Paint &g, uint16_t tint) {
    for (int y = 157; y < 309; ++y) {
        auto *row = g.frameBuffer() + y * g.rowStride();
        for (int x = 157; x < 309; ++x) {
            float u = x - axis, v = y - axis;
            float rr = u * u + v * v;
            if (rr > 75 * 75)
                continue;
            float r = std::sqrt(rr);
            float light = .53f - .008f * u - .011f * v;
            float fall = std::max(0.f, (75.f - r) / 36.f);
            auto color = mix(black, tint, int((4.f + 14.f * light) * fall * fall));
            if (r < 39.f) {
                auto edge = mix(rgb(0x020304), rgb(0x31404a), int(light * light * 50.f));
                auto cap = mix(rgb(0x020303), rgb(0x131a1e), int(light * 38.f));
                edge = mix(edge, black, int((38.f - r) * 26.f));
                edge = mix(edge, cap, int((35.f - r) * 64.f));
                color = mix(color, edge, int((39.f - r) * 64.f));
            }
            row[x] = color;
        }
    }
}

// The profile is defined in local needle coordinates. Keep the same shader
// for the analytic renderer, for generating the brush and for low-memory use.
struct alignas(4) Ink {
    uint16_t color;
    uint8_t glow, coverage;
    uint16_t over(uint16_t pixel, uint16_t tint) const {
        if (coverage == 64)
            return color;
        if (glow)
            pixel = mix(pixel, tint, glow);
        return coverage ? mix(pixel, color, coverage) : pixel;
    }
};
struct Material {
    uint16_t tint, edge, body, shadow;
    explicit Material(uint16_t c)
        : tint(c), edge(mix(c, 0xffff, 46)), body(mix(c, 0xffff, 9)), shadow(mix(black, c, 12)) {}
    Ink sample(float u, float v) const {
        float half = std::min({10.f, 9.5f - u * .036f, 6.f + (u + 56.f) * .11f});
        float d = std::min({half - std::fabs(v), u + 56.f, 215.f - u});
        if (d <= -13.f)
            return {};
        float glow = std::min(1.f, 1.f + d / 13.f);
        auto gain = uint8_t((12.f + std::clamp((65.f - u) * .15f, 0.f, 16.f)) * glow * glow);
        if (d < -.5f)
            return {0, gain, 0};
        float ridge = half * .28f;
        uint16_t ink;
        if (v < -ridge) {
            ink = mix(shadow, tint, int(20.f * (-v / half)));
            ink = mix(ink, edge, int(58.f * (.4f + (-v - half * .74f))));
        } else {
            ink = mix(body, tint, int(44.f * v / half));
            ink = mix(ink, edge, int(50.f * (1.f - (v + ridge) * .65f)));
        }
        if (u < 32.f)
            ink = mix(ink, body, int(62.f * std::clamp((32.f - u) * .07f, 0.f, 1.f)));
        if (u < -54.f)
            ink = mix(ink, edge, int((-54.f - u) * 36.f));
        return {ink, gain, uint8_t(std::min(64, int((d + .5f) * 64.f)))};
    }
};

// Immutable scale and hub, plus a narrow pre-shaded needle. Keep coverage
// separate so the glow still blends with the actual marks underneath it.
struct Backing {
    // Four transverse samples per pixel. The long taper changes by
    // 0.036 px per pixel of length, so share profiles along that axis.
    static constexpr int rows = 76, cols = 192;
    uint16_t base[diameter * diameter];
    // The common case is one 16-bit fetch. Values below 32 are halo
    // strengths. Store edge alpha and very dark RGB565 values out of line.
    // Coverage is nonzero only for |v| < 10.5 at four samples per pixel.
    static constexpr int cap = 31, edge = 32, solid = 128, bodyCols = 85;
    uint16_t brush[rows][cols];
    Ink extra[rows][bodyCols];
    // Subdivide only the profiles containing a transverse end plane.
    Ink caps[2][16][cols];
    uint16_t halo[32];
    // On the retained source restore the previous needle by scanline.
    // LCD tiles include much more area than the actual touched pixels.
    struct Span {
        uint16_t left, right;
    };
    Span last[diameter];
    uint16_t tint, inner, outer;
    bool ready;
    void prepare(uint16_t c, uint16_t in, uint16_t out) {
        if (ready && c == tint && in == inner && out == outer)
            return;
        Paint g(base, diameter);
        plate(g, in, out);
        spindle(g, c);
        if (!ready || c != tint) {
            Material style(c);
            for (int i = 0; i < 32; ++i)
                halo[i] = mix(black, c, i);
            for (int i = 0; i < rows; ++i) {
                for (int j = 0; j < cols; ++j) {
                    const float v = (j - cols / 2) * .25f;
                    if (i == 4 || i == 72) {
                        brush[i][j] = cap;
                        for (int k = 0; k < 16; ++k)
                            caps[i == 72][k][j] = style.sample(i * 4 - 74.f + (k + .5f) * .25f, v);
                        continue;
                    }
                    const auto ink = style.sample(i * 4 - 72.f, v);
                    if (!ink.coverage) {
                        brush[i][j] = ink.glow;
                    } else if (ink.coverage == 64 && ink.color >= solid) {
                        brush[i][j] = ink.color;
                    } else {
                        const int k = j - cols / 2 + bodyCols / 2;
                        extra[i][k] = ink;
                        brush[i][j] = edge + k;
                    }
                }
            }
        }
        tint = c;
        inner = in;
        outer = out;
        ready = true;
    }
    void restore(Paint &g, int first, int end, int top, int bottom) const {
        for (int y = top; y < bottom; ++y)
            std::memcpy(g.frameBuffer() + y * g.rowStride() + first, base + y * diameter + first,
                        (end - first) * sizeof(uint16_t));
    }
    void eraseSpan(Paint &g, int y) {
        auto &line = last[y];
        if (line.left < line.right) {
            restore(g, line.left, line.right, y, y + 1);
            line = {};
        }
    }
};
inline Backing *backing() {
#if defined(ESP_PLATFORM)
    // Single renderer task. Never consume the internal DMA heap for this cache.
    static auto *data = static_cast<Backing *>(
        heap_caps_aligned_calloc(64, 1, sizeof(Backing), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return data;
#elif defined(TEST_INCREMENTAL)
    static Backing data{};
    return &data;
#else
    return nullptr;
#endif
}

// Clip the needle against a horizontal scanline in both local axes. Walk
// the resulting interval in address order even for near-vertical needles.
inline void needle(Paint &g, float angle, uint16_t tint, panel::Damage &mask, Backing *cache) {
    const float dx = std::sin(angle), dy = -std::cos(angle);
    const Material material(tint);
    const float invX = std::abs(dx) < .00001f ? 0.f : 1.f / dx;
    const float invY = std::abs(dy) < .00001f ? 0.f : -1.f / dy;
    constexpr int one = 1 << 16;
    const int du = int(std::lround(dx * one)), dv = int(std::lround(-dy * one * 4));
    // The LCD task owns core 1 until its outstanding transfer completes.
    // Shade on the producer core, then parallelize just the projection.
    for (int y = 0; y < diameter; ++y) {
        // Keep a restored row hot while shading its new pixels.
        if (cache)
            cache->eraseSpan(g, y);
        const float v0 = (y - axis) * dx, u0 = (y - axis) * dy;
        float left = -axis, right = axis;
        auto clip = [&](float b, float inv, float lo, float hi) {
            if (!inv)
                return b >= lo && b <= hi;
            float a = (lo - b) * inv, c = (hi - b) * inv;
            left = std::max(left, std::min(a, c));
            right = std::min(right, std::max(a, c));
            return left <= right;
        };
        if (!clip(u0, invX, -69, 228) || !clip(v0, invY, -23, 23))
            continue;
        int first = int(std::ceil(axis + left)), end = int(axis + right) + 1;
        if (first >= end)
            continue;
        auto *row = g.frameBuffer() + y * g.rowStride();
        int u = int((u0 + (first - axis) * dx + 74.f) * one);
        int v = int(((v0 - (first - axis) * dy) * 4 + Backing::cols / 2 + .5f) * one);
        int l = end, r = first;
        for (int x = first; x < end; ++x, u += du, v += dv) {
            if (cache) {
                const int i = u >> 18, j = v >> 16;
                const unsigned cell = cache->brush[i][j];
                if (!cell)
                    continue;
                if (cell >= Backing::solid) {
                    row[x] = uint16_t(cell);
                } else if (cell < Backing::cap) {
                    row[x] = row[x] ? mix(row[x], tint, cell) : cache->halo[cell];
                } else {
                    const auto ink = cell == Backing::cap ? cache->caps[i == 72][(u >> 14) & 15][j]
                                                          : cache->extra[i][cell - Backing::edge];
                    if (!ink.coverage && !ink.glow)
                        continue;
                    row[x] = ink.over(row[x], tint);
                }
            } else {
                const auto ink =
                    material.sample((x - axis) * dx + (y - axis) * dy, (y - axis) * dx - (x - axis) * dy);
                if (!ink.glow && !ink.coverage)
                    continue;
                row[x] = ink.over(row[x], tint);
            }
            l = std::min(l, x);
            r = x + 1;
        }
        if (cache && l < r)
            cache->last[y] = {uint16_t(l), uint16_t(r)};
        mask.mark(y, l, r);
    }
}
constexpr int drumHeight = std::size(drumRows), drumY = 352 - drumHeight / 2;
// Center the window between the inner MPH label and the outer 240 mark.
constexpr int drumCenterX = 253, drumStep = drumWidth + 2;
constexpr int drumX = drumCenterX - drumStep - drumWidth / 2;
static_assert(sizeof(drumStrip) == 11 * drumWidth * drumPitch);

// One detent is 256 ticks. A higher wheel only turns while every lower
// place is crossing 9 -> 0. The same cam works in reverse on deceleration.
inline int phase(int ticks, int place) {
    if (ticks < 0)
        return missing;
    const int whole = ticks >> 8;
    const int carry = (whole + 1) % place == 0 ? ticks & 255 : 0;
    return (whole / place % 10) * 256 + carry;
}

inline void wheel(Paint &g, int x, int position, uint16_t digits) {
    const bool valid = position >= 0;
    const int pitch = drumPitch * 256;
    const int center = pitch / 2 - 128 + (valid ? position * drumPitch : 0);
    const uint16_t ink = valid ? digits : grey;
    for (int y = 0; y < drumHeight; ++y) {
        const auto &row = drumRows[y];
        // Inverse-map this scanline onto the printed strip. Interpolate
        // adjacent texels even when crossing the seam between 9 and 0.
        int v = center + row.offset;
        const int period = valid ? 10 * pitch : pitch;
        if (v < 0)
            v += period;
        if (v >= period)
            v -= period;
        const int line = v >> 8, frac = v & 255;
        const auto *strip = drumStrip + (valid ? 0 : 10 * drumPitch * drumWidth);
        const auto *a = strip + line * drumWidth;
        const auto *b = line + 1 == (period >> 8) ? strip : a + drumWidth;
        auto *out = g.frameBuffer() + (drumY + y) * g.rowStride() + x;
        const auto lit = mix(row.base, ink, row.light);
        for (int j = 0; j < drumWidth; ++j) {
            const int alpha = (a[j] * (256 - frac) + b[j] * frac + 512) >> 10;
            out[j] = alpha ? mix(row.base, lit, alpha) : row.base;
        }
        out[0] = mix(row.base, rgb(0x77828a), row.light / 3);
        out[drumWidth - 1] = mix(black, row.base, 22);
    }
}

inline void readout(Paint &g, const Snapshot &s, bool range, uint16_t tint, uint16_t digits, int ticks) {
    const auto &d = s.drive;
    g.rect(drumX - 4, drumY - 3, 3 * drumStep + 6, drumHeight + 6, 6, rgb(0x394248));
    g.rect(drumX - 3, drumY - 2, 3 * drumStep + 4, drumHeight + 3, 5, black);
    wheel(g, drumX, phase(ticks, 100), digits);
    wheel(g, drumX + drumStep, phase(ticks, 10), digits);
    wheel(g, drumX + 2 * drumStep, phase(ticks, 1), digits);
    const int value = range ? s.battery.km : s.battery.soc;
    const auto ink = value < 0 ? grey : s.battery.soc >= 0 && s.battery.soc < 15 ? amber : ivory;
    const auto gear = d.gear == 'P' || d.gear == 'D' || d.gear == 'N' || d.gear == 'R' ? d.gear : '-';
    text(g, std::string(1, gear), 191, 414, 20, gear == 'R' ? amber : gear == '-' ? grey : tint);
    g.rect(215, 404, 1, 20, 0, rgb(0x50606a));
    const std::string label = value < 0 ? "--" : std::to_string(std::min(value, 9999));
    if (range) {
        text(g, label, 247, 414, 20, ink);
        text(g, "km", 293, 416, 14, ink);
    } else
        text(g, label + "%", 252, 414, 20, ink);
}
struct Reading {
    float needle, drums;
};
// Retarget from the current fractional rotation, even if a new sample
// arrives mid-carry. Never interpolate across lost data or a gear change.
inline Reading sweep(FaceAnimation &state, const Drive &d, int64_t now) {
    auto position = [&]() -> Reading {
        const float target = float(state.current);
        if (!state.fading)
            return {target, target};
        const float elapsed = std::max(0.f, float(now - state.start));
        const float n = target == 0 ? 0.f : std::max(0.f, 1.f - elapsed / 96.f);
        const float t = std::min(1.f, elapsed / 160.f);
        state.fading = t < 1.f;
        return {target + (state.needleFrom - target) * n * n,
                target + (state.drumFrom - target) * (1.f - t) * (1.f - t * t)};
    };
    if (d.speed != state.current || d.gear != state.gear) {
        const auto previous = position();
        state.needleFrom = previous.needle;
        state.drumFrom = previous.drums;
        state.fading = d.gear == state.gear && d.speed >= 0 && state.current >= 0;
        state.start = now;
        state.current = d.speed;
        state.gear = d.gear;
    }
    return position();
}
inline EnergyArea draw(Paint &g, const Snapshot &s, bool range, bool demo, FaceColors colors,
                       FaceAnimation *state = nullptr, int64_t now = 0) {
    const uint16_t tint = rgb(colors.needle ? colors.needle : original);
    const uint16_t inner = rgb(colors.accent ? colors.accent : original);
    const auto outer = colors.outer ? rgb(colors.outer) : ivory;
    const auto scale = mix(black, inner, 56);
    const auto digits = colors.digits ? rgb(colors.digits) : ivory;
    const bool flat = state && g.incremental && !g.level && !g.tiltX && !g.tiltY && !state->lightBadge;
    auto *cache = flat ? backing() : nullptr;
    const bool partial = flat && state->cached && state->lastPalette == colors && state->lastDemo == demo &&
                         state->lastRange == range &&
                         state->lastValue == (range ? s.battery.km : s.battery.soc) &&
                         state->lastGear == s.drive.gear && state->lastCharge == s.battery.soc;
    const bool retained = cache && partial && state->retroSource == g.frameBuffer();
    const float speed = float(s.drive.speed);
    const auto reading = state ? sweep(*state, s.drive, now) : Reading{speed, speed};
    const int ticks = reading.drums < 0 ? missing : int(std::min(999.f, reading.drums) * 256.f + .5f);
    const bool moved = !retained || state->lastNeedle != reading.needle;
    // At either end of the scale the glow can cross the rounded bezel.
    // Restore its background before compositing the antialiased edges.
    auto nearWindow = [](float speed) { return speed >= 0 && (speed < 24 || speed > 216); };
    bool redraw = !retained || (moved && (nearWindow(state->lastNeedle) || nearWindow(reading.needle)));
    panel::Damage mask{};
    if (cache) {
        cache->prepare(tint, scale, outer);
        if (!retained) {
            cache->restore(g, 0, diameter, 0, diameter);
            std::fill_n(cache->last, diameter, Backing::Span{});
        } else if (moved) {
            if (reading.needle < 0)
                for (int y = 0; y < diameter; ++y)
                    cache->eraseSpan(g, y);
            if (demo)
                cache->restore(g, 188, 278, 281, 310);
            if (redraw)
                cache->restore(g, 165, 325, 318, 434);
        }
    } else {
        plate(g, scale, outer);
        spindle(g, tint);
    }
    if (!moved)
        mask = state->previousMask;
    else if (reading.needle >= 0)
        needle(g, radians(reading.needle), tint, mask, cache);

    if (redraw)
        readout(g, s, range, inner, digits, ticks);
    if (state) {
        state->partial = partial;
        state->cached = flat;
        state->retroSource = cache ? g.frameBuffer() : nullptr;
        state->lastPalette = colors;
        state->lastDemo = demo;
        state->lastRange = range;
        state->lastValue = range ? s.battery.km : s.battery.soc;
        state->lastGear = s.drive.gear;
        state->lastCharge = s.battery.soc;
        state->updateMask = {};
        if (moved) {
            state->updateMask = mask;
            state->updateMask.join(state->previousMask);
        }
        state->instruments = {radians(reading.needle),
                              reading.needle >= 0,
                              moved,
                              drumX,
                              drumY,
                              drumStep,
                              drumWidth,
                              drumHeight,
                              0};
        for (int place = 100, x = drumX; place; place /= 10, x += drumStep) {
            const int rotation = phase(ticks, place);
            if (phase(state->plateSpeed, place) == rotation)
                continue;
            state->instruments.wheels |= 1u << ((x - drumX) / drumStep);
            if (!redraw)
                wheel(g, x, rotation, digits);
            for (int y = drumY / panel::rows * panel::rows; y < drumY + drumHeight; y += panel::rows)
                state->updateMask.mark(y, x, x + drumWidth);
        }
        state->lastNeedle = reading.needle;
        state->plateSpeed = ticks;
        state->previousMask = mask;
    }
    if (demo && moved)
        g.label(233, 296, "演示 >", 18, amber);
    return {411, 66, 29, 258};
}
} // namespace dial::retro
