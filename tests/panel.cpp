// Exercise the same packing loop and panel windows as the ESP32-S3 DMA job.
#include "panel.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <vector>
using namespace dial::panel;

int main() {
    std::vector<uint16_t> pixels(side * side);
    for (int i = 0; i < side * side; ++i)
        pixels[i] = uint16_t(i * 71 + 93);
    std::vector<uint32_t> dma(side * rows / 2 + 1);
    auto *bytes = reinterpret_cast<uint8_t *>(dma.data());
    int transferred = 0;
    for (int y = 0; y < side; y += rows) {
        int x = crop.x[y], h = std::min(rows, side - y);
        std::fill(dma.begin(), dma.end(), 0xadadadadu);
        int w = pack(dma.data(), pixels.data(), y, h, x);
        assert(!(x & 1) && !(h & 1) && !(w & 1) && x >= 0 && w == side - 2 * x && w > 0);
        for (int i = y; i < y + h; ++i)
            for (int j = 0; j < side; ++j) {
                if (j < x || j >= x + w) {
                    int dx = 2 * j + 1 - side, dy = 2 * i + 1 - side;
                    assert(dx * dx + dy * dy > side * side);
                    continue;
                }
                int index = 2 * ((i - y) * w + j - x);
                assert((bytes[index] << 8 | bytes[index + 1]) == pixels[i * side + j]);
            }
        assert(dma[h * w / 2] == 0xadadadadu);
        transferred += w * h * 2;
    }
    assert(transferred < side * side * 2);
    std::printf("PASS round panel, aligned strips, all visible RGB565 pixels, %d bytes/frame\n", transferred);
}
