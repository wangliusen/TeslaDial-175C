// Exercise the S3 lighting path on the host, including the parallel strip seam.
#include "glass.hpp"
#include "halo.hpp"
#include "panel.hpp"
#include "ui.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>
using namespace dial;

static void parallel(halo::DrawBand draw, void *p) {
    std::thread worker(draw, p, 1);
    draw(p, 0);
    worker.join();
}

int main() {
    constexpr int stride = diameter + 5;
    std::vector<uint16_t> ref(stride * diameter, 0xad59), split(ref);
    std::vector<uint16_t> tight(diameter * diameter);
    halo::Renderer engine;
    halo::Input in;
    for (int i = 0; i < 120; ++i) {
        in.speed = i * 2;
        in.level = (i * 373) % 3600 - 1800;
        in.tiltX = int(305 * std::sin(i * .28));
        in.tiltY = int(315 * std::cos(i * .19));
        in.range = i & 1;
        in.footer = i % 7 == 3;
        in.alert = i % 5 == 0;
        auto a = engine.render(ref.data(), stride, in);
        if (i % 8 == 0) {
            engine.reset();
            engine.reset();
        }
        auto b = engine.render(split.data(), stride, in, parallel);
        assert(a && b && a.tapX == b.tapX && a.tapY == b.tapY);
        assert(ref == split);
        auto cropped = in;
        cropped.insets = panel::crop.x;
        std::fill(tight.begin(), tight.end(), 0xad59);
        assert(engine.render(tight.data(), diameter, cropped, parallel));
        for (int row = 0; row < diameter; row++) {
            int x = panel::crop.x[row];
            for (int col = x; col < diameter - x; col++)
                assert(ref[row * stride + col] == tight[row * diameter + col]);
            for (int col = diameter; col < stride; col++)
                assert(split[row * stride + col] == 0xad59);
        }
    }
    Glass glass;
    for (int level : {900, -900, 1800, 1210, -427, 0}) {
        Ui ui;
        Snapshot live;
        ui.begin(live, 75, 0);
        ui.render(ref.data(), stride);
        ui.touch(233, 392, 0);
        assert(ui.demo());
        for (int scene = 0; scene < 10; ++scene) {
            Pose pose{level, scene ? 0 : 110, scene ? 0 : -75};
            bool projected = ui.render(ref.data(), stride, pose, false);
            bool folded = ui.render(split.data(), stride, pose, true);
            assert(projected == folded);
            if (folded) {
                glass.set(Pose{level});
                unsigned badge = 0;
                for (int y = 96; y <= 130; y++)
                    for (int x = 179; x <= 287; x++) {
                        auto p = glass.project(x, y);
                        if ((split[p.y * stride + p.x] & 0xf800) >= 0xb000)
                            ++badge;
                    }
                assert(badge > 40);
                if (!scene) {
                    for (int k = 0; k < 2; ++k) {
                        auto p = glass.project(233, 411);
                        auto t = glass.touch(p.x, p.y);
                        assert(ui.energyAt(t.x, t.y));
                        ui.touch(t.x, t.y, 0);
                        assert(ui.rangeMode() == (k == 0));
                        assert(ui.render(split.data(), stride, pose, true));
                    }
                }
            } else
                assert(ref == split);
            ui.touch(folded ? 233 : 337, folded ? 113 : 66, 0);
            assert(ui.demo() && ui.screen() == Screen::Home);
        }
    }
    std::puts("PASS S3 strip parity, screen rotation, energy taps and demo scenes");
}
