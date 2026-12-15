#include "paint.hpp"
#include "panel.hpp"
#include "speed_face.hpp"
#include <cmath>
#include <cassert>
#include <iterator>
namespace dial {
struct Glyph {
    uint32_t key, offset;
    uint16_t w, h;
    int16_t x, y, advance;
};
#include "glyphs.inc"

static constexpr const Glyph &lookup(int size, unsigned c) {
    uint32_t key = (size << 16) | c;
    auto g = std::lower_bound(std::begin(glyphs), std::end(glyphs), key,
                              [](const Glyph &v, uint32_t k) { return v.key < k; });
    if (g != std::end(glyphs) && g->key == key)
        return *g;
#ifndef ESP_PLATFORM
    assert(false && "regenerate glyphs with tools/font.py");
#endif
    return glyphs[0];
}
static uint32_t decode(const char *&ptr) {
    uint32_t c = uint8_t(*ptr++);
    if (c < 128)
        return c;
    int n = c < 224 ? 1 : 2;
    c &= n == 1 ? 31 : 15;
    while (n-- && *ptr)
        c = (c << 6) | (uint8_t(*ptr++) & 63);
    return c;
}
static constexpr uint16_t blend(uint16_t bg, uint16_t fg, unsigned alpha) {
    if (alpha == 15)
        return fg;
    unsigned w = 15 - alpha;
    unsigned r = ((bg >> 11) * w + (fg >> 11) * alpha + 7) / 15;
    unsigned g = (((bg >> 5) & 63) * w + ((fg >> 5) & 63) * alpha + 7) / 15;
    unsigned b = ((bg & 31) * w + (fg & 31) * alpha + 7) / 15;
    return (r << 11) | (g << 5) | b;
}
// Only the small overlay elements need sampling when the 3D camera has
// handled leveling. Walk their rotated bounds in Q16, in physical row order.
template <typename Mask>
static void rotatedMask(uint16_t *dst, int stride, int level, int x, int y, int w, int h, uint16_t color,
                        Mask mask) {
    constexpr int one = 65536;
    constexpr float center = (diameter - 1) * .5f;
    float a = level * .001745329252f, c = cosf(a), s = sinf(a);
    float dx = x + (w - 1) * .5f - center, dy = y + (h - 1) * .5f - center;
    float cx = center + c * dx - s * dy, cy = center + s * dx + c * dy;
    float rx = (fabsf(c) * w + fabsf(s) * h) * .5f + 1, ry = (fabsf(s) * w + fabsf(c) * h) * .5f + 1;
    int x0 = std::max(0, int(cx - rx)), x1 = std::min(diameter, int(cx + rx) + 1);
    int y0 = std::max(0, int(cy - ry)), y1 = std::min(diameter, int(cy + ry) + 1);
    int cs = int(lroundf(c * one)), sn = int(lroundf(s * one));
    int u = int(((x0 - center) * c + (y0 - center) * s + center - x) * one);
    int v = int(((y0 - center) * c - (x0 - center) * s + center - y) * one);
    for (int j = y0; j < y1; ++j, u += sn, v += cs) {
        int px = u, py = v;
        for (int i = x0; i < x1; ++i, px += cs, py -= sn) {
            unsigned alpha = mask(px, py);
            if (alpha) {
                auto &out = dst[j * stride + i];
                out = blend(out, color, alpha);
            }
        }
    }
}
void Paint::rect(int x, int y, int w, int h, int r, uint16_t color) {
    if (w <= 0 || h <= 0)
        return;
    r = std::min({r, w / 2, h / 2});
    if (projected && level) {
        rotatedMask(buf, stride, level, x, y, w, h, color, [=](int u, int v) {
            int i = (u + 32768) >> 16, j = (v + 32768) >> 16;
            if (i < 0 || j < 0 || i >= w || j >= h)
                return 0;
            int a = std::max(0, r - std::min(i, w - 1 - i)), b = std::max(0, r - std::min(j, h - 1 - j));
            return a * a + b * b <= r * r ? 15 : 0;
        });
        return;
    }
    for (int i = 0; i < h; ++i) {
        int row = y + i;
        if (row < 0 || row >= diameter)
            continue;
        int d = r - std::min(i, h - 1 - i);
        float edge = 0;
        if (d > 0)
            edge = r - std::sqrt(float(r * r) - (d - 0.5f) * (d - 0.5f));
        int cut = int(std::ceil(edge)), l = std::max(0, x + cut), right = std::min(diameter, x + w - cut);
        auto p = buf + stride * row;
        if (right > l)
            std::fill(p + l, p + right, color);
        if (cut && l > 0 && right < diameter && right >= l) {
            unsigned a = unsigned((cut - edge) * 15 + .5f);
            p[l - 1] = blend(p[l - 1], color, a);
            p[right] = blend(p[right], color, a);
        }
    }
}
// Degrees clockwise, zero at 12 o'clock. Skip the center of the annulus.
void Paint::arc(int radius, int width, int start, int sweep, uint16_t color) {
    if (sweep <= 0 || radius <= 0 || width <= 0)
        return;
    constexpr float k = 0.01745329252f;
    float angle = start + (projected ? level * .1f : 0.f);
    float ax = std::sin(angle * k), ay = -std::cos(angle * k), bx = std::sin((angle + sweep) * k),
          by = -std::cos((angle + sweep) * k);
    float r1 = radius - width * .5f - .5f, r2 = radius + width * .5f + .5f;
    for (int row = 0; row < diameter; ++row) {
        float y = row - 232.5f;
        if (std::abs(y) > r2)
            continue;
        int last = int(std::sqrt(r2 * r2 - y * y));
        int first = std::abs(y) >= r1 ? 0 : int(std::sqrt(std::max(0.f, r1 * r1 - y * y)));
        for (int x0 = first; x0 <= last; ++x0) {
            float offset = x0 + .5f;
            float weight =
                std::min(1.f, width * .5f + .5f - std::abs(std::sqrt(offset * offset + y * y) - radius));
            if (weight <= 0)
                continue;
            for (int sign : {-1, 1}) {
                float x = sign * offset;
                bool after = ax * y - ay * x >= 0, before = x * by - y * bx >= 0;
                if (sweep < 360 && !(sweep <= 180 ? (after && before) : (after || before)))
                    continue;
                int col = sign > 0 ? 233 + x0 : 232 - x0;
                if (col >= 0 && col < diameter) {
                    auto &pix = buf[row * stride + col];
                    pix = blend(pix, color, unsigned(weight * 15 + .5f));
                }
            }
        }
    }
}
static int labelStart(int cx, const std::string &s, int size, int gap) {
    int width = -gap;
    const char *p = s.c_str();
    for (; *p;)
        width += lookup(size, decode(p)).advance + gap;
    return cx - width / 2;
}
static constexpr int baseline(int cy, int size) {
    return cy + int(size * .374f + .5f);
}
namespace speed {
namespace {
constexpr int base = baseline(cy, font) - top;
// A 4-bit pair yields two RGB565 pixels in display order, including the
// same antialiased edge values as Paint::label on a black background.
constexpr auto pairs = [] {
    std::array<uint32_t, 256> table{};
    for (unsigned i = 0; i < 256; ++i) {
        uint32_t a = __builtin_bswap16(blend(0, 0xffff, i >> 4));
        uint32_t b = __builtin_bswap16(blend(0, 0xffff, i & 15));
        table[i] = a | (b << 16);
    }
    return table;
}();
template <unsigned digit>
constexpr auto mask = [] {
    constexpr auto g = lookup(font, '0' + digit);
    static_assert(g.advance == advance && g.x <= 0 && g.w + g.x >= advance && !(g.x & 1) && !(g.w & 1));
    static_assert(base + g.y >= 0 && base + g.y + g.h <= rows * block);
    std::array<Band, rows> table{};
    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            int any = 0, all = 255;
            for (int j = 0; j < block; ++j) {
                int v = y * block + j - base - g.y;
                if (v < 0 || v >= g.h) {
                    all = 0;
                    continue;
                }
                const auto *row = pixels + g.offset + (v * g.w + x * block - g.x) / 2;
                for (int i = 0; i < block / 2; ++i) {
                    any |= row[i];
                    all &= row[i];
                }
            }
            if (any)
                table[y].occupied |= 1 << x;
            if (all == 255)
                table[y].solid |= 1 << x;
        }
    }
    return table;
}();
constexpr const Band *masks[] = {mask<0>.data(), mask<1>.data(), mask<2>.data(), mask<3>.data(),
                                 mask<4>.data(), mask<5>.data(), mask<6>.data(), mask<7>.data(),
                                 mask<8>.data(), mask<9>.data()};
constexpr auto *zero = &lookup(font, '0');
static_assert(&lookup(font, '9') == zero + 9);
} // namespace
const Band *bands(unsigned digit) {
    return masks[digit];
}

