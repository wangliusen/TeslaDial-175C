#include "ui.hpp"
#include "glass.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
using namespace dial;

int main(int argc, char **argv) {
    const int stride = diameter + 2;
    std::vector<uint16_t> src(stride * diameter), pixels(src);
    int64_t now = 0;
    Snapshot live;
    Ui ui;
    Glass glass;
    Pose pose;
    bool mesh = false;
    auto frame = [&](int dt) {
        now += dt;
        ui.update(live, now);
        ui.motion({});
        pose = ui.pose();
        mesh = ui.render(src.data(), stride, pose);
        Pose transform = pose;
        if (mesh)
            transform.tiltX = transform.tiltY = 0;
        glass.index(src.data(), stride);
        glass.draw(src.data(), pixels.data(), stride, transform);
    };
    auto save = [&](std::string name) {
        if (argc < 2)
            return;
        std::ofstream out(std::string(argv[1]) + "/" + name + ".ppm", std::ios::binary);
        out << "P6\n466 466\n255\n";
        for (int y = 0; y < diameter; ++y)
            for (int x = 0; x < diameter; ++x) {
                auto c = pixels[y * stride + x];
                out.put((c >> 11) * 255 / 31);
                out.put(((c >> 5) & 63) * 255 / 63);
                out.put((c & 31) * 255 / 31);
            }
    };
    auto tap = [&](int x, int y) {
        auto pt = glass.project(x, y);
        auto hit = glass.touch(pt.x, pt.y);
        auto request = ui.touch(hit.x, hit.y, now);
        assert(request.op == Op::None);
        frame(0);
    };
    assert(shelf().size() == 6 && shelf().lookup("factory.speed") == 5 && shelf().lookup("studio.retro") == 4 &&
           shelf().lookup("studio.matrix") == 3 && shelf().lookup("factory.summer") == 2 &&
           shelf().lookup("studio.halo") == 0 && shelf().lookup("studio.jade") == 1);
    ui.begin(live, 55, now);
    frame(0);
    assert(ui.screen() == Screen::Welcome);
    tap(233, 392);
    assert(ui.demo() && mesh && !ui.wantsAudio());
    for (int which = 0; which < 2; which++) {
        std::string tag = which == 0 ? "halo" : "jade";
        assert(!pose.tilted() && ui.face() == which);
        const auto start = pixels;
        save(tag + "-start");
        for (int t = 50; t <= 20000; t += 50) {
            frame(50);
            assert(mesh == (which == 0) && ui.demo() && !ui.wantsAudio());
            if (which == jadeFace)
                assert(pose == Pose{} && !ui.wantsImu());
            if (t == 2500) {
                assert((which == jadeFace || pose.tiltY < -125) && pixels != start);
                save(tag + "-accelerate");
            }
            if (t == 6000) {
                assert(which == jadeFace || pose.tiltX < -150);
                save(tag + "-left");
            }
            if (t == 10000) {
                assert(which == jadeFace || pose.tiltX > 150);
                save(tag + "-right");
            }
            if (t == 15500) {
                assert(which == jadeFace || pose.tiltY > 125);
                save(tag + "-brake");
            }
        }
        assert(!pose.tilted() && pixels == start);
        if (!which) {
            assert(ui.energyAt(233, 411) && !ui.rangeMode());
            tap(233, 411);
            assert(ui.rangeMode() && pixels != start);
            tap(233, 411);
            assert(!ui.rangeMode() && pixels == start);
            tap(233, 113);
            assert(!pose.tilted() && !ui.rangeMode());
            auto manual = pixels;
            frame(555);
            assert(pixels == manual);
            tap(233, 225);
            assert(ui.screen() == Screen::Menu);
            tap(233, 84);
            assert(ui.screen() == Screen::Home && mesh && pixels == start);
            tap(233, 225);
            tap(316, 323);
            tap(320, 299);
            tap(394, 173);
            save("jade-menu");
            tap(316, 257);
            assert(ui.face() == 1 && ui.demo() && !mesh);
        }
    }
    assert(ui.energyAt(233, 374) && !ui.rangeMode());
    tap(233, 374);
    assert(ui.rangeMode());
    tap(233, 224);
    tap(316, 203);
    tap(383, 250);
    assert(ui.brightness() == 100);
    tap(233, 394);
    tap(150, 323);
    assert(!ui.demo() && ui.screen() == Screen::Welcome && ui.brightness() == 55);
    assert(ui.face() == haloFace && !ui.rangeMode() && ui.mount() == Mount{});
    for (int trigger = 0; trigger < 4; ++trigger) {
        live = sample(3);
        live.known = true;
        ui.begin(live, 75, now);
        frame(0);
        tap(233, 220);
        if (trigger == 0) {
            tap(316, 323);
            tap(233, 344);
        } else {
            save("demo-entry");
            tap(233, 158);
        }
        assert(ui.demo() && mesh);
        frame(1500);
        if (trigger == 0) {
            live.drive.gear = 'D';
            live.drive.speed = 1;
        }
        if (trigger == 1)
            live.stage = Stage::Retry;
        if (trigger == 2)
            live.drive.speed = missing;
        if (trigger == 3)
            live.drive.gear = 'R';
        frame(60);
        assert(!ui.demo() && ui.screen() == Screen::Home && !pose.tilted());
    }
    for (int i = 0; i < 6; ++i) {
        live = sample(3);
        live.known = true;
        if (i < 3)
            live.drive.gear = "DRN"[i];
        if (i == 3)
            live.drive.speed = missing;
        if (i == 4)
            live.drive.gear = '-';
        if (i == 5)
            live.drive.speed = 2;
        ui.begin(live, 75, now);
        frame(0);
        ui.touch(233, 233, now, true);
        assert(ui.face() == 1 && ui.screen() == Screen::Home);
        ui.touch(233, 233, now, -1);
        assert(ui.face() == 0);
        tap(233, 233);
        tap(233, 158);
        assert(!ui.demo());
    }
    for (auto start : {Stage::Retry, Stage::Scanning, Stage::Gatt, Stage::Verifying, Stage::NotFound,
                       Stage::Transport, Stage::NoData, Stage::Stopped, Stage::Sleeping}) {
        live = {};
        live.known = live.hasKey = true;
        live.stage = start;
        ui = Ui{};
        ui.begin(live, 55, now);
        ui.selectFace(summerFace);
        frame(0);
        if (start == Stage::Sleeping) {
            assert(ui.showingClock());
            tap(233, 233);
            tap(233, 158);
        } else {
            tap(233, 350);
        }
        assert(ui.demo() && !ui.showingClock() && !ui.wantsPhone());
        ui.touch(233, 233, now, 1);
        assert(ui.face() == matrixFace);
        for (auto stage : {Stage::Scanning, Stage::Gatt, Stage::Verifying, Stage::Retry}) {
            live.stage = stage;
            frame(80000);
            assert(ui.demo() && !ui.asleep() && !ui.showingClock());
        }
        tap(233, 233);
        tap(150, 298);
        assert(!ui.demo() && ui.face() == summerFace && ui.screen() == Screen::Home);
        assert(ui.showingClock() == (start == Stage::Sleeping));
        tap(233, 233);
        tap(233, 158);
        assert(ui.demo());
        ui.touch(233, 233, now, -1);
        frame(0);
        tap(233, 233);
        assert(ui.screen() == Screen::Menu);
        live = sample(start == Stage::Scanning ? 0 : 3);
        live.known = live.hasKey = true;
        frame(16);
        assert(!ui.demo() && !ui.showingClock() && ui.screen() == Screen::Home && ui.face() == summerFace &&
               ui.brightness() == 55);
    }
    live = {};
    live.stage = Stage::NotFound;
    ui.begin(live, 75, now);
    frame(0);
    tap(233, 334);
    assert(ui.demo());
    tap(233, 233);
    tap(150, 298);
    assert(!ui.demo() && ui.screen() == Screen::Trouble);
    std::puts(
        "PASS offline demo, repeated scans, sleep restoration, unavailable vehicle, live P and D reconnect");
    {
        Ui dial;
        auto driving = sample(0);
        driving.known = true;
        driving.drive.gear = 'D';
        driving.drive.speed = 38;
        dial.begin(driving, 55, now);
        dial.clock.adjust(Calendar{2026, 12, 13, 7, 59}, now);
        assert(dial.brightness() == 60);
        auto slide = [&](int dy, LightSlide phase) { return dial.slideLight(dy, phase, now); };
        assert(slide(100, LightSlide::Preview).op == Op::None && dial.brightness() == 80);
        assert(slide(140, LightSlide::Preview).op == Op::None && dial.brightness() == 90);
        assert(slide(0, LightSlide::Cancel).op == Op::None && dial.brightness() == 60);
        assert(slide(-350, LightSlide::Commit).op == Op::None && dial.brightness() == 10);
        assert(dial.plan == BrightnessPlan{} && !dial.fadeLight());
        dial.update(driving, now + 60000);
        assert(dial.brightness() == 100 && dial.fadeLight());
        dial.plan.automatic = 0;
        assert(slide(-60, LightSlide::Preview).op == Op::None && dial.brightness() == 45);
        auto save = slide(-60, LightSlide::Commit);
        assert(save.op == Op::Light && save.light == 45 && dial.brightness() == 45);
        assert(slide(350, LightSlide::Commit).light == 100 && dial.brightness() == 100);
        assert(slide(100, LightSlide::Commit).op == Op::None);
        assert(dial.screen() == Screen::Home);
        std::puts("PASS live brightness swipe, manual save on lift, clamp, cancellation and next schedule");
    }
    BrightnessPlan defaults;
    assert(defaults.valid() && defaults.target(-1, 55) == 55);
    for (int t = 0; t < 1440; ++t) {
        int expected = t < 360 || t >= 1200 ? 20 : t < 480 ? 60 : t < 1080 ? 100 : 50;
        assert(defaults.target(1440LL * 2211 + t, 75) == expected);
    }
    for (int i = 0; i < 4; ++i) {
        auto plan = defaults;
        for (int delta : {-1, 1})
            for (int n = 0; n < 100; ++n) {
                plan.step(i, false, delta);
                plan.step(i, true, delta);
                assert(plan.valid());
            }
        plan.percent[i] = 255;
        assert(!plan.valid());
    }
    Backlight ramp;
    assert(ramp.tick(100, true, 0) == 100 && ramp.tick(20, true, 300) == 100);
    assert(ramp.tick(20, true, 900) == 60 && ramp.tick(20, true, 1500) == 20);
    assert(ramp.tick(60, true, 2000) == 20 && ramp.tick(60, true, 2600) == 40);
    assert(ramp.tick(15, false, 2601) == 15 && ramp.tick(0, false, 2602) == 0);
    live = sample(3);
    live.known = true;
    ui = Ui{};
    ui.begin(live, 55, now);
    frame(0);
    assert(ui.brightness() == 55);
    ui.clock.adjust(Calendar{2026, 12, 13, 7, 59}, now);
    frame(0);
    assert(ui.brightness() == 60);
    frame(60000);
    assert(ui.brightness() == 100);
    tap(233, 233);
    tap(150, 228);
    assert(ui.screen() == Screen::Light);
    tap(150, 166);
    assert(!ui.plan.automatic && ui.brightness() == 55);
    tap(316, 166);
    assert(ui.screen() == Screen::Schedule);
    tap(210, 180);
    tap(262, 180);
    tap(173, 384);
    assert(ui.screen() == Screen::Light && !ui.plan.automatic && ui.plan.start[1] == 32);
    tap(316, 166);
    tap(210, 180);
    tap(262, 180);
    tap(293, 384);
    assert(ui.plan.automatic && ui.plan.start[1] == 33 && ui.plan.percent[1] == 95 && ui.brightness() == 60);
    frame(15 * 60000);
    assert(ui.brightness() == 95);
    tap(233, 392);
    tap(233, 158);
    assert(ui.demo());
    assert(ui.slideLight(-100, LightSlide::Commit, now).op == Op::None && ui.brightness() == 75);
    tap(233, 233);
    tap(233, 174);
    tap(308, 250);
    assert(ui.brightness() == 75 && !ui.plan.automatic);
    tap(233, 392);
    tap(150, 298);
    assert(!ui.demo() && ui.plan.automatic && ui.brightness() == 95);
    std::puts(
        "PASS automatic brightness, all 1440 minutes, clock fallback, 1.2s fade, band editor, cancel, restore");
    for (int n = 0; n < 29220; ++n)
        assert(Calendar::fromMinutes(1440LL * n + 1297).localMinutes() == 1440LL * n + 1297);
    Calendar leap{2024, 2, 29, 23, 59};
    leap.step(0, 1);
    assert(leap.day == 28 && leap.year == 2025);
    live = sample(3);
    live.known = true;
    live.stage = Stage::Retry;
    ui = Ui{};
    ui.begin(live, 75, now);
    frame(301000);
    assert(!ui.asleep() && !ui.showingClock());
    live.stage = Stage::Standby;
    frame(0);
    assert(ui.showingClock() && !ui.asleep() && ui.clock.minutes(now) == -1);
    save("standby-empty");
    live.vehicleUtc = 1577894399;
    frame(0);
    assert(ui.clock.minutes(now) == 1439);
    frame(1000);
    assert(ui.clock.minutes(now) == 1440);
    for (auto stage : {Stage::Scanning, Stage::Gatt, Stage::Verifying, Stage::Retry, Stage::Sleeping}) {
        live.stage = stage;
        frame(59000);
        assert(ui.showingClock() && !ui.asleep());
    }
    frame(4000);
    assert(ui.asleep() && !ui.brightness());
    for (auto stage : {Stage::Standby, Stage::Sleeping, Stage::Verifying, Stage::Standby}) {
        live.stage = stage;
        frame(100);
        assert(ui.asleep() && !ui.brightness());
    }
    tap(233, 233);
    assert(ui.showingClock() && ui.brightness() && !ui.asleep());
    int capped = ui.brightness();
    assert(ui.slideLight(230, LightSlide::Commit, now).op == Op::None && ui.brightness() == capped);
    tap(233, 233);
    tap(316, 228);
    assert(ui.screen() == Screen::Clock && ui.clock.timeout == 5);
    tap(68, 249);
    assert(ui.clock.timeout == 1);
    tap(150, 150);
    assert(ui.screen() == Screen::Adjust);
    tap(346, 99);
    tap(346, 323);
    tap(293, 381);
    assert(ui.screen() == Screen::Clock && ui.clock.manual &&
           Calendar::fromMinutes(ui.clock.minutes(now)).year == 2021);
    tap(233, 322);
    assert(!ui.clock.manual && ui.clock.minutes(now) == 1444 && ui.clock.timeout == 1);
    tap(316, 150);
    assert(ui.showingClock());
    tap(233, 233);
    assert(ui.screen() == Screen::Clock);
    frame(60001);
    assert(ui.asleep() && ui.screen() == Screen::Home);
    live.stage = Stage::Live;
    frame(0);
    assert(!ui.asleep() && !ui.showingClock() && ui.brightness() == 20 && ui.screen() == Screen::Home);
    std::puts(
        "PASS calendar 2020-2099, midnight, standby across retries, manual and automatic time, touch and live wake");
    std::puts("PASS direct demo menu, driving and telemetry loss interlocks");
    std::puts(
        "PASS two 20s demo loops, projected touch, menu, manual scenes, restore, gear and disconnect exit");
    auto key = [&](SideKey k) {
        ui.sideKey(k, now);
        frame(100);
    };
    live = {};
    ui = Ui{};
    ui.begin(live, 75, now);
    key(SideKey::Next);
    assert(ui.screen() == Screen::Welcome && ui.face() == 0);
    tap(233, 392);
    key(SideKey::Next);
    assert(ui.demo() && ui.face() == 1);
    key(SideKey::Power);
    frame(5000);
    assert(ui.asleep() && !ui.wantsImu() && !ui.brightness());
    key(SideKey::Next);
    assert(ui.asleep() && ui.face() == 1);
    key(SideKey::Power);
    assert(!ui.asleep() && ui.demo() && ui.face() == 1 && ui.brightness() == 75);
    live = sample(0);
    live.known = true;
    live.drive.speed = 0;
    live.drive.gear = 'P';
    frame(100);
    assert(!ui.demo() && ui.face() == 0);
    tap(233, 233);
    key(SideKey::Next);
    assert(ui.screen() == Screen::Menu && ui.face() == 0);
    live.drive.speed = 35;
    live.drive.gear = 'D';
    frame(100);
    for (int i = 1; i <= builtins; ++i) {
        key(SideKey::Next);
        assert(ui.screen() == Screen::Home && ui.face() == i % builtins);
    }
    key(SideKey::Power);
    live.drive.speed = 42;
    frame(2100);
    assert(ui.asleep());
    tap(233, 233);
    assert(!ui.asleep() && ui.face() == 0 && ui.screen() == Screen::Home);
    live.stage = Stage::Standby;
    frame(301000);
    frame(301000);
    assert(ui.asleep());
    key(SideKey::Power);
    assert(!ui.asleep() && ui.showingClock());
    key(SideKey::Next);
    assert(ui.face() == 0 && ui.showingClock());
    key(SideKey::Power);
    live.stage = Stage::Scanning;
    frame(1000);
    assert(ui.asleep());
    live.stage = Stage::Live;
    frame(100);
    assert(!ui.asleep() && !ui.showingClock());
    puts("PASS side buttons: demo, menu, drive, screen off, touch wake, standby timeout and unlock");
}
