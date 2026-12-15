#include "glass.hpp"
#ifdef ESP_PLATFORM
#include "halo_worker.hpp"
#endif
#include "paint.hpp"
#include <cmath>
namespace dial {
namespace {
constexpr float rad = .01745329252f;
constexpr float focal = 690.f;
constexpr int one = 1 << 16;
constexpr float center = (diameter - 1) * .5f;
inline uint16_t mix565(uint16_t a, uint16_t b, unsigned t) {
    constexpr uint32_t mask = 0x07e0f81fu;
    uint32_t x = (uint32_t(a) * 0x10001u) & mask, y = (uint32_t(b) * 0x10001u) & mask;
    uint32_t m = ((x * (32 - t) + y * t) >> 5) & mask;
    return uint16_t(m | (m >> 16));
}
inline uint16_t sample(const uint16_t *src, int stride, int u, int v) {
    int x = u >> 16, y = v >> 16;
    if (unsigned(x) >= diameter - 1 || unsigned(y) >= diameter - 1)
        return unsigned(x) < diameter && unsigned(y) < diameter ? src[y * stride + x] : black;
    auto p = src + y * stride + x;
    uint16_t a = p[0], b = p[1], c = p[stride], d = p[stride + 1];
    if (a == b && c == d)
        return a == c ? a : mix565(a, c, (v >> 11) & 31);
    unsigned t = (u >> 11) & 31;
    return mix565(mix565(a, b, t), mix565(c, d, t), (v >> 11) & 31);
}
} // namespace
void Glass::index(const uint16_t *src, int stride) {
    // Index the unrotated frame only when content changes. Skip empty tiles
    // without fetching four PSRAM pixels per destination pixel.
    std::fill_n(occupied_, count, 0u);
    for (int y = 0; y < diameter; ++y) {
        auto &row = occupied_[y / block];
        for (int x = 0; x < diameter; x += block) {
            uint32_t bit = 1u << (x / block);
            if (row & bit)
                continue;
            for (int i = x; i < std::min(x + block, diameter); ++i)
                if (src[y * stride + i]) {
                    row |= bit;
                    break;
                }
        }
    }
}
void Glass::set(Pose p) {
    const float a = p.level * (.1f * rad), cs = std::cos(a), sn = std::sin(a);
    c_ = int(std::lround(cs * one));
    s_ = int(std::lround(sn * one));
    dx_ = int(std::lround(center * (one - c_ - s_)));
    dy_ = int(std::lround(center * (one + s_ - c_)));
    haloView_ = p.haloPlane && p.tilted();
    if (haloView_)
        halo_.set(p.tiltX, p.tiltY);
    if (!p.tilted()) {
        lens_ = {};
        return;
    }
    // A rigid circle rotated about its in-plane diameter and seen through a
    // pinhole camera. Recenter its projected ellipse, not the printed digits.
    // Vector form avoids applying two successive Euler rotations (unwanted roll).
    auto &l = lens_;
    const float theta = std::sqrt(float(p.tiltX) * p.tiltX + float(p.tiltY) * p.tiltY);
    l.nx = p.tiltX / theta;
    l.ny = p.tiltY / theta;
    l.hx = cs * l.nx - sn * l.ny;
    l.hy = sn * l.nx + cs * l.ny;
    const float angle = std::min(theta, 340.f) * (.1f * rad);
    l.sine = std::sin(angle);
    l.cosine = std::cos(angle);
    l.k = center * l.sine / focal;
    // Leave a little breathing room at steep angles for edge-to-edge artwork.
    l.scale = 1.f - .069f * l.sine;
    l.shortScale = l.scale * l.cosine / std::sqrt(1.f - l.k * l.k);
}
Point Glass::project(int x, int y) const {
    const float u = x - center, v = y - center;
    auto rounded = [](float x) { return int(std::lround(x + center)); };
    const auto &l = lens_;
    if (haloView_) {
        const auto q = halo_.project(u, v);
        return {rounded((q.x * c_ - q.y * s_) / one), rounded((q.x * s_ + q.y * c_) / one)};
    }
    if (!l.sine)
        return {rounded((u * c_ - v * s_) / one), rounded((u * s_ + v * c_) / one)};
    const float along = l.nx * u + l.ny * v, across = l.nx * v - l.ny * u;
    const float w = 1.f / (1.f - along * l.sine / focal);
    const float U = l.shortScale * (along - center * l.k) * w;
    const float V = l.scale * std::sqrt(1.f - l.k * l.k) * across * w;
    return {rounded(l.hx * U - l.hy * V), rounded(l.hy * U + l.hx * V)};
}
Point Glass::inverseFixed(int x, int y) const {
    const auto &l = lens_;
    float a = x - center, b = y - center;
    if (haloView_) {
        const auto p = halo_.inverse((a * c_ + b * s_) / one, (b * c_ - a * s_) / one);
        return {int((center + p.x) * one), int((center + p.y) * one)};
    }
    const float U = l.hx * a + l.hy * b, V = l.hx * b - l.hy * a;
    // Ray-plane intersection. A single inverse divide per mesh vertex.
    const float w = one / (l.shortScale + U * l.sine / focal);
    const float u = (U + l.shortScale * center * l.k) * w, v = l.cosine * V * w;
    return {int(center * one + l.nx * u - l.ny * v), int(center * one + l.ny * u + l.nx * v)};
}
Point Glass::touch(int x, int y) const {
    auto p = lens_.sine ? inverseFixed(x, y) : Point{dx_ + x * c_ + y * s_, dy_ - x * s_ + y * c_};
    return {(p.x + one / 2) >> 16, (p.y + one / 2) >> 16};
}
bool Glass::empty(int minU, int maxU, int minV, int maxV) const {
    int lo = std::max(minU >> 16, 0) / block;
    int hi = std::min((maxU >> 16) + 1, diameter - 1) / block;
    if (lo > hi || maxU < -one || maxV < -one || minV >= diameter * one)
        return true;
    int y0 = std::max(minV >> 16, 0) / block, y1 = std::min((maxV >> 16) + 1, diameter - 1) / block;
    const uint32_t mask = (2u << hi) - (1u << lo);
    for (int i = y0; i <= y1; i++)
        if (occupied_[i] & mask)
            return false;
    return true;
}
void Glass::perspective(const uint16_t *src, uint16_t *dst, int stride) {
    // Interpolate the inverse homography over 8x8 spans in Q16.16. Reuse the
    // previous vertex row and skip transparent tiles to limit PSRAM reads.
    constexpr int step = 8, cols = (diameter + step - 1) / step;
    Point grid[cols + 1];
    for (int i = 0; i <= cols; i++)
        grid[i] = inverseFixed(i * step, 0);
    for (int y = 0; y < diameter; y += step) {
        const int h = std::min(step, diameter - y);
        Point a = grid[0], b = grid[0] = inverseFixed(0, y + step);
        for (int i = 1; i <= cols; i++) {
            const int x = (i - 1) * step, w = std::min(step, diameter - x);
            Point c = grid[i], d = grid[i] = inverseFixed(x + step, y + step);
            bool blank = empty(std::min({a.x, b.x, c.x, d.x}), std::max({a.x, b.x, c.x, d.x}),
                               std::min({a.y, b.y, c.y, d.y}), std::max({a.y, b.y, c.y, d.y}));
            auto row = dst + y * stride + x;
            if (blank) {
                for (int j = 0; j < h; j++)
                    std::fill_n(row + j * stride, w, black);
            } else {
                int lu = a.x, lv = a.y, ru = c.x, rv = c.y;
                const int dlu = (b.x - a.x) >> 3, dlv = (b.y - a.y) >> 3, dru = (d.x - c.x) >> 3,
                          drv = (d.y - c.y) >> 3;
                for (int j = 0; j < h; j++) {
                    const int du = (ru - lu) >> 3, dv = (rv - lv) >> 3;
                    int u = lu, v = lv;
                    auto out = row + j * stride;
                    for (int k = 0; k < w; k++, u += du, v += dv)
                        out[k] = sample(src, stride, u, v);
                    lu += dlu;
                    lv += dlv;
                    ru += dru;
                    rv += drv;
                }
            }
            a = c;
            b = d;
        }
    }
    clipFace(dst, stride);
}
void Glass::clipFace(uint16_t *dst, int stride) const {
    // Clip the projected square to the actual screen. Leave the area outside
    // the circle black, even for custom artwork that extends into the corners.
    const auto &l = lens_;
    const float a = center * l.shortScale, b = center * l.scale;
    const float yy = a * a * l.hy * l.hy + b * b * l.hx * l.hx;
    const float slope = l.hx * l.hy * (a * a - b * b) / yy;
    const float span = a * b / std::sqrt(yy);
    for (int y = 0; y < diameter; ++y) {
        const float dy = y - center;
        const float mid = center + slope * dy;
        const float half = span * std::sqrt(std::max(0.f, 1.f - dy * dy / yy));
        const int first = std::clamp(int(std::ceil(mid - half)), 0, diameter);
        const int last = std::clamp(int(std::ceil(mid + half)), first, diameter);
        auto row = dst + y * stride;
        std::fill_n(row, first, black);
        std::fill(row + last, row + diameter, black);
    }
}
panel::Damage Glass::rotateDamage(const uint16_t *src, uint16_t *dst, int stride, Pose pose,
                                  const panel::Damage &input) {
    set(pose);
    panel::Damage output{};
    constexpr int step = panel::rows;
    // Project the footprint of each source tile in doubled Q16 coordinates.
    // Expand by one sample per edge for filtering and fixed-point rounding.
    for (int top = 0; top < diameter; top += step) {
        int bottom = std::min(top + step, diameter);
        for (auto bits = input.bits[top / step]; bits; bits &= bits - 1) {
            int left = 16 * __builtin_ctz(bits), end = std::min(left + 16, diameter);
            int u = left + end - diameter, v = top + bottom - diameter;
            int cx = (diameter - 1) * one + u * c_ - v * s_;
            int cy = (diameter - 1) * one + u * s_ + v * c_;
            int rx = (end - left + 2) * std::abs(c_) + (bottom - top + 2) * std::abs(s_);
            int ry = (end - left + 2) * std::abs(s_) + (bottom - top + 2) * std::abs(c_);
            int x0 = std::max(0, (cx - rx) >> 17), x1 = std::min(diameter, 1 + ((cx + rx) >> 17));
            int y0 = std::max(0, (cy - ry) >> 17), y1 = std::min(diameter, 1 + ((cy + ry) >> 17));
            for (int y = y0 / step * step; y < y1; y += step)
                output.mark(y, x0, x1);
        }
    }
    rotateWindows(src, dst, stride, pose, output);
    return output;
}
void Glass::rotateWindows(const uint16_t *src, uint16_t *dst, int stride, Pose pose,
                          const panel::Damage &output) {
    set(pose);
    constexpr int step = panel::rows;
    auto draw = [&](unsigned half) {
        for (int top = half * step; top < diameter; top += 2 * step) {
            output.windows(top, [&](int l, int end) {
                for (int y = top; y < std::min(diameter, top + step); y++) {
                    int u = dx_ + l * c_ + y * s_, v = dy_ - l * s_ + y * c_;
                    auto row = dst + y * stride;
                    for (int x = l; x < end; x++, u += c_, v -= s_)
                        row[x] = sample(src, stride, u, v);
                }
            });
        }
    };
#ifdef ESP_PLATFORM
    HaloWorker::dispatch([](void *p, unsigned half) { (*static_cast<decltype(draw) *>(p))(half); }, &draw);
#else
    draw(0);
    draw(1);
#endif
}
// Keep the middle of the readout current on every transfer. The two outer
// regions share the remaining bus bandwidth. A change of reading, a large
// step or the end of a turn always replaces both regions together.
panel::Damage Glass::scan(const uint16_t *src, uint16_t *dst, int stride, Pose pose, int field) {
    set(pose);
    panel::Damage windows{};
    constexpr int step = panel::rows;
    for (int y = 0; y < diameter; y += step) {
        if (!field || ((field == 1) == (y < 228))) {
            int x = panel::crop.x[y];
            windows.mark(y, x, diameter - x);
        } else if (y >= 156 && y < 300) {
            windows.mark(y, 144, 320);
        }
    }
    if (pose.haloPlane && !pose.level && !pose.tilted())
        windows.copyTo(src, dst, stride);
    else
        sampleWindows(src, dst, stride, windows, false);
    return windows;
}

// Publish the previous and current needle footprints and the whole speed
// readout on every transfer. Cycle the remaining strips without restarting
// the cycle when speed or the perspective mode changes.
panel::Damage Glass::haloScan(const uint16_t *src, uint16_t *dst, int stride, Pose pose, int speed, bool whole,
                              bool changing) {
    set(pose);
    panel::Damage live{};
    markQuad(live, {164, 183}, {301, 183}, {301, 298}, {164, 298});
    if (speed >= 0) {
        const float a = (-121.f + 242.f * std::min(speed, 240) / 240.f) * rad;
        const float dx = std::sin(a), dy = -std::cos(a);
        auto end = [&](int u, int v) {
            return Point{int(std::lround(center + u * dx - v * dy)),
                         int(std::lround(center + u * dy + v * dx))};
        };
        markQuad(live, end(80, -5), end(80, 5), end(227, 5), end(227, -5));
    }
    auto windows = live;
    windows.join(haloLive_);
    haloLive_ = live;
    // A third of the scale leaves time for tilt interpolation and avoids a
    // long transfer at the reversal. On an isolated speed update reserve
    // half that time for rebuilding the lit arc and antialiased digits.
    const int groups = whole ? 6 : (changing && !haloChanging_ ? 1 : 2);
    haloChanging_ = changing;
    for (int y = 0; y < diameter; y += panel::rows) {
        const int band = (y / (2 * panel::rows)) % 6;
        if ((band + 6 - haloCursor_) % 6 < groups) {
            const int x = panel::crop.x[y];
            windows.mark(y, x, diameter - x);
        }
    }
    haloCursor_ = (haloCursor_ + groups) % 6;
    if (!pose.level && !pose.tilted())
        windows.copyTo(src, dst, stride);
    else
        sampleWindows(src, dst, stride, windows, false);
    return windows;
}

// A homography maps the needle and each drum to convex quadrilaterals.
// Intersect their edges with each DMA strip. Pad for subpixel filtering
// and the rounding of projected corners. Only then quantize to 16 px.
void Glass::markQuad(panel::Damage &out, Point a, Point b, Point c, Point d) const {
    const Point q[] = {project(a.x, a.y), project(b.x, b.y), project(c.x, c.y), project(d.x, d.y)};
    constexpr int pad = 3;
    for (int y = 0; y < diameter; y += panel::rows) {
        int left = diameter, right = 0;
        const int top = y - pad, bottom = y + panel::rows + pad;
        for (int i = 0; i < 4; ++i) {
            auto p = q[i], r = q[(i + 1) % 4];
            if (p.y > r.y)
                std::swap(p, r);
            if (p.y > bottom || r.y < top)
                continue;
            int l = p.x, h = r.x;
            if (p.y < top)
                l += (top - p.y) * (r.x - p.x) / (r.y - p.y);
            if (r.y > bottom)
                h -= (r.y - bottom) * (r.x - p.x) / (r.y - p.y);
            left = std::min(left, std::min(l, h) - pad);
            right = std::max(right, std::max(l, h) + pad + 1);
        }
        if (left < right)
            out.mark(y, std::max(left, 0), std::min(right, diameter));
    }
}
panel::Damage Glass::instruments(const uint16_t *src, uint16_t *dst, int stride, Pose pose,
                                 const panel::Damage &damage, const panel::Instruments &parts, bool full,
                                 bool moving, int field) {
    set(pose);
    const bool flat = !pose.level && !pose.tilted();
    panel::Damage windows{};
    if (moving || full || parts.moved) {
        panel::Damage live{};
        if (parts.valid) {
            const float dx = std::sin(parts.angle), dy = -std::cos(parts.angle);
            auto vertex = [&](int u, int v) {
                return Point{int(std::lround(center + u * dx - v * dy)),
                             int(std::lround(center + u * dy + v * dx))};
            };
            markQuad(live, vertex(-69, -25), vertex(-69, 25), vertex(228, 17), vertex(228, -17));
        }
        if (moving) {
            // Include the old window on the next frame too, even when all
            // three digits roll at once and cross an LCD strip boundary.
            const int l = parts.x, r = l + 2 * parts.step + parts.width;
            const int t = parts.y, b = t + parts.height;
            markQuad(live, {l, t}, {r, t}, {r, b}, {l, b});
        }
        windows.join(lastInstruments_);
        lastInstruments_ = live;
        windows.join(live);
    }
    if (!full && flat && !moving) {
        windows = damage;
    } else if (!full && !moving) {
        for (int i = 0; i < 3; ++i) {
            if (!(parts.wheels & (1u << i)))
                continue;
            int l = parts.x + i * parts.step, r = l + parts.width, t = parts.y, b = t + parts.height;
            markQuad(windows, {l, t}, {r, t}, {r, b}, {l, b});
        }
    }
    if (moving || full) {
        for (int y = 0; y < diameter; y += panel::rows) {
            if (!full && (y / (panel::rows * 4)) % 3 != field)
                continue;
            int x = panel::crop.x[y];
            windows.mark(y, x, diameter - x);
        }
    }
    if (flat)
        windows.copyTo(src, dst, stride);
    else if (!moving && !pose.tilted())
        rotateWindows(src, dst, stride, pose, windows);
    else
        sampleWindows(src, dst, stride, windows, !moving);
    return windows;
}

void Glass::sampleWindows(const uint16_t *src, uint16_t *dst, int stride, const panel::Damage &windows,
                          bool smooth) {
    constexpr int step = panel::rows;
    auto draw = [&](unsigned half) {
        for (int top = half * step; top < diameter; top += 2 * step) {
            windows.windows(top, [&](int l, int end) {
                // During motion interpolate a screen-aligned mesh down each
                // strip. At rest evaluate every scanline for bilinear output.
                const int shift = haloView_            ? (lens_.sine < .3f ? 5 : 4)
                                  : lens_.sine < .085f ? 6
                                  : lens_.sine < .18f  ? 5
                                                       : 4;
                const int span = 1 << shift;
                struct Edge {
                    Point uv, delta;
                };
                Edge grid[(diameter + 15) / 16 + 1];
                const bool mesh = lens_.sine && !smooth;
                if (mesh) {
                    for (int i = l >> shift; i <= (end + span - 1) >> shift; ++i) {
                        const Point a = inverseFixed(i * span, top);
                        const Point b = inverseFixed(i * span, top + step);
                        grid[i] = {a, {(b.x - a.x) / step, (b.y - a.y) / step}};
                    }
                }
                for (int y = top; y < std::min(diameter, top + step); ++y) {
                    auto row = dst + y * stride;
                    int u = dx_ + l * c_ + y * s_, v = dy_ - l * s_ + y * c_;
                    if (!lens_.sine) {
                        // An affine row intersects the texture in one interval.
                        // Clip its endpoints once, then use a branch-free loop.
                        int x = l, last = end;
                        u += one / 2;
                        v += one / 2;
                        auto inside = [](int a, int b) {
                            return unsigned(a) < diameter * one && unsigned(b) < diameter * one;
                        };
                        while (x < last && !inside(u, v)) {
                            row[x++] = black;
                            u += c_;
                            v -= s_;
                        }
                        while (last > x && !inside(u + (last - 1 - x) * c_, v - (last - 1 - x) * s_))
                            row[--last] = black;
                        const int du = c_, dv = -s_;
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 4
#endif
                        for (; x < last; ++x, u += du, v += dv)
                            row[x] = src[(v >> 16) * stride + (u >> 16)];
                        continue;
                    }
                    // Anchor chords to the screen, never the window edge.
                    // A pixel shared by two fields must sample the same texel.
                    auto vertex = [&](int x) {
                        if (!mesh)
                            return inverseFixed(x, y);
                        auto &e = grid[x >> shift];
                        const Point uv = e.uv;
                        e.uv.x += e.delta.x;
                        e.uv.y += e.delta.y;
                        return uv;
                    };
                    int base = l & -span;
                    auto start = vertex(base);
                    for (int x = l; x < end; base += span) {
                        int next = std::min(base + span, end);
                        const Point stop = vertex(base + span);
                        const int du = (stop.x - start.x) >> shift, dv = (stop.y - start.y) >> shift;
                        int a = start.x + one / 2 + (x - base) * du;
                        int b = start.y + one / 2 + (x - base) * dv;
                        start = stop;
                        if (smooth || (haloView_ && y >= 184 && y < 256 && x < 300 && next > 166)) {
                            for (; x < next; ++x, a += du, b += dv)
                                row[x] = sample(src, stride, a - one / 2, b - one / 2);
                            continue;
                        }
                        int steps = next - x - 1;
                        if (unsigned(a) < diameter * one && unsigned(b) < diameter * one &&
                            unsigned(a + steps * du) < diameter * one &&
                            unsigned(b + steps * dv) < diameter * one) {
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC unroll 4
#endif
                            for (; x < next; ++x, a += du, b += dv)
                                row[x] = src[(b >> 16) * stride + (a >> 16)];
                        } else {
                            for (; x < next; ++x, a += du, b += dv)
                                row[x] = unsigned(a) < diameter * one && unsigned(b) < diameter * one
                                             ? src[(b >> 16) * stride + (a >> 16)]
                                             : black;
                        }
                    }
                }
            });
        }
    };
#ifdef ESP_PLATFORM
    HaloWorker::dispatch([](void *p, unsigned half) { (*static_cast<decltype(draw) *>(p))(half); }, &draw);
#else
    draw(0);
    draw(1);
#endif
}
void Glass::draw(const uint16_t *src, uint16_t *dst, int stride, Pose pose) {
    set(pose);
    if (pose.tilted()) {
        perspective(src, dst, stride);
        return;
    }
    if (!pose.level) {
        if (src != dst)
            std::memcpy(dst, src, diameter * stride * sizeof(uint16_t));
    } else {
        int a = (block - 1) * c_, b = (block - 1) * s_;
        int minU = std::min(0, a) + std::min(0, b), maxU = std::max(0, a) + std::max(0, b);
        int minV = std::min(0, a) + std::min(0, -b), maxV = std::max(0, a) + std::max(0, -b);
        for (int top = 0; top < diameter; top += block) {
            const int h = std::min(block, diameter - top);
            for (int left = 0; left < diameter; left += block) {
                const int w = std::min(block, diameter - left);
                int u = dx_ + left * c_ + top * s_, v = dy_ - left * s_ + top * c_;
                bool blank = empty(u + minU, u + maxU, v + minV, v + maxV);
                auto row = dst + top * stride + left;
                for (int j = 0; j < h; ++j, u += s_, v += c_) {
                    auto out = row + j * stride;
                    if (blank)
                        std::fill_n(out, w, black);
                    else {
                        int xx = u, yy = v;
                        for (int x = 0; x < w; ++x, xx += c_, yy -= s_)
                            out[x] = sample(src, stride, xx, yy);
                    }
                }
            }
        }
    }
}
} // namespace dial