void Window::paint(uint16_t *dst) const {
    const int down = hud ? -w : w;
    const bool side = level == 900 || level == -900;
    const int width = side ? h : w;
    const int height = side ? w : h;
    int origin = hud ? (h - 1) * w : 0, dx = 1, dy = down;
    if (level == 900) {
        origin += w - 1;
        dx = down;
        dy = -1;
    } else if (level == -900) {
        origin += (h - 1) * down;
        dx = -down;
        dy = 1;
    } else if (level == 1800 || level == -1800) {
        origin += (h - 1) * down + w - 1;
        dx = -1;
        dy = -down;
    }
    // Clear old side margins and tracking only when the digit count changes.
    if (width > advance)
        std::memset(dst, 0, w * h * sizeof(*dst));
    for (int k = 0; k < value.count; ++k) {
        const int start = value.position(k) - left;
        const int first = std::max(0, start), end = std::min(width, start + advance);
        if (end <= first)
            continue;
        const auto &g = zero[value.glyph[k]];
        for (int j = 0; j < height; ++j) {
            const int v = row + j - base - g.y;
            const int offset = origin + j * dy + first * dx;
            if (v < 0 || v >= g.h) {
                for (int i = 0; i < end - first; ++i)
                    dst[offset + i * dx] = 0;
                continue;
            }
            const auto *src = pixels + g.offset + (v * g.w + first - start - g.x) / 2;
            if (dx == 1) {
                for (int i = 0; i < end - first; i += 2) {
                    const auto pair = pairs[*src++];
                    std::memcpy(dst + offset + i, &pair, sizeof(pair));
                }
            } else {
                for (int i = 0; i < end - first; i += 2) {
                    const auto pair = pairs[*src++];
                    dst[offset + i * dx] = uint16_t(pair);
                    dst[offset + (i + 1) * dx] = uint16_t(pair >> 16);
                }
            }
        }
    }
}
} // namespace speed

