#include "glass.hpp"
#include "ui.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace dial;
namespace {
constexpr int n = diameter;
using Image = std::vector<uint16_t>;

// Reconstruct exactly the rectangles submitted to the controller. No
// framebuffer from the preceding render is available to the DMA painter.
unsigned present(const speed::Delta &change, Image &lcd, int level, bool hud) {
    uint16_t dma[panel::rows * n];
    unsigned bytes = 0;
    change.windows(level, hud, [&](const speed::Window &s) {
        assert(s.x >= 0 && s.y >= 0 && s.w > 0 && s.h > 0 && s.x + s.w <= n && s.y + s.h <= n);
        assert(!((s.x | s.y | s.w | s.h) & 1) && s.w * s.h <= panel::rows * n);
        std::fill_n(dma, s.w * s.h, 0x1234);
        s.paint(dma);
        for (int i = 0; i < s.h; ++i)
            for (int j = 0; j < s.w; ++j)
                lcd[(i + s.y) * n + s.x + j] = __builtin_bswap16(dma[i * s.w + j]);
        bytes += s.w * s.h * 2;
    });
    return bytes;
}

void compare() {
    Image flat(n * n), rotated(n * n), lcd(n * n);
    Glass glass;
    for (int level : {0, 900, -900, 1800, -1800}) {
        for (bool hud : {false, true}) {
            Snapshot live = sample(0);
            live.known = true;
            live.drive.speed = 0;
            Ui u;
            u.begin(live, 80, 0);
            u.selectFace(speedFace);
            if (hud)
                u.sideKey(SideKey::Hud, 1);
            speed::Delta change{};
            assert(!u.takeSpeedDelta(change));
            u.render(flat.data(), n);
            auto fullTransfer = [&] {
                glass.index(flat.data(), n);
                glass.draw(flat.data(), rotated.data(), n, Pose{level});
                for (int y = 0; y < n; ++y)
                    std::copy_n(rotated.data() + y * n, n, lcd.data() + panel::panelY(y, 1, hud) * n);
            };
            fullTransfer();
            int64_t now = 10;
            auto frame = [&](int v) {
                const bool numeric = v >= 0 && live.drive.speed >= 0;
                live.drive.speed = v;
                u.update(live, now += 50);
                const bool direct = u.takeSpeedDelta(change);
                assert(direct == numeric);
                if (!direct) {
                    assert(change.empty());
                    u.render(flat.data(), n);
                    fullTransfer();
                }
                assert(!u.dirty());
                const auto bytes = direct ? present(change, lcd, level, hud) : 355352u;
                Paint full(flat.data(), n);
                drawDrive(full, live, speedFace);
                const auto *expected = flat.data();
                if (level) {
                    glass.index(flat.data(), n);
                    glass.draw(flat.data(), rotated.data(), n, Pose{level});
                    expected = rotated.data();
                }
                for (int y = 0; y < n; ++y) {
                    const auto *row = expected + y * n;
                    assert(std::equal(row, row + n, lcd.data() + panel::panelY(y, 1, hud) * n));
                }
                return bytes;
            };
            assert(frame(0) == 0);
            unsigned wire = 0;
            for (int v = 1; v <= 240; ++v)
                wire += frame(v);
            for (int v = 239; v >= 0; --v)
                wire += frame(v);
            assert(wire < 27813120u); // Upright Jade, same 480 speed changes.
            for (int v :
                 {missing, 1, 11, 111, 999, 500, 101, 98, 100, 9, 8, missing, 0, 53, 72, 188, 20, 10, 99, 1, 0})
                frame(v);
            const auto mono = frame(8);
            assert(mono > 0 && mono <= 2 * 132 * 192 && frame(8) == 0);
            frame(25);
            assert(frame(26) <= 2 * 132 * 192);
            if (!level && !hud)
                std::printf("PASS test dial 480 steps, %u bytes, %.1f bytes/step\n", wire, double(wire) / 480);
        }
    }
    std::puts(
        "PASS direct LCD windows match full redraws, 5 rotation values, both HUD states, rollover and missing data");
}

void controls() {
    Ui ui;
    Image buffer(n * n);
    auto live = sample(0);
    live.known = true;
    ui.begin(live, 75, 0);
    ui.selectFace(speedFace);
    ui.render(buffer.data(), n);
    assert(!ui.wantsImu() && !ui.fadeLight() && !ui.energyAt(233, 374));
    const auto white = std::count(buffer.begin(), buffer.end(), 0xffff);
    assert(white > 16000 && white + std::count(buffer.begin(), buffer.end(), 0) < n * n);
    Image unit(n * n);
    Paint(unit.data(), n).label(233, 342, "km/h", 30, rgb(0xbcc7cf), 2);
    assert(std::count(unit.begin(), unit.end(), rgb(0xbcc7cf)) > 20);
    assert(std::equal(buffer.begin() + 312 * n, buffer.end(), unit.begin() + 312 * n));
    assert(std::count(buffer.begin(), buffer.begin() + 120 * n, 0) == 120 * n);
    for (int i = 1; i <= 120; ++i) {
        live.battery.soc = i % 100;
        live.battery.km = i;
        live.drive.power = i;
        live.drive.gear = "RND"[i % 3];
        ui.motion({i * 16, true, false, float(i), .5f, -.3f});
        assert(!ui.update(live, i * 16) && ui.pose() == Pose{});
    }
    ui.customize(2000);
    assert(ui.onDial() && !ui.editingColor());
    ui.touch(233, 374, 2010);
    assert(!ui.rangeMode());
    ui.slideLight(-60, LightSlide::Commit, 2020);
    speed::Delta delta{};
    assert(ui.takeSpeedDelta(delta) && delta.empty());
    auto copy = buffer;
    ui.render(buffer.data(), n);
    assert(copy == buffer);
    ui.sideKey(SideKey::Hud, 2100);
    assert(ui.hud() && !ui.takeSpeedDelta(delta));
    ui.render(buffer.data(), n);
    ui.invalidatePlate();
    assert(!ui.takeSpeedDelta(delta));
    live.stage = Stage::Retry;
    assert(ui.update(live, 2200) && !ui.onDial());
    ui.render(buffer.data(), n);
    live.stage = Stage::Live;
    assert(ui.update(live, 2300) && !ui.takeSpeedDelta(delta));
    ui.render(buffer.data(), n);
    assert(copy == buffer);
    ui.begin({}, 75, 2400);
    ui.render(buffer.data(), n);
    ui.touch(233, 392, 2500);
    ui.selectFace(speedFace);
    ui.render(buffer.data(), n);
    assert(ui.demo() && std::count(buffer.begin(), buffer.end(), amber) > 0);
    ui.touch(233, 76, 2600);
    assert(ui.takeSpeedDelta(delta) && !delta.empty());
    present(delta, buffer, 0, false);
    ui.render(copy.data(), n);
    assert(buffer == copy);
    ui.update(live, 2700);
    assert(!ui.demo() && !ui.takeSpeedDelta(delta));
    std::puts(
        "PASS default Noto digits and fixed km/h, no hidden redraws, IMU, badge, color editing or battery hit area, demo marked, full restore");
}
} // namespace

int main() {
    compare();
    controls();
}
