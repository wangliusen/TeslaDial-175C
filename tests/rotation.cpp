// Rebuild the panel from changed strips and compare to the full bilinear pass.
#include "glass.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <vector>
using namespace dial;
int main() {
    constexpr int n = diameter;
    std::vector<uint16_t> src(n * n), shown(src), patch(src), full(src);
    Glass glass;
    for (int angle : {120, -428, 900, -1, 1800, 1348}) {
        const Pose p{angle};
        glass.index(src.data(), n);
        glass.draw(src.data(), shown.data(), n, p);
        for (int frame = 0; frame < 40; ++frame) {
            panel::Damage input;
            for (int i = frame; i < panel::strips * 30; i += 40) {
                int x = (i % 30) * 16, y = (i / 30) * panel::rows;
                input.mark(y, x, std::min(x + 16, n));
                for (int j = y; j < std::min(y + panel::rows, n); j++)
                    for (int k = x; k < std::min(x + 16, n); k++)
                        src[j * n + k] ^= uint16_t(k * 78 + j * 67 + angle);
            }
            std::fill(patch.begin(), patch.end(), 0xf0f0);
            auto d = glass.rotateDamage(src.data(), patch.data(), n, p, input);
            for (int y = 0; y < n; y += panel::rows)
                d.windows(y, [&](int x, int end) {
                    for (int j = y; j < std::min(y + panel::rows, n); ++j)
                        std::copy_n(&patch[j * n + x], end - x, &shown[j * n + x]);
                });
            glass.index(src.data(), n);
            glass.draw(src.data(), full.data(), n, p);
            assert(shown == full);
        }
    }
    std::cout << "PASS rotation damage, 240 frames at 6 angles\n";
    // Two stationary fields must reconstruct one complete scan. Check every
    // transmitted pixel against the inverse transform, including cut corners.
    for (int i = 0; i < n * n; ++i) src[i] = uint16_t(i * 631 + i / n);
    for (int angle : {0, 1, -1789, -901, 360, 900, 1257, 1799}) {
        for (auto tilt : {Point{0, 0}, Point{220, -135}, Point{-13, 45}, Point{0, 340}}) {
            auto pose = Pose{angle, tilt.x, tilt.y};
            pose.haloPlane = tilt.y == 45;
            glass.set(pose);
            for (Point p : {Point{120, 169}, Point{294, 312}, Point{225, 411}}) {
                auto display = glass.project(p.x, p.y);
                auto touch = glass.touch(display.x, display.y);
                assert(std::abs(p.x - touch.x) <= 1 && std::abs(p.y - touch.y) <= 1);
            }
            std::fill(shown.begin(), shown.end(), 0);
            std::fill(full.begin(), full.end(), 0);
            auto all = glass.scan(src.data(), full.data(), n, pose, 0);
            auto top = glass.scan(src.data(), patch.data(), n, pose, 1);
            top.copyTo(patch.data(), shown.data(), n);
            auto bottom = glass.scan(src.data(), patch.data(), n, pose, 2);
            bottom.copyTo(patch.data(), shown.data(), n);
            assert(shown == full);
            for (int y = 0; y < n; y += panel::rows) {
                int i = y / panel::rows;
                assert((top.bits[i] | bottom.bits[i]) == all.bits[i]);
                if (y >= 156 && y < 300)
                    assert((top.bits[i] & bottom.bits[i]) == ((1u << 20) - (1u << 9)));
                if (pose.tilted()) continue;
                all.windows(y, [&](int l, int end) {
                    for (int j = y; j < std::min(n, y + panel::rows); ++j)
                        for (int x = l; x < end; ++x) {
                            auto q = glass.touch(x, j);
                            int expected = unsigned(q.x) < n && unsigned(q.y) < n ? src[q.y*n + q.x] : 0;
                            assert(shown[j*n + x] == expected);
                        }
                });
            }
        }
    }
    std::cout << "PASS continuous leveling, center coverage, rim reconstruction and inverse mapping\n";
    // At a fixed pose each mask must converge to the same full frame even
    // if the speed changes on alternating transfers. The cap never lags.
    for (int angle : {0, 123, 899, 1799, -1800, -1799, -910}) {
        for (auto tilt : {Point{0, 0}, Point{74, 128}, Point{-117, -285}, Point{340, 0}}) {
            Pose pose{angle, tilt.x, tilt.y, true, true};
            std::fill(shown.begin(), shown.end(), 0);
            std::fill(full.begin(), full.end(), 0);
            auto all = glass.scan(src.data(), full.data(), n, pose, 0);
            panel::Damage unionMask{};
            for (int frame = 0; frame < 4; ++frame) {
                auto d = glass.haloScan(src.data(), patch.data(), n, pose, 88 + frame, false, frame % 2 == 0);
                unionMask.join(d);
                d.copyTo(patch.data(), shown.data(), n);
                for (auto p :
                     {Point{233, 233}, Point{233, 411}, Point{233, 113}, Point{183, 204}, Point{280, 278}}) {
                    auto pos = glass.project(p.x, p.y);
                    auto hit = glass.touch(pos.x, pos.y);
                    assert(std::abs(hit.x - p.x) <= 1 && std::abs(hit.y - p.y) <= 1);
                    if (p.y > 180 && p.y < 300)
                        assert(d.bits[pos.y / panel::rows] & (1u << (pos.x / 16)));
                }
            }
            for (int i = 0; i < panel::strips; ++i)
                assert((unionMask.bits[i] & all.bits[i]) == all.bits[i]);
            for (int y = 0; y < n; y += panel::rows)
                all.windows(y, [&](int l, int r) {
                    for (int j = y; j < std::min(n, y + panel::rows); ++j)
                        assert(std::equal(shown.begin() + j * n + l, shown.begin() + j * n + r,
                                          full.begin() + j * n + l));
                });
        }
    }
    std::cout << "PASS Halo motion windows, speed cap and battery hits through +/-180\n";
}
