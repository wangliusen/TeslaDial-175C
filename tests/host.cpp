#include "ui.hpp"
#include "faces.hpp"
#include "drive_stream.hpp"
#include "link_timing.hpp"
#include "parking_guard.hpp"
#include "fields.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>
using namespace dial;
using namespace std;
static void dataTests() {
    assert(validVIN("5YJS0000000000000"));
    for (char c : std::string("IOQioql ?")) {
        string v = "5YJS0000000000000";
        v[1] = c;
        assert(!validVIN(v.c_str()));
    }
    assert(!validVIN("123456789"));
    CarServer_DriveState raw{};
    assert(speedAndGear(raw).speed == missing && speedAndGear(raw).gear == '-');
    raw.which_optional_speed = CarServer_DriveState_speed_tag;
    raw.optional_speed.speed = 55;
    assert(speedAndGear(raw).speed == 89);
    raw.which_optional_speed_float = CarServer_DriveState_speed_float_tag;
    raw.optional_speed_float.speed_float = 54.65f;
    raw.has_shift_state = true;
    raw.shift_state.which_type = CarServer_ShiftState_R_tag;
    assert(speedAndGear(raw).speed == 88 && speedAndGear(raw).gear == 'R');
    raw.optional_speed_float.speed_float = NAN;
    assert(speedAndGear(raw).speed == 89);
    raw.optional_speed_float.speed_float = 0;
    assert(speedAndGear(raw).speed == 0);
    raw.which_optional_power = CarServer_DriveState_power_tag;
    raw.optional_power.power = -88;
    assert(speedAndGear(raw).power == missing);
    CarServer_ChargeState charge{};
    assert(batteryAndRange(charge) == Energy{});
    charge.which_optional_battery_level = CarServer_ChargeState_battery_level_tag;
    charge.which_optional_battery_range = CarServer_ChargeState_battery_range_tag;
    charge.which_optional_charger_power = CarServer_ChargeState_charger_power_tag;
    charge.optional_charger_power.charger_power = 39;
    charge.optional_battery_level.battery_level = 72;
    charge.optional_battery_range.battery_range = 221.25f;
    assert((batteryAndRange(charge) == Energy{72, 356}));
    charge.which_optional_usable_battery_level = CarServer_ChargeState_usable_battery_level_tag;
    charge.optional_usable_battery_level.usable_battery_level = 67;
    assert(batteryAndRange(charge).soc == 72);
    charge.which_optional_battery_level = 0;
    assert(batteryAndRange(charge).soc == 67);
    charge.which_optional_battery_level = CarServer_ChargeState_battery_level_tag;
    charge.optional_battery_level.battery_level = 0;
    charge.optional_battery_range.battery_range = 0;
    assert((batteryAndRange(charge) == Energy{0, 0}));
    charge.optional_battery_level.battery_level = 101;
    assert(batteryAndRange(charge).soc == 67);
    charge.optional_usable_battery_level.usable_battery_level = -1;
    charge.optional_battery_range.battery_range = NAN;
    assert(batteryAndRange(charge) == Energy{});
    charge.which_optional_est_battery_range = CarServer_ChargeState_est_battery_range_tag;
    charge.optional_est_battery_range.est_battery_range = 150;
    assert(batteryAndRange(charge).km == 241);
    charge.optional_battery_range.battery_range = 0;
    assert(batteryAndRange(charge).km == 0);
    charge.which_optional_battery_range = 0;
    charge.optional_est_battery_range.est_battery_range = -1;
    assert(batteryAndRange(charge).km == missing);
}
static void pace() {
    BatteryStream battery;
    DriveStream feed;
    assert(!battery.include(0, false) && battery.visible(0) == Energy{});
    assert(battery.include(100, true) && !battery.include(200, true));
    assert(battery.accept({72, 356}, 130));
    assert(!battery.include(15099, true) && !battery.include(15100, false));
    assert(battery.include(15200, true) && !battery.include(15300, true));
    assert(!battery.accept({}, 17000) && battery.visible(60129).km == 356);
    assert(battery.visible(60130) == Energy{});
    assert(battery.accept({0, missing}, 60140));
    assert(battery.visible(60140).soc == 0 && battery.visible(60140).km == missing);
    battery = {};
    assert(battery.visible(60200) == Energy{});
    std::cout << "PASS battery merge, range conversion, partial, zero, invalid and stale readings\n";
    assert(battery.include(0, true));
    assert(battery.accept({missing, 320}, 75));
    assert(!battery.recover(1999, 1999) && !battery.recover(2500, 1920));
    assert(battery.recover(2510, 2509) && !battery.recover(2800, 2799));
    assert(battery.accept({73, missing}, 2600));
    assert((battery.visible(2600) == Energy{73, 320}));
    assert(battery.include(15000, true));
    assert(battery.accept({missing, 315}, 15015));
    assert((battery.visible(15015) == Energy{73, 315}));
    assert(battery.accept({0, missing}, 15100));
    assert(!battery.recover(17100, 17100));
    assert(!battery.accept({88, missing}, 15030));
    assert((battery.visible(75015) == Energy{0, missing}));
    assert(battery.visible(75100) == Energy{});
    assert(battery.include(81000, true));
    assert(!battery.recover(96000, 96000));
    assert(!battery.include(97000, false));
    battery = {};
    assert(battery.include(50, true));
    assert(battery.recover(2100, 2095)); // Neither field arrived.
    assert(battery.accept({72, 348}, 2210));
    assert(!battery.recover(2300, 2295));
    assert(battery.include(15050, true));
    assert(battery.accept({71, missing}, 15110));
    assert((battery.visible(15110) == Energy{71, 348}));
    assert(battery.recover(17100, 17055)); // SOC alone must not cancel recovery.
    assert(battery.accept({missing, 340}, 17160));
    assert((battery.visible(17160) == Energy{71, 340}));
    assert(battery.include(30050, true));
    assert(battery.accept({70, 335}, 30110));
    assert(!battery.recover(32100, 32055));
    battery = {};
    assert(battery.include(0, true));
    assert(!battery.recover(2020, 2020, 2000)); // Speed is still changing.
    assert(!battery.recover(2349, 2349, 2000));
    assert(battery.recover(2350, 2350, 2000));
    assert(!battery.recover(2500, 2500, 2000));
    assert(battery.include(15100, true));
    assert(!battery.recover(19099, 19099, 19099));
    assert(!battery.recover(19100, 18500, 18500)); // Still need a fresh reply.
    assert(battery.recover(19110, 19110, 19110));  // Do not starve the battery.
    std::cout << "PASS range-only and both missing, cached fields do not cancel retries, preferred range and estimate\n";
    std::cout << "PASS SOC recovery, independent expiry, usable SOC, zero, stale and limited charge retry\n";
    Drive d{};
    d.gear = 'D';
    d.speed = 32;
    for (int ms = 0; ms < 2000; ms += 100) {
        assert(feed.due(ms, false) && !feed.due(ms, true));
        feed.begin(ms);
        assert(!feed.due(ms + 49, false));
        assert(feed.due(ms + 99, false) == (ms != 0));
        assert(feed.accept(d, 10000 + ms, ms + 45));
        assert(feed.changed == ms + 45);
        assert(!feed.due(ms + 49, false) && feed.due(ms + 50, false) && !feed.due(ms + 50, true));
        assert(feed.visible(ms + 45).speed == d.speed);
        d.speed++;
    }
    assert(!feed.accept(d, 11100, 2000));
    assert(!feed.accept(Drive{}, 12500, 2001));
    assert(feed.visible(3444).speed == 51 && feed.visible(3445).speed == missing);
    // Never accumulate missed polls. If the response comes back slowly,
    // the next slot starts at actual dispatch time.
    assert(!feed.due(3700, true));
    feed.begin(3700);
    d.gear = 'P';
    d.speed = 0;
    assert(feed.accept(d, 13500, 3770));
    assert(!feed.due(4149, false) && feed.due(4150, false));
    feed.begin(4150);
    assert(!feed.due(4599, false) && feed.due(4600, false));
    d.gear = 'D';
    assert(feed.accept(d, 13550, 4190));
    assert(!feed.due(4199, false) && feed.due(4200, false));
    feed.begin(4200);
    assert(!feed.due(4440, true) && feed.accept(d, 13550, 4440));
    assert(feed.changed == 4190 && feed.due(4440, false));
    feed.begin(4440);
    assert(!feed.due(4489, false) && feed.due(4490, false));
    assert(feed.interval(5940) == 100); // Expired samples cannot authorize the faster cadence.
    for (char gear : std::string("RN")) {
        d.gear = gear;
        assert(feed.accept(d, 13600, 5950) && feed.interval(5950) == 50);
    }
    LinkTuning tuning;
    assert(tuning.take(false, 0, 244) == LinkTuning::Normal);
    assert(tuning.take(true, 500, 244) == LinkTuning::None);
    assert(tuning.take(true, 1200, 244) == LinkTuning::Fast);
    assert(tuning.take(true, 2400, 244) == LinkTuning::Extend);
    for (int i = 2500; i < 10000; i += 50)
        assert(tuning.take(true, i, 244) == LinkTuning::None);
    assert(tuning.take(false, 10000, 244) == LinkTuning::Normal);
    assert(tuning.take(true, 11300, 244) == LinkTuning::Fast);
    assert(tuning.take(true, 13000, 244) == LinkTuning::None);
    tuning = {};
    assert(tuning.take(true, 0, 20) == LinkTuning::Fast);
    assert(tuning.take(true, 2400, 20) == LinkTuning::None);
    DisplayStats stats;
    stats.add({}, 10);
    stats.add({100, 200}, 190);
    stats.add({100, 90}, 190);
    stats.add({100, 230, 1850}, 250);
    stats.add({250, 380, 2600}, 401);
    assert(stats.renderSum == 4450 && stats.renderMax == 2600);
    assert(stats.count == 2 && stats.within == 1 && stats.totalSum == 301 && stats.totalMax == 151 &&
           stats.localSum == 41 && stats.localMax == 21);
    for (int replyMs : {25, 45, 50, 80, 150, 234, 500}) {
        DriveStream stream;
        d.gear = 'D';
        int64_t expected = 0, replyAt = -1;
        for (int64_t tick = 0; tick < 5000; ++tick) {
            if (replyAt == tick) {
                assert(stream.accept(d, tick, tick));
                replyAt = -1;
            }
            assert(stream.due(tick, replyAt >= 0) == (tick == expected));
            if (tick != expected)
                continue;
            assert(replyAt < 0);
            stream.begin(tick);
            replyAt = tick + replyMs;
            expected += std::max(50, replyMs);
        }
    }
    std::cout << "PASS synthetic 25-500 ms reply schedules, no overlapping reads or catch-up bursts\n";
    std::cout << "PASS 50 ms live / 450 ms P, busy gate, BLE profiles, delayed battery recovery, DMA timing\n";
    std::cout << "PASS drive cadence, one request, stale and out-of-order samples, P to D\n";
}
static void parking() {
    using Mode = ParkingGuard::Mode;
    ParkingGuard g;
    VCSEC_VehicleStatus status{};
    assert(!g.allowed() && g.due(0));
    auto poll = [&](int64_t now, bool success = true) {
        assert(g.due(now));
        g.begin();
        assert(!g.allowed() && !g.due(now + 20000));
        g.observe(status, now);
        g.finish(success, now);
    };
    poll(0); // No awake status. A protobuf default must not grant access.
    assert(!g.allowed() && !g.due(2999));
    status.vehicleSleepStatus = VCSEC_VehicleSleepStatus_E_VEHICLE_SLEEP_STATUS_AWAKE;
    status.vehicleLockState = VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_LOCKED;
    poll(3000);
    assert(g.mode == Mode::Locked && !g.allowed() && !g.due(12999));
    // An awake vehicle with a nearby phone must stay quiet while locked.
    status.userPresence = VCSEC_UserPresence_E_VEHICLE_USER_PRESENCE_PRESENT;
    for (int i = 1; i <= 360; ++i) {
        poll(3000 + 10000 * i);
        assert(!g.allowed() && g.quiet());
    }
    status.vehicleSleepStatus = VCSEC_VehicleSleepStatus_E_VEHICLE_SLEEP_STATUS_ASLEEP;
    poll(3613000);
    assert(g.mode == Mode::Asleep && !g.allowed());
    status.vehicleLockState = VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_UNLOCKED;
    poll(3623000);
    assert(g.mode == Mode::Asleep && !g.allowed());
    status.vehicleSleepStatus = VCSEC_VehicleSleepStatus_E_VEHICLE_SLEEP_STATUS_AWAKE;
    g.observe(status, 3623050);
    assert(!g.allowed() && g.due(3623050));
    poll(3623050, false);
    assert(!g.allowed() && g.quiet());
    status.vehicleLockState = VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_SELECTIVE_UNLOCKED;
    poll(3633050);
    assert(g.allowed() && !g.due(3637049));
    status.vehicleLockState = VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_INTERNAL_LOCKED;
    poll(3637050);
    assert(g.allowed());
    Drive d{};
    for (char gear : {'D', 'N', 'R'}) {
        d.gear = gear;
        d.speed = 0;
        g.drive(d);
        g.observe(status, 3647050);
        assert(g.allowed() && !g.due(3647050));
    }
    d.gear = 'P';
    g.drive(d);
    status.userPresence = VCSEC_UserPresence_E_VEHICLE_USER_PRESENCE_NOT_PRESENT;
    poll(3647050);
    assert(g.quiet() && !g.allowed());
    g = {};
    assert(!g.allowed() && g.due(0));
    status.vehicleLockState = VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_UNLOCKED;
    poll(0);
    assert(g.allowed());
    status.vehicleLockState = VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_LOCKED;
    g.observe(status, 250);
    assert(!g.allowed() && g.quiet());
    std::cout << "PASS lock at boot and while parked, one hour idle, sleep, failed checks, unlock, D/R/N, reconnect\n";
}
int main(int argc, char **argv) {
    parking();
    pace();
    dataTests();
    Ui ui;
    Snapshot s;
    int64_t now = 110;
    constexpr int side = diameter;
    vector<uint16_t> pixels(side * side);
    auto render = [&](string name = "") {
        ui.update(s, now);
        ui.render(pixels.data(), side);
        if (argc > 1 && name != "") {
            ofstream out(string(argv[1]) + "/" + name + ".ppm", ios::binary);
            out << "P6\n466 466\n255\n";
            for (int y = 0; y < side; y++)
                for (int x = 0; x < side; x++) {
                    auto c = pixels[y * side + x];
                    int u = x * 2 - 465, v = y * 2 - 465;
                    if (u * u + v * v > 466 * 466) {
                        out.put(22);
                        out.put(28);
                        out.put(33);
                    } else {
                        out.put((c >> 11) * 255 / 31);
                        out.put(((c >> 5) & 63) * 255 / 63);
                        out.put((c & 31) * 255 / 31);
                    }
                }
            assert(out.good());
        }
    };
    auto tap = [&](int x, int y) {
        now += 140;
        auto r = ui.touch(x, y, now);
        render();
        return r;
    };
    ui.begin(s, 75, now);
    render("welcome");
    tap(233, 392);
    assert(ui.demo());
    render("demo");
    assert(ui.energyAt(233, 381) && !ui.rangeMode());
    assert(tap(233, 381).op == Op::None && ui.rangeMode() && ui.demo());
    assert(tap(233, 381).op == Op::None && !ui.rangeMode());
    for (const char *name : {"demo-r", "demo-n", "demo-p"}) {
        tap(233, 113);
        render(name);
    }
    tap(233, 220);
    assert(ui.screen() == Screen::Menu);
    tap(316, 298);
    render("settings");
    tap(233, 392);
    tap(233, 183);
    render("brightness");
    assert(tap(308, 250).light == 75);
    tap(233, 394);
    tap(150, 323);
    assert(!ui.demo());
    tap(233, 321);
    assert(ui.screen() == Screen::Vin);
    tap(310, 387);
    assert(ui.screen() == Screen::Vin);
    tap(98, 198);
    tap(216, 387);
    assert(ui.vin().empty());
    string vin = "5YJS0000000000000";
    for (char c : vin)
        for (int i = 0; i < 3; i++) {
            auto p = strchr(keys[i], c);
            if (!p)
                continue;
            int pos = p - keys[i];
            tap(125 + i * 108, 137);
            tap(98 + pos % 4 * 90, 198 + pos / 4 * 62);
        }
    assert(ui.vin() == vin);
    render("vin");
    tap(314, 387);
    render("check");
    auto req = tap(233, 321);
    assert(req.op == Op::Pair && req.vin == vin);
    std::strcpy(s.vin, req.vin);
    s.stage = Stage::Scanning;
    s.seconds = 12;
    render("scan");
    s.hasKey = true;
    s.stage = Stage::Card;
    s.seconds = 25;
    render("card");
    s.stage = Stage::NoKey;
    render("reject");
    assert(tap(233, 299).op == Op::Retry);
    s.stage = Stage::Verifying;
    s.seconds = 20;
    render("verify");
    s.stage = Stage::Live;
    s.known = true;
    render("success");
    now += 2500;
    s.drive.gear = 'D';
    s.drive.speed = 128;
    s.drive.power = 33;
    s.battery = {100, 512, missing, missing, 90, false};
    render("drive");
    for (int face : {haloFace, jadeFace}) {
        ui.selectFace(face);
        s.battery = {72, 356};
        render(face == haloFace ? "halo-drive" : "jade-drive");
        auto original = pixels;
        assert(!ui.rangeMode() && ui.energyAt(233, 381) && !ui.energyAt(233, 238));
        s.battery = {72, 356, 62, 15, 100, true};
        s.tires = {230, 200, 200, 280};
        s.cabin.inside = 650;
        s.doors.open = 63;
        s.flags.hard = 15;
        s.drive.power = -100;
        s.localMinute = 455;
        s.slowing = true;
        render();
        assert(pixels == original && !ui.wantsAudio());
        assert(tap(233, 381).op == Op::None && ui.rangeMode() && ui.screen() == Screen::Home);
        assert(pixels != original);
        assert(tap(233, 381).op == Op::None && !ui.rangeMode() && pixels == original);
        s.battery = {0, 0};
        render();
        assert(pixels != original);
        s.battery = {72, 356};
        s.drive.gear = 'R';
        s.drive.speed = 4;
        render(face == haloFace ? "halo-r" : "jade-r");
        assert(pixels != original);
        s.drive.gear = 'D';
        s.drive.speed = 88;
        render(face == haloFace ? "halo-88" : "jade-88");
        assert(pixels != original);
        auto percent = pixels;
        assert(tap(233, 385).op == Op::None && ui.rangeMode() && pixels != percent);
        render(face == haloFace ? "halo-range" : "jade-range");
        const auto kilometers = pixels;
        s.battery.km = 402;
        render();
        assert(pixels != kilometers && ui.rangeMode());
        assert(tap(233, 385).op == Op::None && !ui.rangeMode() && pixels == percent);
        s.drive.speed = 128;
        s.battery = {};
        s.cabin = {};
        s.tires = {};
        s.doors = {};
        s.flags = {};
        s.slowing = false;
        s.drive.power = missing;
    }
    ui.selectFace(haloFace);
    tap(233, 250);
    assert(ui.screen() == Screen::Home);
    s.drive = {};
    s.battery = {};
    s.stage = Stage::Retry;
    render("offline");
    assert(!ui.energyAt(233, 381));
    s.stage = Stage::Live;
    s.drive.gear = 'P';
    s.drive.speed = 0;
    render();
    assert(tap(233, 381).op == Op::None && ui.rangeMode() && ui.screen() == Screen::Home);
    assert(tap(233, 381).op == Op::None && !ui.rangeMode());
    now += 91000;
    render();
    assert(ui.brightness() == 10);
    tap(233, 250);
    assert(ui.brightness() == 75 && ui.screen() == Screen::Home);
    tap(233, 250);
    render("menu");
    assert(!ui.energyAt(233, 381));
    tap(316, 298);
    assert(ui.screen() == Screen::Settings);
    tap(233, 392);
    assert(ui.screen() == Screen::Menu);
    tap(150, 323);
    render("link");
    tap(233, 336);
    render("forget");
    tap(233, 392);
    assert(ui.screen() == Screen::Link);
    tap(233, 336);
    assert(tap(233, 322).op == Op::Forget);
    s = Snapshot{};
    render();
    assert(ui.screen() == Screen::Welcome);
    for (auto stage : {Stage::Radio, Stage::Storage, Stage::NotFound, Stage::NoData, Stage::Denied,
                       Stage::Transport, Stage::Sleeping, Stage::Stopped}) {
        s.stage = stage;
        ui.begin(s, 55, now);
        render();
        assert(ui.screen() == Screen::Trouble);
    }
    cout
        << "PASS  speed, gear, local percent/range toggles, VIN, pairing, recovery, menus, movement, dimming, unbind\n";
}
