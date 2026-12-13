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
}
