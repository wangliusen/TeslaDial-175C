#pragma once
#include "panel.hpp"

namespace dial::speed {
// Use the same tabular Noto Sans SC Medium atlas as Jade. Reserve exactly
// one ordinary text advance per digit, centred on an even LCD boundary.
constexpr int font = 232, cx = 234, cy = 211, top = 120;
constexpr int advance = 132, block = 12, columns = advance / block, rows = 16;
constexpr int gap(int count) {
    return count == 2 ? 16 : count == 3 ? 4 : 0;
}
constexpr int maxWidth = 3 * advance + 2 * gap(3);
static_assert(maxWidth * block <= panel::side * panel::rows);
static_assert(cx - maxWidth / 2 >= 0 && cx + maxWidth / 2 <= panel::side);
constexpr int batch = panel::side * panel::rows / (advance * block);
static_assert(batch > 0);

struct Reading {
    uint8_t count = 0;
    uint8_t glyph[3]{};
    bool operator==(const Reading &) const = default;
    static Reading from(int v) {
        if (v < 0 || v > 999)
            return {};
        Reading r;
        r.count = v < 10 ? 1 : v < 100 ? 2 : 3;
        for (int i = r.count - 1; i >= 0; --i, v /= 10)
            r.glyph[i] = uint8_t(v % 10);
        return r;
    }
    int left() const { return cx - (count * advance + (count - 1) * gap(count)) / 2; }
    int position(int i) const { return left() + i * (advance + gap(count)); }
};

// A row mask identifies tiles that can differ between two digits. Only
// metadata is cached. The pixels themselves come directly from glyphs.inc.
struct Band {
    uint16_t occupied, solid;
};
const Band *bands(unsigned digit);
struct Window {
    int x, y, w, h;
    int left, row, level;
    bool hud;
    Reading value;
    Window(int start, int band, int width, int rotation, bool mirror, Reading next, int lines = 1)
        : x(start), y(top + band * block), w(width), h(lines * block), left(start), row(band * block),
          level(rotation), hud(mirror), value(next) {
        const int a = x, b = y;
        constexpr int n = panel::side;
        if (level == 900 || level == -900) {
            x = level == 900 ? n - b - h : b;
            y = level == 900 ? a : n - a - w;
            h = w;
            w = lines * block;
        } else if (level == 1800 || level == -1800) {
            x = n - a - w;
            y = n - b - h;
        }
        y = panel::panelY(y, h, hud);
    }
    void paint(uint16_t *dst) const;
};

struct Delta {
    Reading before, after;
    bool empty() const { return before == after; }
    template <typename Send> void windows(int level, bool hud, Send send) const {
        if (before.count != after.count) {
            // Re-centre at 9/10 and 99/100 without a blank intermediate frame.
            const int start = before.left() < after.left() ? before.left() : after.left();
            for (int y = 0; y < rows; ++y)
                send(Window(start, y, 2 * (cx - start), level, hud, after));
            return;
        }
        for (int i = 0; i < after.count; ++i) {
            if (before.glyph[i] == after.glyph[i])
                continue;
            const int start = after.position(i);
            const auto *a = bands(before.glyph[i]), *b = bands(after.glyph[i]);
            // Batch adjacent bands within the existing transfer limit.
            for (int y = 0; y < rows; y += batch) {
                const int lines = rows - y < batch ? rows - y : batch;
                unsigned bits = 0;
                for (int j = y; j < y + lines; ++j)
                    bits |= (a[j].occupied | b[j].occupied) & ~(a[j].solid & b[j].solid);
                while (bits) {
                    const int first = __builtin_ctz(bits);
                    int last = first;
                    bits &= bits - 1;
                    // Bridge one clean tile when cheaper than another command.
                    while (bits && __builtin_ctz(bits) <= last + 2) {
                        last = __builtin_ctz(bits);
                        bits &= bits - 1;
                    }
                    send(
                        Window(start + first * block, y, (last - first + 1) * block, level, hud, after, lines));
                }
            }
        }
    }
};
} // namespace dial::speed
