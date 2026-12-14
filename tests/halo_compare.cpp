// Compare both S3 pipelines using identical cameras, materials and overlays.
#include "halo.hpp"
#include "panel.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>
using namespace dial::halo;
static void split(DrawBand draw, void *ctx) {
    draw(ctx, 1);
    draw(ctx, 0);
}
static int error(uint16_t a, uint16_t b) {
    return std::max({std::abs((a >> 11) - (b >> 11)) * 8, std::abs(((a >> 5) & 63) - ((b >> 5) & 63)) * 4,
                     std::abs((a & 31) - (b & 31)) * 8});
}
int main() {
    Renderer renderer;
    Input input;
    constexpr int stride = side + 3;
    std::vector<uint16_t> a(stride * (side + 2), 0x5aa5), b(a);
    long long sum = 0, total = 0, visible = 0;
    int worst = 0;
    for (int i = -1; i <= 260; ++i) {
        input.speed = i;
        input.tiltX = int(340 * std::sin(.22 * i));
        input.tiltY = int(340 * std::cos(.35 * i));
        input.level = (i * 137) % 3600 - 1800;
        input.soc = i % 101;
        input.range = i % 2;
        input.over = i > 200;
        input.insets = dial::panel::crop.x;
        input.scanline = false;
        auto ref = renderer.render(a.data() + stride, stride, input, split);
        input.scanline = true;
        auto alt = renderer.render(b.data() + stride, stride, input, split);
        assert(ref && alt && ref.triangles == alt.triangles && ref.tapX == alt.tapX && ref.tapY == alt.tapY);
        int large = 0;
        for (int y = 0; y < side + 2; ++y) {
            for (int x = 0; x < stride; ++x) {
                int j = y * stride + x;
                if (y == 0 || y == side + 1 || x >= side) {
                    assert(b[j] == 0x5aa5);
                    continue;
                }
                if (x < input.insets[y - 1] || x >= side - input.insets[y - 1])
                    continue;
                int e = error(a[j], b[j]);
                sum += e;
                ++total;
                large += e > 32;
                visible += e != 0;
            }
        }
        worst = std::max(large, worst);
    }
    printf("frames=262 samples=%lld differing=%lld meanMaxChannelError=%.4f worstFramePixelsOver32=%d\n", total,
           visible, double(sum) / total, worst);
    assert(sum < total && worst < 500);
}