// The upright Jade speed label is alone on a black band. Erase the union
// of the old and new glyph bounds, including changes in centering at 9/10
// and 99/100. Negative tracking can put a neighbor inside that rectangle.
void Paint::replaceNumber(int cx, int cy, const std::string &before, int oldSize, const std::string &after,
                          int size, uint16_t ink, int gap, panel::Damage &damage) {
    int left = diameter, right = 0, top = diameter, bottom = 0;
    const bool sameLayout = oldSize == size && before.size() == after.size();
    auto include = [&](const std::string &text, int font) {
        int x = labelStart(cx, text, font, gap), base = baseline(cy, font);
        for (size_t i = 0; i < text.size(); ++i) {
            const auto &g = lookup(font, text[i]);
            // Both built-in speed fonts have tabular digits. The placeholder
            // has a different advance, so always include it in a transition.
            if (!sameLayout || before[i] != after[i]) {
                left = std::min(left, x + g.x);
                right = std::max(right, x + g.x + g.w);
            }
            top = std::min(top, base + g.y);
            bottom = std::max(bottom, base + g.y + g.h);
            x += g.advance + gap;
        }
    };
    include(before, oldSize);
    include(after, size);
    if (left >= right)
        return;
    rect(left, top, right - left, bottom - top, 0, black);
    label(cx, cy, after, size, ink, gap, left, right);
    for (int y = std::max(top, 0) / panel::rows * panel::rows; y < std::min(bottom, diameter); y += panel::rows)
        damage.mark(y, left, right);
}
void Paint::label(int cx, int cy, const std::string &s, int size, uint16_t color, int gap, int clipLeft,
                  int clipRight) {
    if (s.empty())
        return;
    int x = labelStart(cx, s, size, gap), base = baseline(cy, size);
    const char *p = s.c_str();
    while (*p) {
        const auto &g = lookup(size, decode(p));
        auto m = pixels + g.offset;
        if (projected && level) {
            auto sample = [&](int i, int j) {
                if (unsigned(i) >= g.w || unsigned(j) >= g.h)
                    return 0;
                int k = j * g.w + i;
                return (k & 1) ? m[k / 2] & 15 : m[k / 2] >> 4;
            };
            rotatedMask(buf, stride, level, x + g.x, base + g.y, g.w, g.h, color, [&](int u, int v) {
                int i = u >> 16, j = v >> 16, tx = (u >> 8) & 255, ty = (v >> 8) & 255;
                int a = sample(i, j) * (256 - tx) + sample(i + 1, j) * tx;
                int b = sample(i, j + 1) * (256 - tx) + sample(i + 1, j + 1) * tx;
                return (a * (256 - ty) + b * ty + 32768) >> 16;
            });
            x += g.advance + gap;
            continue;
        }
        const int first = std::max(0, std::max(0, clipLeft) - x - g.x);
        const int end = std::min<int>(g.w, std::min(diameter, clipRight) - x - g.x);
        for (int j = 0; first < end && j < g.h; ++j) {
            int v = j + g.y + base;
            if (v < 0 || v >= diameter)
                continue;
            auto row = buf + v * stride;
            for (int i = first; i < end; ++i) {
                int u = x + g.x + i, k = j * g.w + i;
                uint8_t a = (k & 1) ? m[k / 2] & 15 : m[k / 2] >> 4;
                if (a)
                    row[u] = blend(row[u], color, a);
            }
        }
        x += g.advance + gap;
    }
}
} // namespace dial
