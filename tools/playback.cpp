// Host-only visualization of the real rendering and fusion path. Synthetic input,
// a simulated bezel (amber index = physical top), no BLE or real-world telemetry.
#include "ui.hpp"
#include "glass.hpp"
#include "faces.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>
#include <cassert>
using namespace dial;
using namespace std;
namespace {
constexpr float pi = 3.14159265359f, rad = pi / 180;
constexpr int width = 576, height = 720, baseY = 330, side = diameter;
using Buffer = vector<uint16_t>;
uint16_t metal(float value) {
    unsigned c = unsigned(clamp(value, 0.f, 240.f));
    return rgb((c << 16) | ((c + 2) << 8) | (c + 4));
}
float angle(float t) {
    float u = clamp((t - .3f) / 3.4f, 0.f, 1.f);
    return 360 * (.5f - .5f * cos(u * pi));
}
float pulse(float t) {
    return t >= 0 && t < 1.65f ? sin(t * pi / 1.65f) : 0.f;
}
struct Frame {
    vector<uint8_t> dst = vector<uint8_t>(width * height * 3);
    Buffer labels = Buffer(side * side);
    void put(int x, int y, uint16_t c) {
        auto i = 3 * (y * width + x);
        dst[i] = (c >> 11) * 255 / 31;
        dst[i + 1] = ((c >> 5) & 63) * 255 / 63;
        dst[i + 2] = (c & 31) * 255 / 31;
    }
    void captions(int phase, float degrees, float accel) {
        constexpr auto bg = rgb(0x0e151b);
        fill(labels.begin(), labels.end(), bg);
        Paint g(labels.data(), side);
        g.label(102, 28, "TESLADIAL    /    1.75C", 18, snow, 1);
        g.rect(352, 24, 8, 8, 4, amber);
        g.label(415, 28, "模拟数据", 18, grey, 1);
        g.rect(0, 55, 466, 1, 0, slab);
        const char *titles[] = {"自动回正", "左转", "右转", "加速", "减速", "回中"};
        char num[32]{};
        if (phase == 0)
            snprintf(num, sizeof(num), "%d°", int(lround(degrees)));
        else
            snprintf(num, sizeof(num), "%.2f g", abs(accel) < .004f ? 0.f : abs(accel));
        g.label(233, 112, string(titles[phase]) + "    " + num, 30, snow);
        g.label(233, 156, phase ? "3D 倾斜   /   强" : "360°   /   仪表回正", 18, mint, 1);
        for (int x = 0; x < side; x++) {
            for (int y = 0; y < 60; ++y)
                put((width - side) / 2 + x, y + 7, labels[y * side + x]);
            for (int y = 80; y < 185; ++y)
                put((width - side) / 2 + x, y + 522, labels[y * side + x]);
        }
    }
    void output(const Buffer &screen, float deg, int phase, float accel) {
        float c = cos(deg * rad), s = sin(deg * rad);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) {
                float dx = x - width / 2 + .5f, dy = y - baseY + .5f;
                float u = dx * c + dy * s, v = -dx * s + dy * c;
                float r = sqrt(dx * dx + dy * dy);
                auto col = rgb(0x0e151b);
                if (r < 233)
                    col = screen[(y - baseY + 233) * side + (x - width / 2 + 233)];
                else if (r < 255) {
                    float h = (dx + .6f * dy) / r;
                    float sheen = cos(6.f * atan2(dy, dx) + .8f);
                    float a = (r < 235)   ? 10.f
                              : (r < 239) ? (35.f - 15 * h)
                              : (r < 244) ? 14.f
                              : (r < 245) ? (122 - 46 * h)
                              : (r < 252) ? (162 - 36 * h + 30 * sheen)
                              : (r < 254) ? (115 - 40 * h)
                                          : 36;
                    col = metal(a);
                    if (r >= 239 && r <= 244 && v < 0 && abs(u) < 17)
                        col = amber;
                    if (r > 244 && r < 253 && v < 0 && abs(u) < 3)
                        col = rgb(0x21262b);
                } else if (u > 247 && u < 261 && abs(v) < 23 && abs(v) + u < 281)
                    col = metal(142 - abs(v) * 2);
                else if (r < 262)
                    col = rgb(0x080c0f);
                put(x, y, col);
            }
        captions(phase, deg, accel);
        if (fwrite(dst.data(), 1, dst.size(), stdout) != dst.size())
            exit(1);
    }
};
} // namespace
int main() {
    Buffer src(side * side), panel(side * side), human(side * side);
    Frame frame;
    Ui ui;
    Glass glass, world;
    auto car = sample(0);
    car.known = true;
    Mount mount;
    mount.swing = 3;
    ui.begin(car, 75, 0, {}, mount);
    MotionFilter filter;
    float speed = 68, prev = 0;
    for (int ms = 0; ms < 12000; ms += 10) {
        float t = ms * .001f;
        float theta = angle(t), rate = (theta - prev) * 100.f;
        prev = theta;
        float right = .41f * (-pulse(t - 4) + pulse(t - 6)), forward = .38f * (pulse(t - 8) - pulse(t - 10));
        float c = cos(rad * theta), s = sin(rad * theta);
        float yaw = -right * 9.80665f / (speed / 3.6f) / rad;
        auto measured =
            filter.step({{c + right * s, s - right * c, -forward}, {yaw * c, yaw * s, -rate}, ms}, true);
        speed += forward * 9.80665f * .036f;
        if (ms % 40)
            continue;
        car.drive.speed = int(lround(speed));
        car.drive.power = 14 + int(lround(forward * (forward > 0 ? 245 : 164)));
        car.slowing = forward < -.25f;
        ui.update(car, ms);
        ui.motion(measured);
        auto pose = ui.pose();
        if (ui.render(src.data(), side, pose))
            pose.tiltX = pose.tiltY = 0;
        glass.index(src.data(), side);
        glass.draw(src.data(), panel.data(), side, pose);
        // Camera view of the circular display physically rotating in the mount.
        world.index(panel.data(), side);
        world.draw(panel.data(), human.data(), side, {int(lround(fmod(theta, 360.f) * 10))});
        int phase = ms < 4000 ? 0 : ms < 6000 ? 1 : ms < 8000 ? 2 : ms < 10000 ? 3 : ms < 11650 ? 4 : 5;
        frame.output(human, theta, phase, right + forward);
    }
}
