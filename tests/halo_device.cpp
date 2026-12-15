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
#ifdef HALO_SCANLINE
    // Each incremental step must be bit-identical to a fresh retained
    // surface. Never reuse the incremental renderer for the reference.
    {
        halo::Renderer motion;
        halo::Input frame;
        frame.energyArc = false;
        frame.retained = true;
        for (int t = 0; t <= 504; ++t) {
            frame.speed = t <= 252 ? t : 504 - t;
            frame.speedOnly = false;
            auto a = engine.render(ref.data(), stride, frame);
            frame.speedOnly = t != 0;
            auto b = motion.render(split.data(), stride, frame, parallel);
            assert(a && b && a.tapX == b.tapX && a.tapY == b.tapY && ref == split);
        }
        frame.fixedTint = true;
        frame.accent = 0xb453ed;
        frame.range = true;
        frame.gear = 'R';
        for (int speed : {42, 44, 38, 39, 120, 110, 118, 107, 235, 246, 238, 0, -9999}) {
            frame.speed = speed;
            frame.alert = speed < 0;
            frame.speedOnly = false;
            auto a = engine.render(ref.data(), stride, frame);
            if (speed == 120)
                motion.reset();
            frame.speedOnly = speed != 42;
            auto b = motion.render(split.data(), stride, frame, parallel);
            assert(a && b && a.tapX == b.tapX && a.tapY == b.tapY && ref == split);
        }
        // Real Home UI enters motion, changes speed and returns to a
        // native frame without borrowing the logical surface for display.
        Snapshot car = sample(0);
        car.known = true;
        Ui ui;
        ui.begin(car, 60, 0);
        ui.selectFace(haloFace);
        assert(ui.render(ref.data(), stride, {}, true, HaloFrame::Start));
        car.drive.speed = 92;
        ui.update(car, 90);
        assert(ui.render(ref.data(), stride, {}, true, HaloFrame::Speed));
        assert(ui.energyAt(233, 411));
        assert(ui.render(split.data(), stride, {}, true, HaloFrame::Start));
        assert(ref == split);
        Pose pose{1799, 70, -85, true};
        assert(ui.render(split.data(), stride, pose, true));
        frame = {};
        frame.speed = 92;
        frame.energyArc = false;
        frame.level = pose.level;
        frame.tiltX = pose.tiltX;
        frame.tiltY = pose.tiltY;
        auto target = engine.render(ref.data(), stride, frame);
        assert(target && ui.energyAt(target.tapX, target.tapY));
        assert(ref == split);
        std::puts(
            "PASS Halo retained light, speed, needle, native settle and range, including reset and reverse sweeps");
    }
#endif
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
