#include "pointer.hpp"
#include "side_keys.hpp"
#include <cassert>
#include <cstdio>
using namespace dial;

int main() {
    BootButton boot;
    assert(!boot.sample(true, 0) && !boot.sample(false, 110) && !boot.sample(false, 150));
    assert(!boot.sample(true, 200) && !boot.sample(false, 208) && !boot.sample(false, 240));
    assert(!boot.sample(true, 300) && !boot.sample(true, 330) && !boot.sample(true, 2000));
    assert(!boot.sample(false, 2010) && !boot.sample(true, 2020) && !boot.sample(false, 2028));
    assert(boot.sample(false, 2060) && !boot.sample(false, 2090));
    struct TestBus {
        uint8_t id = 0, enabled = 0x82, flags = 0xcc;
        bool ack = true;
        bool read(uint8_t reg, uint8_t &out) {
            assert(reg == 3 || reg == 0x41 || reg == 0x49);
            out = reg == 3 ? id : reg == 0x41 ? enabled : flags;
            return true;
        }
        bool write(uint8_t reg, uint8_t value) {
            if (reg == 0x41)
                enabled = value;
            else {
                assert(reg == 0x49 && value == 8);
                if (!ack)
                    return false;
                flags &= ~value;
            }
            return true;
        }
    } pmu;
    PowerButton power;
    assert(!power.poll(pmu, 0) && !power.ready() && pmu.flags == 0xcc && pmu.enabled == 0x82);
    pmu.id = 0x4a;
    assert(!power.poll(pmu, 2000) && power.ready() && pmu.flags == 0xc4 && pmu.enabled == 0x8a);
    assert(!power.poll(pmu, 2060));
    pmu.ack = false;
    pmu.flags |= 8;
    assert(!power.poll(pmu, 2120));
    pmu.ack = true;
    assert(power.poll(pmu, 2180) && !power.poll(pmu, 2240) && pmu.flags == 0xc4);
    puts("PASS BOOT debounce and held release, AXP2101 ID, isolated short press and failed ACK");
    Pointer input;
    Tap home{{}, Screen::Home, haloFace, true}, out{};
    input.press(233, 411);
    assert(!input.release(out));
    for (int level : {0, 900, -900, 1210, 1800, -427}) {
        Pose pose{level};
        Glass glass;
        glass.set(pose);
        auto p = glass.project(233, 411);
        input.show(home, pose);
        input.press(p.x, p.y);
        input.press(p.x + 1, p.y);
        assert(input.release(out) && out.matches(home));
        assert(std::abs(out.point.x - 233) < 2 && std::abs(out.point.y - 411) < 2);
        assert(!input.release(out));
        input.press(p.x, p.y);
        input.cancel();
        assert(!input.release(out));
        input.press(p.x, p.y);
        input.press(233, 233);
        input.press(p.x, p.y);
        assert(!input.release(out));
        for (auto next : {Tap{{}, Screen::Menu, haloFace, true}, Tap{{}, Screen::Home, jadeFace, true},
                          Tap{{}, Screen::Home, haloFace, false}}) {
            input.press(p.x, p.y);
            input.show(next, pose);
            input.show(home, pose);
            assert(!input.release(out));
        }
    }
    for (int angle : {0, 900, -900, 1800, 510}) {
        Glass g;
        g.set({angle});
        auto a = g.project(128, 230), b = g.project(325, 238);
        input.show(home, {angle});
        input.press(a.x, a.y, 1000);
        assert(!input.missingReport(1020, out));
        input.press(b.x, b.y, 1030);
        assert(input.release(out) && out.swipe == -1 && !input.release(out));
        input.press(b.x, b.y, 1100);
        input.press(a.x, a.y, 1150);
        assert(input.missingReport(1210, out) && out.swipe == 1);
        auto c = g.project(233, 345), d = g.project(232, 120);
        input.press(c.x, c.y);
        assert(!input.preview(out));
        input.press(d.x, d.y);
        assert(input.preview(out) && out.slide == LightSlide::Preview && out.lift > 220);
        assert(!input.preview(out));
        assert(input.release(out) && out.slide == LightSlide::Commit && out.lift > 220 && !out.swipe);
        input.press(d.x, d.y);
        input.press(c.x, c.y);
        assert(input.release(out) && out.slide == LightSlide::Commit && out.lift < -220);
        input.press(c.x, c.y);
        input.press(d.x, d.y);
        assert(input.preview(out));
        input.cancel();
        assert(input.release(out) && out.slide == LightSlide::Cancel);
        input.show({{}, Screen::Menu, haloFace, true}, {angle});
        input.press(c.x, c.y);
        input.press(d.x, d.y);
        assert(!input.preview(out) && !input.release(out));
        input.press(a.x, a.y);
        input.press(b.x, b.y);
        assert(!input.release(out));
    }
    input.show(home, {});
    input.press(200, 200);
    input.press(200, 310);
    assert(input.preview(out));
    input.press(200, 200);
    assert(input.preview(out) && !out.lift);
    assert(input.release(out) && out.slide == LightSlide::Cancel);
    input.press(200, 200, 0);
    input.press(200, 200, 699);
    assert(!input.preview(out));
    input.press(203, 201, 700);
    assert(input.preview(out) && out.held && !out.swipe);
    input.press(203, 400, 830);
    assert(!input.preview(out) && !input.release(out));
    input.press(100, 200, 900);
    input.press(175, 200, 1700);
    assert(!input.preview(out) && input.release(out) && out.swipe == -1 && !out.held);
    input.show({{}, Screen::Colors, haloFace, true}, {});
    input.press(160, 180, 1800);
    assert(input.preview(out) && out.point.x == 160);
    input.press(300, 207, 2100);
    assert(input.preview(out) && out.point.x == 300 && !out.held);
    input.press(333, 382, 2800);
    assert(!input.preview(out) && !input.release(out));
    input.show(home, {});
    for (auto end : {Point{250, 200}, Point{320, 265}, Point{200, 239}, Point{280, 300}}) {
        input.press(200, 200);
        input.press(end.x, end.y);
        assert(!input.release(out));
    }
    std::puts("PASS bidirectional swipes, rotation, missing reports, long press, color drag, short and vertical drags");
    std::puts("PASS single taps, installation angles, transfer gating, drag, page changes and read failures");
}
