// Host test. No port, board or ESP-IDF installation required.
#include "halo.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <vector>

using namespace dial::halo;
int main() {
    Renderer engine;
    Input v;
    constexpr uint16_t sentinel = 0xad59;
    constexpr int stride = side + 5;
    std::vector<uint16_t> pixels(stride * (side + 2), sentinel);
    uint16_t *dst = pixels.data() + stride;
    assert(!engine.render(nullptr, side, v));
    assert(!engine.render(dst, side - 1, v));
#if defined(ESP_PLATFORM) || defined(HALO_FAST_LIGHT)
    constexpr int baseFaces = 1104, topFaces = 1392, normalFaces = 1212;
#else
    constexpr int baseFaces = 2016, topFaces = 2448, normalFaces = 2178;
#endif
    auto validate = [&]() {
        auto frame = engine.render(dst, stride, v);
        assert(frame && frame.strips == (side + strip - 1) / strip && frame.triangles >= baseFaces &&
               frame.triangles <= topFaces);
        assert(frame.tapX > 170 && frame.tapX < 296 && frame.tapY >= 350 && frame.tapY < 439);
        assert(std::abs(frame.yaw - std::clamp(v.tiltX, -340, 340) * .1f) < .01f);
        assert(std::abs(frame.pitch - std::clamp(v.tiltY, -340, 340) * .1f) < .01f);
        for (int y = 0; y < side; ++y)
            for (int x = side; x < stride; ++x)
                assert(dst[y * stride + x] == sentinel);
        for (int x = 0; x < stride; ++x)
            assert(pixels[x] == sentinel && dst[side * stride + x] == sentinel);
        return frame;
    };
    auto zero = validate();
    assert(zero.triangles == normalFaces && zero.tapX == 233 && zero.tapY == 411);
    assert(zero.yaw == 0 && zero.pitch == 0);
    // The 120 mark should reach the top of the 466 px dial at rest.
    assert(dst[10 * stride + 233] == 0xffff);
    assert(std::count_if(pixels.begin(), pixels.end(), [](uint16_t c) { return c == 0xffff; }) > 500);
    auto normal = pixels;
    v.range = true;
    validate();
    assert(!std::equal(normal.begin(), normal.end(), pixels.begin()));
    assert(std::equal(normal.begin(), normal.begin() + stride * 350, pixels.begin()));
    v.range = false;
    v.hueOffset = 100;
    validate();
    assert(normal != pixels);
    v.hueOffset = 0;
    validate();
    assert(normal == pixels);
    for (int i = -1; i <= 260; ++i) {
        v.speed = i;
        v.soc = i % 101;
        v.gear = "PRND"[(i + 1) % 4];
        v.tiltX = int(340 * std::sin(i * .22f));
        v.tiltY = int(340 * std::cos(i * .22f));
        v.hueOffset = (i + 1) * 13 % 360;
        v.range = (i % 3 == 1);
        v.alert = (i % 5 == 1);
        v.footer = (i % 7 == 6);
        v.over = i > 200;
        auto frame = validate();
        if (i >= 240)
            assert(frame.triangles == topFaces);
    }
    v = Input{};
    validate();
    assert(normal == pixels);
    std::printf("PASS A3D frame extent, %d strips, pose, reproducibility, colour and range through -1..260\n",
                (side + strip - 1) / strip);
}
