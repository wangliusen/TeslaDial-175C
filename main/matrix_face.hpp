#pragma once
#include "faces.hpp"
#include <cmath>

namespace dial::matrix {
// Nine columns, fifteen rows. Bit 8 is the leftmost LED. Rounded shoulders,
// double stems and a foot on 1 keep the digits distinct at a glance.
constexpr uint16_t glyph[][15] = {
    {124,254,455,387,387,387,387,387,387,387,387,387,455,254,124}, // 0
    { 24, 56,120,248,216, 24, 24, 24, 24, 24, 24, 24, 24,255,255},
    {124,254,455,387,  3,  7, 30, 60,120,224,448,384,384,511,511},
    {254,511,  7,  3,  3,  7,126,124, 14,  7,  3,  3,  7,511,254},
    { 12, 28, 60, 60,108,108,204,396,396,511,511, 12, 12, 12, 12},
    {511,511,384,384,384,384,508,510,  7,  3,  3,  3,391,254,124},
    {124,254,455,387,384,384,508,510,391,387,387,387,455,254,124},
    {511,511,  3,  7,  6, 14, 12, 28, 24, 56, 48, 48, 48, 48, 48},
    {124,254,455,387,387,455,254,254,455,387,387,387,455,254,124},
    {124,254,455,387,387,387,455,255,127,  3,  3,387,455,254,124},
    {  0,  0,  0,  0,  0,  0,254,254,  0,  0,  0,  0,  0,  0,  0}
};

// All elements are on black. Use coverage at the edge of each LED and tick.
inline uint16_t shade(uint16_t color, int alpha) {
    if (alpha >= 256) return color;
    const uint32_t lanes = (color | (uint32_t(color) << 16)) & 0x07e0f81fu;
    const uint32_t value = ((lanes * uint32_t((alpha+4) >> 3)) >> 5) & 0x07e0f81fu;
    return uint16_t(value | (value >> 16));
}

// Offsets are quarter pixels. Keep the outermost dots clear of the scale,
// the demo mark above and the fixed energy gauge on the left.
struct Layout {
    int count, step, dy, left, top, width, height;
    Layout(int speed, int x4, int y4) {
        count = speed < 0 || speed > 999 ? 2 : speed >= 100 ? 3 : speed >= 10 ? 2 : 1;
        step = count == 3 ? 9 : 12;
        dy = count == 3 ? 10 : step;
        width = (count*10 - 1)*step;
        height = 14*dy + step;
        left = 258 - width/2 + ((x4 + 2) >> 2);
        top = 194 - height/2 + ((y4 + 2) >> 2);
    }
};
// Mark directly in panel coordinates. Quantizing first to source DMA
// windows and then to panel windows would enlarge every rotated patch twice.
inline void mark(Paint &g, panel::Damage &mask, int x, int y, int w, int h) {
    if (!g.level) {
        for (int top = y / panel::rows * panel::rows; top < y+h; top += panel::rows)
            mask.mark(top, x, x+w);
        return;
    }
    constexpr float center = (diameter - 1)*.5f;
    const float angle = g.level*.001745329252f, c = std::cos(angle), s = std::sin(angle);
    // Each projected 8x8 cell includes the bilinear footprint and Q16 rounding.
    for (int j = 0; j < h; j += 8) {
        const int height = std::min(8, h-j);
        const float v = y+j + (height-1)*.5f - center;
        for (int i = 0; i < w; i += 8) {
            const int width = std::min(8, w-i);
            const float u = x+i + (width-1)*.5f - center;
            const float cx = center + c*u - s*v, cy = center + s*u + c*v;
            const float rx = .5f*((width+1)*std::fabs(c) + (height+1)*std::fabs(s)) + .05f;
            const float ry = .5f*((width+1)*std::fabs(s) + (height+1)*std::fabs(c)) + .05f;
            const int lo = std::max(0,int(cy-ry)), hi = std::min(diameter-1,int(cy+ry));
            for (int k = lo / panel::rows; k <= hi / panel::rows; ++k)
                mask.mark(k*panel::rows, int(cx-rx), int(cx+rx)+1);
        }
    }
}
inline void digits(Paint &g, int speed, int x4, int y4, FaceAnimation *state) {
    const bool valid = speed >= 0 && speed <= 999;
    const Layout box(speed, x4, y4);
    const int step = box.step;
    const bool patch = state && state->partial;
    int previous = patch ? state->plateSpeed : missing;
    bool compare = false;
    if (patch) {
        const auto &prev = state->matrix;
        const Layout old(previous, prev.dx, prev.dy);
        compare = box.count == old.count && x4 == prev.dx && y4 == prev.dy;
        if (compare && speed == previous) return;
        if (box.count != old.count || old.left != box.left || old.top != box.top) {
            // Only erase exposed borders. All LED cells overwrite their
            // complete tile, including dark dots and antialiased edges.
            if (box.count != old.count)
                g.rect(old.left, old.top, old.width, old.height, 0, black);
            else {
                int dx = box.left - old.left, dy = box.top - old.top;
                if (dy) g.rect(old.left, dy > 0 ? old.top : box.top+box.height,
                               old.width, std::abs(dy), 0, black);
                if (dx) g.rect(dx > 0 ? old.left : box.left+box.width, old.top,
                               std::abs(dx), old.height, 0, black);
                for (int i = 1; i < box.count; ++i)
                    g.rect(box.left + (10*i-1)*step, box.top, step, box.height, 0, black);
                if (box.dy > step)
                    for (int i = 1; i < 15; ++i)
                        g.rect(box.left, box.top+i*box.dy-1, box.width, 1, 0, black);
            }
            mark(g, state->updateMask, old.left, old.top, old.width, old.height);
        }
    }
    // Coverage is shared by all dots. Higher places use jade, units white.
    uint16_t tile[3][12][12];
    const float fx = ((x4+2)&3)*.25f - .5f, fy = ((y4+2)&3)*.25f - .5f;
    for (int y = 0; y < step; ++y) {
        for (int x = 0; x < step; ++x) {
            const float u = 2*x + 1 - step - 2*fx, v = 2*y + 1 - step - 2*fy;
            const float coverage = .405f*step + .5f - .5f*std::sqrt(float(u*u + v*v));
            const int a = int(std::clamp(coverage, 0.f, 1.f)*256);
            tile[1][y][x] = shade(valid ? rgb(0xf7ffff) : grey, a);
            tile[2][y][x] = shade(valid ? rgb(0x66c7ac) : grey, a);
            tile[0][y][x] = shade(rgb(0x071513), a);
        }
    }
    for (int n = box.count - 1; n >= 0; --n, speed /= 10, previous /= 10) {
        const int x0 = box.left + 10*n*step;
        if (compare && valid && state->plateSpeed >= 0 && state->plateSpeed <= 999 &&
            speed % 10 == previous % 10) continue;
        if (patch) mark(g, state->updateMask, x0, box.top, 9*step, box.height);
        const int on = n == box.count-1 ? 1 : 2;
        const auto &bits = glyph[valid ? speed % 10 : 10];
        for (int row = 0; row < 15; ++row) {
            const int y = box.top + row*box.dy;
            // Write in screen order so each PSRAM cache line is visited once.
            for (int j = 0; j < step; ++j) {
                auto *out = g.frameBuffer() + (y+j)*g.rowStride() + x0;
                for (int col = 0; col < 9; ++col, out += step) {
                    auto *dot = tile[(bits[row] & (256 >> col)) ? on : 0][j];
                    if (step == 12) std::memcpy(out, dot, 12*sizeof(uint16_t));
                    else std::memcpy(out, dot, 9*sizeof(uint16_t));
                }
            }
        }
    }
}

inline void scale(Paint &g, int speed, uint16_t active, FaceAnimation *state) {
    const bool patch = state && state->partial;
    auto lit = [](int v, int i) { return v >= 0 && v <= 999 && v*3 >= i*10; };
    // A speed scale, not an RPM simulation. Saturate the arc only.
    for (int i = 0; i <= 72; ++i) {
        if (patch && (i%12 == 0 || lit(speed, i) == lit(state->plateSpeed, i))) continue;
        const float angle = (i*3.5f - 126.f)*.01745329252f;
        const float dx = std::sin(angle), dy = -std::cos(angle);
        const float cx = 232.5f + dx*211, cy = 232.5f + dy*211;
        if (i % 12 == 0) {
            g.label(int(cx+.5f), int(cy+.5f), std::to_string(i/12*40), 18, snow);
            continue;
        }
        if (i % 12 == 1 || i % 12 == 11) continue;
        if (patch) mark(g, state->updateMask, int(cx)-10, int(cy)-10, 22, 22);
        const uint16_t ink = lit(speed, i) ? active : rgb(0x28796d);
        for (int y = int(cy)-10; y <= int(cy)+11; ++y) {
            auto *out = g.frameBuffer() + y*g.rowStride();
            for (int x = int(cx)-10; x <= int(cx)+11; ++x) {
                const float a = x-cx, b = y-cy;
                const float along = std::max(0.f, std::fabs(a*dx + b*dy) - 5.f);
                const float side = a*dy - b*dx;
                const float r2 = along*along + side*side;
                if (r2 < 20.25f)
                    out[x] = shade(ink, int((20.25f-r2)*32));
            }
        }
    }
}

inline EnergyArea draw(Paint &g, const Snapshot &s, bool range, bool demo, uint32_t fixedColor,
                       FaceAnimation *state) {
    g.projected = false;
    const auto &d = s.drive;
    const int center = range ? 174 : 164;
    constexpr int rowY = 318, readoutSize = 30;
    const EnergyArea hit{rowY, range ? 60 : 50, 30, center};
    const int limit = d.speed >= 100 && d.speed <= 999 ? 24 : 36;
    const int dx = std::clamp(-g.tiltX / 3, -limit, limit);
    const int dy = std::clamp(-g.tiltY / 4, -24, 24);
    if (state) {
        const auto &prev = state->matrix;
        state->partial = g.incremental && state->cached && prev.source == g.frameBuffer() &&
            !state->lightBadge && prev.demo == demo && prev.color == fixedColor &&
            state->lastGear == d.gear && state->lastValue == s.battery.soc &&
            state->lastRange == range && (!range || prev.km == s.battery.km);
        state->updateMask = {};
    }
    if (!state || !state->partial)
        g.rect(0, 0, diameter, diameter, 0, black);
    scale(g, d.speed, rgb(fixedColor ? fixedColor : 0xffef21), state);
    digits(g, d.speed, dx, dy, state);
    if (state) {
        state->matrix = {dx, dy, s.battery.km, demo, fixedColor, g.frameBuffer()};
        state->cached = g.incremental && !state->lightBadge;
        state->plateSpeed = d.speed;
        state->lastGear = d.gear;
        state->lastValue = s.battery.soc;
        state->lastRange = range;
        if (state->partial) return hit;
    }
    const int soc = s.battery.soc;
    const bool known = soc >= 0 && soc <= 100;
    const auto ink = known && soc < 15 ? amber : snow;
    // The left column is always SOC, even while the text shows range.
    const int bars = known ? std::clamp((14*soc+50)/100, int(soc > 0), 13 + int(soc == 100)) : 0;
    for (int y = 0; y < 210; ++y) {
        if (y % 15 >= 13) continue;
        const int h = y - 104;
        const int left = 208 - int(std::sqrt(float(154*154 - h*h)));
        const auto fill = !known ? rgb(0x1b2325) : bars > 13 - y/15 ? ink : rgb(0x233834);
        g.rect(left, 128+y, 106-left, 1, 0, fill);
    }
    g.rect(110, 126, 2, 212, 1, snow);
    const int value = range ? s.battery.km : known ? soc : missing;
    const auto label = (value < 0 ? "--" : std::to_string(value)) + (range ? " km" : "%");
    const auto color = value < 0 ? grey : ink;
    g.label(center, rowY, label, range ? 24 : readoutSize, color);
    const auto gear = d.gear == 'R' ? amber : d.gear == '-' ? grey : rgb(fixedColor ? fixedColor : 0xbeff42);
    g.label(350, rowY, std::string(1, d.gear), readoutSize, gear);
    if (demo) g.label(233, 83, "演示 >", 18, amber);
    return hit;
}
} // namespace dial::matrix
