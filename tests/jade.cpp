#include "ui.hpp"
#include "glass.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace dial;
namespace {
using Image = std::vector<uint16_t>;
constexpr int n = diameter;

unsigned bytes(const panel::Damage &mask) {
    unsigned total = 0;
    for (int y = 0; y < n; y += panel::rows)
        mask.windows(y, [&](int l, int r) { total += 2 * (r - l) * std::min(panel::rows, n - y); });
    return total;
}

void compare() {
    Image source(n * n, 0xa55a), expected(n * n), output(n * n), screen(n * n), rotated(n * n);
    Glass glass;
    for (int level : {0, 900, 1800, -900}) {
        FaceAnimation state{};
        Snapshot car = sample(0);
        bool range = false, demo = false;
        FaceColors colors{};
        unsigned frames = 0;
        auto frame = [&](int speed) {
            car.drive.speed = speed;
            Paint g(source.data(), n), full(expected.data(), n);
            g.level = level;
            g.incremental = true;
            auto hit = drawDrive(g, car, jadeFace, demo, range, &state, 0, colors);
            drawDrive(full, car, jadeFace, demo, range, nullptr, 0, colors);
            assert(hit.contains(233, 374) && source == expected);
            assert(state.partial == (frames > 0));
            if (level) {
                glass.index(expected.data(), n);
                glass.draw(expected.data(), rotated.data(), n, Pose{level});
            }
            const Image &reference = level ? rotated : expected;
            if (!frames++) {
                screen = reference;
                return 0u;
            }
            // Simulate alternating LCD buffers with no reusable pixels.
            std::fill(output.begin(), output.end(), 0x5a5a);
            auto mask = state.updateMask;
            if (level)
                mask = glass.rotateDamage(source.data(), output.data(), n, Pose{level}, mask);
            else
                mask.copyTo(source.data(), output.data(), n);
            mask.copyTo(output.data(), screen.data(), n);
            assert(screen == reference);
            return bytes(mask);
        };
        frame(0);
        assert(!frame(0));
        unsigned long sent = 0;
        for (int v = 1; v <= 240; ++v)
            sent += frame(v);
        for (int v = 239; v >= 0; --v)
            sent += frame(v);
        assert(sent < 480ul * 355352 / 3);
        for (int v : {missing, 99, 101, 151, 152, 109, 100, 14, missing, 4, 44, 444, 404, 400, missing, 0})
            frame(v);
        for (char gear : {'R', 'N', 'P', '-', 'D'}) {
            car.drive.gear = gear;
            frame(0);
        }
        demo = true;
        frame(55);
        colors = FaceColors(0xd62f12);
        frame(56);
        range = true;
        frame(56);
        car.battery = {14, 3000};
        frame(56);
        car.battery = {0, 0};
        frame(56);
        car.battery = {};
        frame(missing);
        demo = false;
        frame(70);
        Paint other(output.data(), n);
        other.incremental = true;
        drawDrive(other, car, jadeFace, false, range, &state, 0, colors);
        assert(!state.partial && output == expected);
        std::printf("PASS Jade level=%d, %u frames, 480 speed steps, %lu bytes, %.1f%% less panel data\n",
                    level, frames, sent, 100.0 * (1. - double(sent) / (480 * 355352)));
    }
}

void live() {
    Ui u;
    auto car = sample(0);
    car.known = true;
    Mount mount{};
    mount.swing = 3;
    mount.mirror = 1;
    u.begin(car, 75, 0, {}, mount);
    u.selectFace(jadeFace);
    u.clock.adjust(Calendar{2026, 12, 14, 11, 0}, 0);
    assert(u.brightness() == 100 && !u.fadeLight());
    Image buf(n * n), ref(n * n);
    u.render(buf.data(), n, u.pose(), true);
    assert(u.onDial() && !u.wantsImu() && !u.partialFrame());
    for (int i = 1; i <= 180; ++i) {
        car.drive.power = i;
        car.localMinute = i;
        car.battery.km = 500 - i;
        assert(!u.update(car, 16 * i));
        u.motion({16 * i, true, false, float(i), .35f, -.42f});
        assert(u.pose() == Pose{} && !u.dirty());
    }
    u.slideLight(35, LightSlide::Commit, 3000);
    u.render(buf.data(), n, u.pose(), true);
    assert(u.partialFrame() && !u.damage().empty());
    car.drive.speed = 89;
    u.update(car, 3100);
    u.render(buf.data(), n, u.pose(), true);
    u.render(ref.data(), n);
    assert(buf == ref);
    u.render(buf.data(), n, u.pose(), true);
    u.update(car, 4200);
    u.render(buf.data(), n, u.pose(), true);
    assert(u.partialFrame());
    Paint g(ref.data(), n);
    drawDrive(g, car, jadeFace);
    assert(buf == ref);
    u.sideKey(SideKey::Hud, 4300);
    u.render(buf.data(), n, u.pose(), true);
    assert(!u.partialFrame() && u.hud());
    u.touch(233, 374, 4400);
    u.render(buf.data(), n, u.pose(), true);
    assert(u.rangeMode() && u.partialFrame() && !u.damage().empty());
    car.stage = Stage::Retry;
    assert(u.update(car, 4500));
    u.render(buf.data(), n);
    assert(!u.onDial() && !u.hud() && !u.energyAt(233, 374));
    car.stage = Stage::Live;
    assert(u.update(car, 4600));
    u.render(buf.data(), n, u.pose(), true);
    assert(!u.partialFrame() && u.hud());
    u.selectFace(haloFace);
    assert(u.wantsImu() && u.mount() == mount);
    car = sample(3);
    car.known = true;
    u.begin(car, 75, 5000, {}, mount);
    u.selectFace(jadeFace);
    int now = 5000;
    auto tap = [&](int x, int y) {
        u.render(buf.data(), n);
        u.touch(x, y, ++now);
    };
    tap(233, 200);
    tap(316, 276);
    tap(157, 276);
    assert(u.screen() == Screen::Motion && !u.wantsImu());
    tap(233, 236);
    assert(u.pose().level == 900 && u.mount().swing == 3 && u.mount().level);
    tap(233, 392);
    tap(233, 392);
    tap(233, 392);
    assert(u.onDial() && u.pose().level == 900);
    u.sideKey(SideKey::Hud, ++now);
    assert(u.hud() && u.pose().level == -900);
    std::puts(
        "PASS Jade static during 180 motion samples, hidden fields, brightness, HUD, range, reconnect and manual orientation");
}
} // namespace
int main() {
    compare();
    live();
}
