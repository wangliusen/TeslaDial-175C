#include "glass.hpp"
#include "ui.hpp"
#include "faces.hpp"
#include <cassert>
#include <cmath>
#include <fstream>
#include <iostream>
#include <vector>
using namespace dial;
using namespace std;
namespace {
constexpr float rad = 0.01745329252f;
float errorAngle(float a, float b) {
    return abs(std::remainder(a - b, 360.f));
}
// Model a display pitched back, then turned clockwise in its own plane.
// These are raw sensor-axis values, independent of the software transform.
ImuSample frame(float degrees, float dps, float pitch, float right, float forward, int64_t ms) {
    float c = cos(degrees * rad), s = sin(degrees * rad), z = sin(pitch * rad), k = cos(pitch * rad);
    float u = k + z * forward;
    return {{u * c + s * right, u * s - c * right, z - k * forward}, {0, 0, -dps}, ms};
}
void gentleMotion() {
    Mount m;
    for (int direction : {-1, 1}) {
        MotionEffect effect;
        MotionFilter filter;
        auto live = sample(0);
        live.drive.speed = 5;
        assert(allowSwing(live, {}));
        Pose p;
        for (int t = 0; t < 1800; t += 9) {
            float g = t < 500 ? .004f * ((t / 9) % 2 ? 1 : -1) : t < 950 ? .03f * direction : 0.f;
            auto r = filter.step(frame(13, 0, 19, 0, g, t), true);
            if (t % 18) continue;
            p = effect.update(m, r, allowSwing(live, {}), t);
            if (t < 500) assert(!p.tilted());
            if (t == 810) {
                cout << "5 km/h, " << .03f * direction << " g after 0.31 s: tiltY=" << p.tiltY
                     << ", matrix displacement=" << -p.tiltY / 4 << " px\n";
                assert(-p.tiltY * direction >= 32 && !p.tiltX);
            }
        }
        assert(!p.tilted());
        live.drive.speed = 0;
        assert(!allowSwing(live, {}));
        // Slow motion through the wrap point, IMU and display clocks asynchronous.
        MotionEffect slow;
        int last = 0, changed = 0;
        for (int i = 0; i <= 120; ++i) {
            int now = i * 1000 / 60, stamp = now / 9 * 9;
            float angle = direction * remainder(170.f + stamp * .01f, 360.f);
            int level = slow.update(m, {stamp, true, false, angle}, false, now).level;
            if (i > 4) {
                int step = direction * int(remainder(double(level - last), 3600.));
                assert(step >= 0 && step <= 3);
                changed += step > 0;
                assert(errorAngle(level * .1f, direction * (170.f + now * .01f)) < .35f);
            }
            last = level;
        }
        assert(changed >= 112);
        MotionEffect still;
        for (int i = 0; i < 180; ++i) {
            int t = i * 17;
            auto pose = still.update(m, {t, true, true, .04f * (i % 3 - 1)}, false, t);
            assert(pose.level == 0);
        }
    }
    cout << "PASS  gentle acceleration, braking, static noise, slow turns and wraparound\n";
}
void sensors() {
    uint8_t wire[12] = {0, 32, 0, 240, 0, 8, 32, 0, 0, 224, 0, 64};
    auto raw = unpackQmi(wire, 777);
    assert(raw.ms == 777 && raw.accel.x == 1 && raw.accel.y == -.5f && raw.accel.z == .25f);
    assert(raw.gyro.x == 1 && raw.gyro.y == -256 && raw.gyro.z == 512);
    Mount m;
    assert(m.valid());
    m.bias[2] = 12000;
    assert(!m.valid());
    m = {};
    m.swing = 4;
    assert(!m.valid());
    m = {};
    m.quarter = 4;
    assert(!m.valid());
    m = {};
    float worst = 0;
    for (int v : {-720, -180, 90, 360, 720}) {
        MotionFilter f;
        MotionEffect fx;
        for (int t = 0; t <= 8000; t += 10) {
            float a = v * (t * .001f);
            auto r = f.step(frame(a, v, 27, 0, 0, t), true);
            auto p = fx.update(m, r, true, t);
            assert(r.upright && r.fresh(t) && p.enabled && !r.still);
            worst = max(worst, errorAngle(p.level * .1f, -a));
            assert(abs(r.side) < .012f && abs(r.forward) < .012f && !p.tiltX && !p.tiltY);
        }
    }
    cout << "Full turns, 27 degree pitch, max synthetic residual " << worst << " deg\n";
    assert(worst < .60f);
    MotionFilter filter;
    Reading r;
    for (int t = 0; t <= 2000; t += 10)
        r = filter.step({{1, 0, 0}, {.75f, -.5f, 1.25f}, t}, false);
    assert(r.still && r.zero == Bias({750, -500, 1250}));
    auto bad = filter.step({{NAN, 0, 0}, {}, 2010}, false);
    assert(!bad.fresh(2010));
    assert(!filter.step({{1, 0, 0}, {}, 2000}, false).fresh(2000));
    MotionEffect fx;
    r = filter.step(frame(75, 0, 0, 0, 0, 2400), false);
    auto p = fx.update(m, r, true, 2400);
    assert(p.level == -750 && !r.still);
    r = filter.step(frame(0, 0, 88, 0, 0, 2800), false);
    assert(!r.upright);
    assert(fx.update(m, r, true, 2800).level == -750);
    r = filter.step(frame(-65, 0, 5, 0, 0, 3500), false);
    assert(r.upright);
    p = fx.update(m, r, true, 3500);
    assert(p.level == 650 && p.enabled);
    auto stale = fx.update(m, r, true, 3701);
    assert(!stale.enabled && stale.level == 650 && !stale.tiltY && !stale.tiltX);
    m.quarter = 1;
    m.mirror = 1;
    assert(fx.update(m, r, true, 3550).level == 250);
    m.level = 0;
    assert(!fx.update(m, r, true, 3560).level);
    for (int strength = 0; strength <= 3; strength++) {
        m = {};
        m.swing = strength;
        MotionFilter f;
        for (int t = 0; t <= 6000; t += 10) {
            const bool load = t > 500 && t < 5000;
            auto input = frame(42.f, 0, 21, load ? .34f : 0.f, load ? -.18f : 0.f, t);
            r = f.step(input, true);
            p = fx.update(m, r, true, t);
            assert(errorAngle(r.angle, -42.f) < 1.2f && hypot(p.tiltX, p.tiltY) <= 340.71);
            if (t == 2500) {
                assert(abs(r.side - .34f) < .015f && abs(r.forward + .18f) < .015f);
                if (strength)
                    assert(p.enabled && p.tiltX > 0 && p.tiltY > 0);
                else
                    assert(!p.enabled && !p.tiltX && !p.tiltY);
            }
        }
        assert(!p.tiltX && !p.tiltY);
    }
    for (int direction : {-1, 1}) {
        MotionFilter f;
        m = {};
        m.swing = 3;
        for (int t = 0; t <= 3000; t += 10) {
            auto input =
                frame(.09f * t, 90, 12, t > 400 ? .5f * direction : 0.f, t > 400 ? .5f * direction : 0.f, t);
            r = f.step(input, true);
            p = fx.update(m, r, true, t);
        }
        assert(errorAngle(r.angle, -270.f) < .5f);
        assert(p.tiltX == 240 * direction && p.tiltY == -240 * direction);
        assert(!fx.update(m, r, false, 3010).enabled);
    }
    for (int strength = 0; strength <= 3; ++strength) {
        constexpr int maxAngle[] = {0, 140, 240, 340};
        for (auto xy : {Point{1, 0}, Point{-1, 0}, Point{0, 1}, Point{0, -1}, Point{-1, 1}, Point{1, 1}}) {
            MotionEffect e;
            Mount mount;
            mount.swing = strength;
            Pose last;
            for (int t = 0; t <= 1800; t += 20) {
                Reading v{t, true, false, 31.f, .55f * xy.x, .55f * xy.y, {}};
                last = e.update(mount, v, true, t);
                assert(last.level == 310 && hypot(last.tiltX, last.tiltY) <= maxAngle[strength] + .71);
            }
            assert(abs(hypot(last.tiltX, last.tiltY) - maxAngle[strength]) < .72);
            assert(last.tiltX * xy.x >= 0 && last.tiltY * xy.y <= 0);
            for (int t = 1820; t <= 2800; t += 20)
                last = e.update(mount, {t, true, true, 31.f, 0, 0, {}}, true, t);
            assert(!last.tilted());
        }
    }
    auto s = sample(0);
    Preferences prefs;
    assert(allowSwing(s, prefs));
    for (int i : {1, 2, 3})
        assert(!allowSwing(sample(i), prefs));
    prefs.limit = 70;
    assert(!allowSwing(s, prefs));
    s.drive.speed = missing;
    assert(!allowSwing(s, prefs));
    s = sample(0);
    s.stage = Stage::Retry;
    assert(!allowSwing(s, {}));
    s = sample(0);
    s.doors.open = 1;
    assert(!allowSwing(s, {}));
}
constexpr int side = diameter;
using Buffer = vector<uint16_t>;
void ppm(const string &dir, const string &name, const Buffer &buf) {
    if (dir.empty())
        return;
    ofstream out(dir + "/" + name + ".ppm", ios::binary);
    out << "P6\n466 466\n255\n";
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            int a = x * 2 - 465, b = y * 2 - 465;
            auto c = buf[y * side + x];
            bool outside = a * a + b * b > 466 * 466;
            out.put(outside ? 22 : (c >> 11) * 255 / 31);
            out.put(outside ? 28 : ((c >> 5) & 63) * 255 / 63);
            out.put(outside ? 33 : (c & 31) * 255 / 31);
        }
    assert(out.good());
}
Point forward(Point p, Pose pose) {
    // Independent pinhole projection: rotate the plane in 3D, apply perspective
    // divide, subtract the projected diameter midpoint and rotate with the glass.
    double x = p.x - 232.5, y = p.y - 232.5;
    if (pose.tilted()) {
        double degrees = hypot(pose.tiltX, pose.tiltY), theta = min(340., degrees) * rad * .1;
        double a = pose.tiltX / degrees, b = pose.tiltY / degrees;
        double u = a * x + b * y, z = u * sin(theta);
        auto proj = [&](double d) { return d * cos(theta) * 690 / (690 - d * sin(theta)); };
        double shift = .5 * (proj(232.5) + proj(-232.5));
        double fit = (1 - .069 * sin(theta)) * sqrt(1 - pow(232.5 * sin(theta) / 690, 2));
        double zoom = 690 / (690 - z), du = u * (cos(theta) - 1);
        x = fit * ((x + du * a) * zoom - a * shift);
        y = fit * ((y + du * b) * zoom - b * shift);
    }
    double d = pose.level * rad * .1;
    return {int(lround(232.5 + x * cos(d) - y * sin(d))), int(lround(232.5 + x * sin(d) + y * cos(d)))};
}
void renderer() {
    Glass g;
    constexpr int stride = 480;
    Buffer src(side * stride, 0), dst(side * stride, 0);
    vector<Point> locations = {{130, 125}, {350, 278}, {233, 391}, {180, 100}, {85, 240}};
    Paint a(src.data(), stride);
    for (Point p : locations)
        a.rect(p.x - 3, p.y - 3, 7, 7, 0, snow);
    g.index(src.data(), stride);
    for (auto tilt : {Point{340, 0}, Point{-340, 0}, Point{0, 340}, Point{0, -340}, Point{237, -243},
                      Point{-120, 75}, Point{0, 0}})
        for (int angle = -1800; angle < 1800; angle += 50) {
            Pose pose{angle, tilt.x, tilt.y};
            g.draw(src.data(), dst.data(), stride, pose);
            for (Point p : locations) {
                auto screen = forward(p, pose);
                auto mapped = g.project(p.x, p.y);
                assert(abs(screen.x - mapped.x) <= 1 && abs(screen.y - mapped.y) <= 1);
                auto point = g.touch(screen.x, screen.y);
                assert(abs(point.x - p.x) <= 1 && abs(point.y - p.y) <= 1);
                assert(dst[screen.y * stride + screen.x] == snow);
            }
        }
    // Points of equal size have different apparent height on the two sides.
    g.draw(src.data(), dst.data(), stride, {0, 340, 0});
    auto span = [&](int x) { return g.project(x, 301).y - g.project(x, 165).y; };
    assert(span(380) > span(85) + 25);
    for (int angle : {0, 900, -900, 1800}) {
        Pose pose{angle};
        g.draw(src.data(), dst.data(), stride, pose);
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                auto p = g.touch(x, y);
                assert(p.x >= 0 && p.x < side && p.y >= 0 && p.y < side);
                assert(dst[y * stride + x] == src[p.y * stride + p.x]);
            }
    }
}
struct Bench {
    Ui ui;
    Glass glass;
    Buffer src = Buffer(side * side), dst = Buffer(side * side);
    Snapshot s;
    Reading reading{0, true, true, 0, 0, 0, {500, -250, 125}};
    int64_t now = 0;
    string dir;
    Pose pose;
    void draw(const string &name = "") {
        ui.update(s, now);
        reading.ms = now;
        ui.motion(reading);
        pose = ui.pose();
        auto transform = pose;
        if (ui.render(src.data(), side, pose))
            transform.tiltX = transform.tiltY = 0;
        glass.index(src.data(), side);
        glass.draw(src.data(), dst.data(), side, transform);
        if (!name.empty())
            ppm(dir, name, dst);
    }
    void press(int x, int y) {
        auto p = glass.project(x, y);
        Point hit = glass.touch(p.x, p.y);
        now += 80;
        assert(ui.touch(hit.x, hit.y, now).op == Op::None);
        draw();
    }
    void enter() {
        press(233, 194);
        assert(ui.screen() == Screen::Menu);
        press(316, 323);
        assert(ui.screen() == Screen::Settings);
    }
};
void menus(const string &dir) {
    Bench b;
    b.dir = dir;
    auto &u = b.ui;
    b.s = sample(3);
    b.s.known = true;
    u.begin(b.s, 75, b.now);
    b.reading.angle = 37.5f;
    b.draw();
    b.enter();
    b.draw("rotated");
    b.reading.angle = 0;
    b.draw("config03");
    b.press(233, 299);
    assert(u.screen() == Screen::Motion);
    b.draw("motion");
    b.press(233, 149);
    assert(!u.mount().level);
    b.press(104, 257);
    assert(!u.mount().swing);
    b.press(314, 325);
    assert(u.screen() == Screen::Motion);
    b.press(233, 149);
    b.press(276, 257);
    assert(u.mount().swing == 2 && u.mount().level);
    b.press(152, 325);
    b.draw("align");
    assert(u.screen() == Screen::Align);
    b.reading.still = false;
    b.draw();
    b.press(233, 147);
    assert(u.mount().bias == Bias{});
    b.reading.still = true;
    b.draw();
    b.press(233, 147);
    assert(u.mount().bias == b.reading.zero);
    b.draw("calibrated");
    b.press(148, 243);
    assert(u.mount().quarter == 1 && b.pose.level == 900);
    b.press(318, 243);
    assert(u.mount().mirror == 1);
    b.press(233, 312);
    assert(!u.mount().quarter && !u.mount().mirror && !b.pose.level);
    b.press(233, 392);
    b.press(362, 257);
    b.press(314, 325);
    assert(u.screen() == Screen::Preview && !u.wantsAudio());
    b.press(233, 390);
    assert(u.rangeMode() && u.screen() == Screen::Preview);
    b.press(233, 390);
    assert(!u.rangeMode() && u.screen() == Screen::Preview);
    for (int i = 0; i < 200; ++i) {
        b.now += 40;
        b.draw();
        if (i == 27) {
            assert(b.pose.tiltX < -200);
            ppm(dir, "swing-right", b.dst);
        } else if (i == 77) {
            assert(b.pose.tiltX > 200);
            ppm(dir, "swing-left", b.dst);
        } else if (i == 127) {
            assert(b.pose.tiltY < -200);
            ppm(dir, "accelerate", b.dst);
        } else if (i == 177) {
            assert(b.pose.tiltY > 200);
            ppm(dir, "decelerate", b.dst);
        }
    }
    b.now += 8050;
    b.draw();
    assert(u.screen() == Screen::Motion);
    b.press(314, 325);
    b.press(233, 200);
    assert(u.screen() == Screen::Motion);
    b.press(314, 325);
    for (int i = 0; i < 25; ++i) {
        b.now += 40;
        b.draw();
    }
    assert(abs(b.pose.tiltX) > 35);
    b.s.drive.gear = 'D';
    b.s.drive.speed = 70;
    b.draw();
    assert(u.screen() == Screen::Home && b.pose.enabled && !b.pose.tiltX && !b.pose.tiltY);
    b.s.drive.gear = 'R';
    b.draw();
    assert(!b.pose.enabled);
    b.s = sample(0);
    b.s.known = true;
    b.reading.side = .35f;
    for (int i = 0; i < 25; ++i) {
        b.now += 40;
        b.draw();
    }
    b.draw("g-live");
    assert(b.pose.tiltX > 200);
    b.reading.angle = -84;
    b.reading.forward = -.39f;
    for (int i = 0; i < 24; ++i) {
        b.now += 33;
        b.draw();
    }
    assert(b.pose.tiltX > 100 && b.pose.tiltY > 100 && b.pose.level == -840);
    b.press(233, 410);
    assert(u.rangeMode() && u.screen() == Screen::Home);
    b.press(233, 410);
    assert(!u.rangeMode());
    b.s.doors.open = 4;
    b.draw();
    assert(!b.pose.enabled && !b.pose.tiltX);
    b.s.doors.open = 0;
    b.now += 300;
    u.update(b.s, b.now);
    u.motion(b.reading);
    assert(!u.pose().enabled);
    b.s = {};
    u.begin(b.s, 75, b.now);
    b.reading = {};
    b.draw();
    b.press(233, 392);
    b.enter();
    b.press(150, 299);
    b.press(362, 257);
    b.press(314, 325);
    assert(u.screen() == Screen::Preview && b.pose.enabled);
    b.press(233, 200);
    b.press(233, 392);
    b.press(233, 392);
    b.press(150, 323);
    assert(!u.demo() && u.mount() == Mount{});
    u.motion({}, false);
    assert(u.pose() == Pose{});
}
} // namespace
int main(int argc, char **argv) {
    sensors();
    gentleMotion();
    renderer();
    menus(argc > 1 ? argv[1] : "");
    cout
        << "PASS  3D tilt, 2520 perspective projections and touch round trips, QMI unpack, orientation, sustained accelerations, tilted installation, motion limits, lost/flat data, calibration, warning gating, touch mapping, demo isolation and preview\n";
}
