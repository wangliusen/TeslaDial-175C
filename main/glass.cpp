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
    return output;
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
