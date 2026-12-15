#include "retro_face.hpp"
#include "glass.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace dial;
int main() {
    constexpr int stride = diameter + 2;
    std::vector<uint16_t> pixels(stride * diameter, 0x1234), visible(pixels);
    Paint g(pixels.data(), stride);
    retro::plate(g, rgb(retro::original));
    auto onScale = [&](float kmh, int r) {
        float angle = retro::radians(kmh);
        int x = std::lround(retro::axis + std::sin(angle) * r);
        int y = std::lround(retro::axis - std::cos(angle) * r);
        return pixels[y * stride + x];
    };
    assert(retro::radians(120) == 0.f && retro::radians(0) == -retro::radians(240));
    assert(retro::radians(255) == retro::radians(240));
    for (int kmh = 0; kmh <= 240; kmh += 20)
        assert(onScale(kmh, 210) == retro::ivory);
    for (int mph = 0; mph <= 140; mph += 20)
        assert(onScale(mph * 1.609344f, 109) == rgb(retro::original));

    Snapshot s;
    FaceAnimation anim;
    auto &drive = s.drive;
    drive.gear = 'D';
    drive.speed = 40;
    assert(retro::sweep(anim, drive, 0).drums == 40);
    drive.speed = 80;
    assert(retro::sweep(anim, drive, 10).needle == 40);
    assert(retro::sweep(anim, drive, 58).needle == 70);
    assert(retro::sweep(anim, drive, 106).needle == 80 && anim.fading);
    assert(retro::sweep(anim, drive, 170).drums == 80 && !anim.fading);
    drive.speed = 81;
    const auto start = retro::sweep(anim, drive, 180);
    const auto mid = retro::sweep(anim, drive, 260);
    assert(start.drums == 80 && mid.drums > 80 && mid.drums < 81);
    drive.speed = 79;
    const auto reverse = retro::sweep(anim, drive, 260);
    assert(reverse.needle == mid.needle && reverse.drums == mid.drums);
    assert(retro::sweep(anim, drive, 310).drums < mid.drums);
    drive.speed = missing;
    assert(retro::sweep(anim, drive, 311).drums == missing && !anim.fading);
    drive.speed = 14;
    assert(retro::sweep(anim, drive, 312).drums == 14 && !anim.fading);
    drive.gear = 'R';
    drive.speed = 3;
    assert(retro::sweep(anim, drive, 313).drums == 3 && !anim.fading);
    drive.speed = 0;
    assert(retro::sweep(anim, drive, 320).needle == 0);
    assert(retro::sweep(anim, drive, 480).drums == 0 && !anim.fading);

    // Sample halfway through each transition, including 009 ↔ 010 and
    // 099 ↔ 100. No other digit may move while a lower wheel is turning.
    for (int n = 0; n < 999; ++n) {
        for (int place : {1, 10, 100}) {
            const int base = n / place % 10 * 256;
            const bool carry = n / place != (n + 1) / place;
            assert(retro::phase(n * 256, place) == base);
            assert(retro::phase(n * 256 + 128, place) == base + (carry ? 128 : 0));
        }
    }
    assert(retro::phase(missing, 1) == missing);

    // The optimized RGB565 blend must round channels independently.
    for (unsigned a = 0; a <= 0xffff; ++a) {
        const unsigned b = (a * 3571 + 17) & 0xffff;
        for (unsigned t = 0; t <= 64; ++t) {
            auto channel = [&](unsigned x, unsigned y) { return (x * (64 - t) + y * t + 32) >> 6; };
            const unsigned ref = (channel(a >> 11, b >> 11) << 11) |
                                 (channel((a >> 5) & 63, (b >> 5) & 63) << 5) | channel(a & 31, b & 31);
            assert(retro::mix(a, b, t) == ref);
        }
    }
#ifdef TEST_INCREMENTAL
    // RGB565 values near zero share the range used by glow and edge codes.
    // Check decoding against the analytic material, including an arbitrary
    // color under the translucent part of the pointer.
    auto *cache = retro::backing();
    using Brush = retro::Backing;
    for (unsigned color : {0x000001u, 0x0000ffu, 0xffffffu, 0x00382cu, 0xff3a77u, retro::original}) {
        const auto tint = rgb(color);
        cache->prepare(tint, tint, retro::ivory);
        const retro::Material style(tint);
        for (int i = 0; i < Brush::rows; ++i) {
            for (int j = 0; j < Brush::cols; ++j) {
                const auto cell = cache->brush[i][j];
                const float v = (j - Brush::cols / 2) * .25f;
                if (cell == Brush::cap) {
                    assert(i == 4 || i == 72);
                    continue;
                }
                const auto sample = style.sample(i * 4 - 72.f, v);
                constexpr auto bg = rgb(0x746243);
                if (cell >= Brush::solid)
                    assert(sample.over(bg, tint) == cell);
                else if (cell < Brush::cap) {
                    assert(sample.over(bg, tint) == retro::mix(bg, tint, cell));
                    assert(sample.over(black, tint) == cache->halo[cell]);
                } else {
                    assert(cell - Brush::edge < Brush::bodyCols);
                    assert(sample.over(bg, tint) == cache->extra[i][cell - Brush::edge].over(bg, tint));
                }
            }
        }
    }
    std::puts("PASS Retro RGB565 blend and cached pointer colors including dark palettes");
#endif
    // Replay only tiles sent to the panel. No trailing glow or stale numerals.
    anim = {};
    g.incremental = true;
    int partials = 0;
    FaceColors colors;
    std::vector<uint16_t> clean(pixels);
    Paint fresh(clean.data(), stride);
    fresh.incremental = true;
    for (int i = 0; i < 544; ++i) {
        drive.speed = i == 521 ? missing : i < 261 ? i : std::max(0, 520 - i);
        drive.gear = i < 527 ? 'D' : i < 530 ? 'R' : 'P';
        s.battery.soc = i < 515 ? 100 : i < 524 ? 8 : missing;
        s.battery.km = i > 533 ? missing : 345;
        g.level = i == 526 ? 12 : 0;
        if (i == 270)
            colors = 0xff8012;
        if (i == 310)
            colors.outer = 0x24ef8c;
        if (i == 350)
            colors.needle = 0x407aff;
        if (i == 390)
            colors.digits = 0xffd321;
        if (i == 430)
            colors.accent = 0xb15aff;
        const auto hit = retro::draw(g, s, i >= 510, i >= 500, colors, &anim, i * 17);
        if (i >= 270 && i <= 430 && (i - 270) % 40 == 0)
            assert(!anim.partial);
        assert(hit.contains(252, 414) && !hit.contains(retro::drumCenterX, 352));
        if (anim.partial) {
            assert(!g.level);
            anim.updateMask.copyTo(pixels.data(), visible.data(), stride);
            ++partials;
        } else {
            visible = pixels;
        }
        assert(visible == pixels);
        // A dirty transfer agreeing with its source is not enough. Rebuild
        // from the bare plate to catch residue in the retained image too.
        auto reference = anim;
        reference.cached = false;
        fresh.level = g.level;
        retro::draw(fresh, s, i >= 510, i >= 500, colors, &reference, i * 17);
        assert(clean == pixels);
        for (int y = 0; y < diameter; ++y)
            assert(pixels[y * stride + diameter] == 0x1234);
    }
    assert(partials > 500);
    // Reconstruct LCD memory over a series of partial updates. Compare
    // against the same transform applied to the entire face every frame.
    Glass lens, control;
    std::vector<uint16_t> patch(pixels.size()), shown(patch), full(patch);
    s.battery.soc = 72;
    drive.gear = 'D';
    for (Pose pose : {Pose{}, Pose{120}, Pose{-891}, Pose{1799}, Pose{120, 16, -32}, Pose{-716, 125, -97}}) {
        anim = {};
        for (int i = 0; i < 65; ++i) {
            drive.speed = i == 31 ? missing : (i * 7) % 249;
            retro::draw(g, s, false, true, colors, &anim, i * 49);
            auto area = lens.instruments(pixels.data(), patch.data(), stride, pose, anim.updateMask,
                                         anim.instruments, !anim.partial, false, 0);
            area.copyTo(patch.data(), shown.data(), stride);
            auto all = control.instruments(pixels.data(), full.data(), stride, pose, {}, {}, true, false, 0);
            all.copyTo(full.data(), clean.data(), stride);
            for (int y = 0; y < diameter; ++y)
                for (int x = panel::crop.x[y]; x < diameter - panel::crop.x[y]; ++x)
                    assert(clean[y * stride + x] == shown[y * stride + x]);
        }
    }
    std::puts("PASS Retro retained source and projected transfers at six poses");
    // Compare a rolling speed against a second dial with the same static
    // scales but no pointer or speed. Both the current and previous live
    // pixels must be fresh on every transfer, even during a carry.
    drive.speed = missing;
    FaceAnimation empty;
    retro::draw(fresh, s, false, true, colors, &empty, 0);
    Glass background;
    std::vector<uint16_t> blank(full.size());
    std::vector<bool> previous(full.size());
    anim = {};
    for (int i = 0; i < 192; ++i) {
        Pose pose{(i - 96) * 6, int(62 * std::sin(i * .08)), int(92 * std::cos(i * .14))};
        drive.speed = i == 99 ? missing : (i * 3) % 241;
        retro::draw(g, s, false, true, colors, &anim, i * 51);
        auto area = lens.instruments(pixels.data(), patch.data(), stride, pose, anim.updateMask,
                                     anim.instruments, !anim.partial, true, i % 3);
        area.copyTo(patch.data(), shown.data(), stride);
        control.instruments(pixels.data(), full.data(), stride, pose, {}, {}, true, true, 0);
        background.instruments(clean.data(), blank.data(), stride, pose, {}, {}, true, true, 0);
        for (int y = 0; y < diameter; ++y)
            for (int x = panel::crop.x[y]; x < diameter - panel::crop.x[y]; ++x) {
                int at = y * stride + x;
                bool active = blank[at] != full[at];
                if (active || previous[at])
                    assert(shown[at] == full[at]);
                previous[at] = active;
            }
    }
    std::puts("PASS Retro moving needle, previous footprint and mechanical rolls over 192 projected poses");
    std::puts(
        "PASS Retro scales, needle, three mechanical wheels, carry, reversal, missing data and 544 panel frames");
}
