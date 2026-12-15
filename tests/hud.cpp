// Wire-level HUD proof for all built-in faces. Render through the real UI,
// pack each window exactly as the display task does and reflect it back.
#include "pointer.hpp"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
using namespace dial;

namespace {
using Pixels = std::vector<uint16_t>;
constexpr int n = panel::side;
void transfer(const Pixels &src, Pixels &dst, bool hud, const panel::Damage *damage = nullptr) {
    std::vector<uint32_t> dma(n * panel::rows / 2 + 1, 0xfaceb00c);
    const auto *bytes = reinterpret_cast<const uint8_t *>(dma.data());
    for (int y = 0; y < n; y += panel::rows) {
        int h = std::min(panel::rows, n - y), top = panel::panelY(y, h, hud);
        assert(top >= 0 && top + h <= n && !(top & 1));
        auto send = [&](int x, int end) {
            int w = panel::pack(dma.data(), src.data(), y, h, x, end, hud);
            assert(x + w == end && !(w & 1) && dma.back() == 0xfaceb00c);
            for (int i = 0; i < h; i++)
                for (int j = 0; j < w; j++) {
                    int p = 2 * (i * w + j);
                    dst[(top + i) * n + x + j] = uint16_t(bytes[p] << 8 | bytes[p + 1]);
                }
        };
        if (damage)
            damage->windows(y, send);
        else
            send(panel::crop.x[y], n - panel::crop.x[y]);
    }
}
void reflected(const Pixels &direct, const Pixels &mirror) {
    for (int y = 0; y < n; y++)
        assert(
            std::equal(direct.begin() + y * n, direct.begin() + (y + 1) * n, mirror.begin() + (n - 1 - y) * n));
}
void buttons() {
    // Sample at the display task's normal 15 ms interval, including bounce,
    // a long second press straddling the deadline, and an interrupted click.
    for (int gap : {60, 120, 225, 315, 345, 510}) {
        BootButton boot;
        std::vector<SideKey> events;
        const int second = 180 + 30 + gap;
        for (int t = 0; t <= 1700; t += 15) {
            bool down = t == 60 || (t >= 90 && t < 180) || (t >= second && t < second + 300);
            auto action = boot.click(down, t);
            if (action != SideKey::None)
                events.push_back(action);
            if (t < 530)
                assert(action != SideKey::Next);
        }
        if (gap < BootButton::doubleClickMs)
            assert(events == std::vector{SideKey::Hud});
        else
            assert((events == std::vector{SideKey::Next, SideKey::Next}));
    }
    BootButton boot;
    for (int t = 0; t < 1500; t += 15) {
        if (t == 510)
            boot = {}; // PWR or a completed page transition
        bool down = t < 90 || (t >= 240 && t < 330);
        assert(boot.click(down, t) == SideKey::None);
    }
    puts("PASS BOOT single/double discrimination, held second press, cancel and start-up debounce");
}
void contacts() {
    Pointer touch;
    Tap page{{}, Screen::Home, haloFace, false, true, true}, result{};
    for (int level : {0, 900, -900, 1800, -165, 1799}) {
        Glass map;
        Pose pose{level, 0, 0};
        map.set(pose);
        touch.show(page, pose);
        auto press = [&](int x, int y) {
            auto p = map.project(x, y);
            touch.press(p.x, n - 1 - p.y);
        };
        press(233, 411);
        assert(touch.release(result) && result.matches(page));
        assert(std::abs(result.point.y - 411) <= 1 && std::abs(result.point.x - 233) <= 1);
        press(233, 130);
        press(233, 350);
        assert(touch.preview(result) && result.lift >= 218);
        assert(touch.release(result) && result.slide == LightSlide::Commit && result.lift >= 218);
        press(320, 230);
        press(120, 230);
        assert(touch.release(result) && result.swipe == 1);
        press(233, 411);
        auto changed = page;
        changed.hud = false;
        touch.show(changed, pose);
        assert(!touch.release(result));
    }
    puts("PASS reflected energy taps, physical swipe directions and stale touch cancellation");
}
void save(const char *path, const Pixels &mirror, const Pixels &direct) {
    std::ofstream file(path, std::ios::binary);
    file << "P6\n" << 2 * n << " " << n << "\n255\n";
    for (int y = 0; y < n; y++)
        for (auto image : {&mirror, &direct})
            for (int x = 0; x < n; x++) {
                auto value = (*image)[y * n + x];
                file.put((value >> 11) * 255 / 31);
                file.put(((value >> 5) & 63) * 255 / 63);
                file.put((value & 31) * 255 / 31);
            }
    assert(file.good());
}
} // namespace
int main(int argc, char **argv) {
    buttons();
    contacts();
    Pixels src(n * n), direct(n * n), mirror(n * n);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            src[y * n + x] = uint16_t((y * 733 + x * 31 + 1) | 1);
    transfer(src, direct, false);
    transfer(src, mirror, true);
    reflected(direct, mirror);
    for (int y = 0; y < n; ++y)
        for (int x = 0; x < n; ++x)
            if ((2 * y + 1 - n) * (2 * y + 1 - n) + (2 * x + 1 - n) * (2 * x + 1 - n) <= n * n)
                assert(mirror[(n - 1 - y) * n + x] == src[y * n + x]);
    for (int step = 0; step < 6; ++step) {
        panel::Damage d{};
        for (int y = step * panel::rows; y < n; y += 6 * panel::rows) {
            d.mark(y, 0, 32);
            d.mark(y, 384, 466);
        }
        for (auto &p : src)
            p ^= 0x5a5a;
        transfer(src, direct, false, &d);
        transfer(src, mirror, true, &d);
        reflected(direct, mirror);
    }
    puts("PASS HUD DMA packing, full circle, disjoint updates and 10-row strip");
    Ui ui;
    auto car = sample(0);
    car.known = true;
    car.drive.speed = 53;
    ui.begin(car, 75, 0);
    assert(ui.onDial() && !ui.hud());
    int now = 0;
    for (int face = 0; face < builtins; ++face) {
        ui.selectFace(face);
        ui.update(car, ++now);
        assert(!ui.hud());
        std::fill(src.begin(), src.end(), 0);
        ui.render(src.data(), n, {}, true);
        std::fill(direct.begin(), direct.end(), 0);
        transfer(src, direct, false);
        ui.sideKey(SideKey::Hud, now);
        assert(ui.face() == face && ui.hud() && ui.dirty() && !ui.rangeMode());
        ui.render(src.data(), n, {}, true);
        assert(!ui.partialFrame());
        std::fill(mirror.begin(), mirror.end(), 0);
        transfer(src, mirror, true);
        reflected(direct, mirror);
        if (argc > 1 && face == summerFace)
            save(argv[1], mirror, direct);
        ui.sideKey(SideKey::Next, now);
        assert(ui.hud() && ui.face() == (face + 1) % builtins);
        ui.sideKey(SideKey::Hud, now);
        assert(!ui.hud() && ui.face() == (face + 1) % builtins);
    }
    puts("PASS all six built-ins, reflected output equals normal, no extra face change");
    ui.selectFace(haloFace);
    ui.sideKey(SideKey::Hud, ++now);
    ui.render(src.data(), n, {}, true);
    assert(ui.touch(233, 411, ++now).op == Op::None && ui.rangeMode());
    ui.sideKey(SideKey::Power, ++now);
    assert(!ui.hud() && ui.asleep());
    ui.sideKey(SideKey::Hud, ++now);
    ui.sideKey(SideKey::Power, ++now);
    assert(ui.hud() && !ui.asleep());
    car.stage = Stage::Standby;
    ui.update(car, ++now);
    assert(ui.showingClock() && !ui.hud());
    ui.sideKey(SideKey::Hud, ++now);
    car.stage = Stage::Live;
    car.drive.gear = 'P';
    car.drive.speed = 0;
    ui.update(car, ++now);
    assert(ui.hud() && ui.rangeMode());
    ui.render(src.data(), n, {}, true);
    ui.touch(233, 233, ++now);
    assert(ui.screen() == Screen::Menu && !ui.hud());
    ui.sideKey(SideKey::Hud, ++now);
    ui.begin({}, 75, ++now);
    ui.sideKey(SideKey::Hud, ++now);
    assert(!ui.hud() && !ui.onDial());
    ui.render(src.data(), n);
    ui.touch(233, 392, ++now);
    assert(ui.demo() && ui.onDial() && !ui.hud());
    ui.sideKey(SideKey::Hud, ++now);
    assert(ui.demo() && ui.hud());
    ui.update(car, ++now);
    assert(!ui.hud() && !ui.demo());
    for (int turn = 0; turn < 4; turn++) {
        Mount mount{};
        mount.quarter = turn;
        ui.begin(car, 75, ++now, {}, mount);
        ui.motion({now, true, true, 15});
        int roll = ui.pose().level;
        ui.sideKey(SideKey::Hud, now);
        assert(ui.pose().level == -roll);
        ui.motion({});
        assert(ui.pose().level == (turn == 3 ? 900 : -turn * 900));
    }
    puts("PASS live, PWR, clock, range, menu, demo isolation, flat placement and leveling");
}
