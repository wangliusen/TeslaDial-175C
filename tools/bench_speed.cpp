// Host CPU comparison only. Include conversion/filling of DMA buffers for
// both faces, without pretending to measure QSPI, BLE or scanout time.
#include "ui.hpp"
#include <chrono>
#include <cstdio>
#include <vector>

using namespace dial;
namespace {
constexpr int n = diameter, steps = 480, laps = 12;
using Timer = std::chrono::steady_clock;

void run(int face) {
    Ui ui;
    auto state = sample(0);
    state.known = true;
    state.drive.speed = 0;
    ui.begin(state, 75, 0);
    ui.selectFace(face);
    std::vector<uint16_t> src(n * n), front(n * n), back(n * n);
    ui.render(src.data(), n, {}, true);
    alignas(64) uint32_t dma[2][n * panel::rows / 2];
    unsigned windows = 0, bytes = 0;
    std::vector<double> samples;
    samples.reserve(laps * steps);
    for (int i = 1; i <= (laps + 1) * steps; ++i) {
        int v = i % steps;
        state.drive.speed = std::min(v, steps - v);
        ui.update(state, i * 50);
        const auto begin = Timer::now();
        auto submit = [&](int pixels) {
            // Make every written byte observable even without a real LCD.
            asm volatile("" : : "r"(dma[windows & 1]) : "memory");
            ++windows;
            bytes += 2 * pixels;
        };
        speed::Delta delta{};
        if (ui.takeSpeedDelta(delta)) {
            delta.windows(0, false, [&](const speed::Window &s) {
                s.paint(reinterpret_cast<uint16_t *>(dma[windows & 1]));
                submit(s.w * s.h);
            });
        } else {
            ui.render(src.data(), n, {}, true);
            const auto &mask = ui.damage();
            mask.copyTo(src.data(), back.data(), n);
            for (int y = 0; y < n; y += panel::rows) {
                mask.windows(y, [&](int x, int end) {
                    const int h = std::min(panel::rows, n - y);
                    int w = panel::pack(dma[windows & 1], back.data(), y, h, x, end);
                    submit(w * h);
                });
            }
            back.swap(front);
        }
        const auto elapsed = Timer::now() - begin;
        if (i == steps)
            windows = bytes = 0;
        if (i > steps)
            samples.push_back(std::chrono::duration<double, std::micro>(elapsed).count());
    }
    std::sort(samples.begin(), samples.end());
    const auto count = samples.size();
    std::printf("%s changes=%zu bytes_per_lap=%u windows_per_lap=%u p50_us=%.3f p95_us=%.3f\n",
                shelf().at(face).id, count, bytes / laps, windows / laps, samples[count / 2],
                samples[count * 95 / 100]);
}
} // namespace

int main() {
    std::puts("Host CPU only; 0-240-0 km/h; includes DMA buffer preparation; no BLE, QSPI or panel.");
    run(jadeFace);
    run(speedFace);
}
