// Local simulator adapter. Preview surfaces draw into the same offscreen buffer as the UI.
// No ESP platform, Bluetooth, storage, microphone, filesystem, or networking.
#include "ui.hpp"
#include "faces.hpp"
#include "glass.hpp"
#include "halo.hpp"
#include <cmath>

using namespace dial;
namespace {
constexpr int edge = diameter;
constexpr char vin[] = "5YJS0000000000000";
enum Field {
    gear,
    speed,
    power,
    soc,
    rangeMode,
    faceIndex,
    km,
    footer,
    limit,
    heat,
    cabin,
    outside,
    doors,
    soft,
    hard,
    fl,
    fr,
    rl,
    rr,
    charging,
    chargeKw,
    chargeMin,
    heater,
    idle,
    clockFace,
    minute,
    slowing,
    level,
    swing,
    angle,
    lateral,
    forwardG,
    quarter,
    mirror,
    light,
    shot,
    depthBoost,
    lookX,
    lookY,
    page,
    demo,
    stage,
    currentLight,
    poseAngle,
    tiltX,
    tiltY,
    tiltEnabled,
    wholeMatrix,
    unixSeconds,
    fields
};
int d[fields]{};
Ui ui;
Snapshot view;
Glass glass;
Pose last;
uint16_t src[edge * edge], panel[edge * edge];
uint32_t rgba[edge * edge];
int64_t now = 0, started = 0;
bool ready = false;
int lastShot = 0, lastLookX = 0, lastLookY = 0, lastDeep = 0;
bool projectedSurface = false;
enum class Mode { Normal, Wizard, Pair, Verify, Stopped, Offline };
Mode mode = Mode::Normal;
Mount settings() {
    return {uint8_t(!!d[level]),
            uint8_t(std::clamp(d[swing], 0, 3)),
            uint8_t(d[quarter] & 3),
            uint8_t(!!d[mirror]),
            {}};
}
Snapshot live(bool parked) {
    Snapshot s = sample(0);
    std::memcpy(s.vin, vin, sizeof(vin));
    s.known = s.hasKey = true;
    char g = parked ? 'P' : "PRND"[d[gear] & 3];
    s.drive.gear = g;
    s.drive.speed = g == 'P' ? 0 : d[speed];
    s.drive.exactZero = s.drive.speed == 0;
    s.drive.power = g == 'P' ? missing : d[power];
    s.slowing = d[slowing] && g == 'D' && s.drive.speed > 0;
    s.battery = {
        d[soc], d[km],           d[charging] ? d[chargeKw] : missing, d[charging] ? d[chargeMin] : missing,
        80,     d[charging] != 0};
    s.cabin = {d[cabin] * 10, d[outside] * 10, d[heater], false};
    s.localMinute = d[minute];
    s.doors = {63, uint8_t(d[doors] & 63)};
    s.flags = {uint8_t(d[soft] & 15), uint8_t(d[hard] & 15)};
    s.tires = {d[fl], d[fr], d[rl], d[rr]};
    return s;
}
Snapshot disconnected(Stage s) {
    Snapshot v;
    v.known = v.hasKey = true;
    std::memcpy(v.vin, vin, sizeof(vin));
    v.stage = s;
    return v;
}
Spectrum sound() {
    Spectrum v;
    if (ui.wantsAudio()) {
        v.ready = true;
        for (int i = 0; i < 18; ++i)
            v.levels[i] = uint8_t(std::clamp(
                50 + int(32 * std::sin(i * .55f + now * .004f) + 17 * std::cos(i * 3.1f + now * .011f)), 0,
                100));
    }
    return v;
}
void parkTap(int x, int y) {
    ui.update(view, now);
    ui.render(src, edge);
    ui.touch(x, y, now);
}
void reset(Mode m, bool menu = false) {
    mode = m;
    started = now;
    view = mode == Mode::Wizard ? Snapshot{} : mode == Mode::Offline ? disconnected(Stage::Retry) : live(true);
    const auto clock = ui.clock;
    const auto plan = ui.savedPlan();
    const auto colors = ui.savedColors();
    ui = Ui{};
    ui.plan = plan;
    ui.restoreColors(colors);
    ui.clock = clock;
    ui.clock.sync(d[unixSeconds], now);
    Preferences p{uint8_t(d[limit]), uint8_t(d[heat]), Footer(std::clamp(d[footer], 0, 2)),
                  uint8_t(!!d[clockFace])};
    bool rest = !menu && mode == Mode::Normal && d[idle] && d[gear] == 0;
    ui.begin(view, d[light], now - (rest ? 31000 : 0), p, settings(), d[rangeMode] != 0);
    ui.selectFace(d[faceIndex]);
    ui.setMatrixGravity(!d[wholeMatrix]);
    if (mode == Mode::Normal && d[footer] == 3) {
        // Spectrum is intentionally a per-session option on hardware. Exercise
        // the corresponding UI path here and feed only synthetic audio levels.
        parkTap(233, 200);
        parkTap(316, 323);
        parkTap(150, 232);
        parkTap(316, 253);
        parkTap(233, 317);
    }
    if (menu)
        parkTap(233, 200);
    ready = false;
}
void nextState() {
    if (mode == Mode::Pair) {
        int elapsed = int(now - started);
        view.stage = elapsed < 850 ? Stage::Scanning : elapsed < 1750 ? Stage::Gatt : Stage::Card;
        view.seconds = std::max(0, 30 - elapsed / 1000);
        if (!view.seconds) {
            mode = Mode::Stopped;
            view.stage = Stage::Denied;
        }
    }
    if (mode == Mode::Verify && now - started >= 950)
        mode = Mode::Normal;
    if (mode == Mode::Normal)
        view = live(ui.demo() || (ui.screen() != Screen::Home && !ui.editingColor()));
}
void handle(int x, int y) {
    bool before = ui.demo();
    auto r = ui.touch(x, y, now);
    if (!ui.demo() && !before) {
        auto &p = ui.prefs();
        auto &m = ui.mount();
        d[limit] = p.limit;
        d[heat] = p.heat;
        d[clockFace] = p.clock;
        d[footer] = int(p.footer);
        d[level] = m.level;
        d[swing] = m.swing;
        d[quarter] = m.quarter;
        d[mirror] = m.mirror;
    }
    if (r.op == Op::Light)
        d[light] = r.light;
    if (r.op == Op::Pair || r.op == Op::Retry) {
        view = disconnected(Stage::Scanning);
        view.hasKey = view.known = false;
        if (r.op == Op::Pair)
            std::memcpy(view.vin, r.vin, sizeof(view.vin));
        started = now;
        mode = Mode::Pair;
    } else if (r.op == Op::Stop) {
        mode = Mode::Stopped;
        view.stage = Stage::Stopped;
        view.seconds = 0;
    } else if (r.op == Op::Forget) {
        reset(Mode::Wizard);
    }
}
void fillExample() {
    if (ui.screen() != Screen::Vin)
        return;
    while (!ui.vin().empty())
        parkTap(216, 387);
    for (int i = 0; vin[i]; i++)
        for (int j = 0; j < 3; ++j) {
            auto key = std::strchr(keys[j], vin[i]);
            if (!key)
                continue;
            auto index = key - keys[j];
            parkTap(125 + 108 * j, 137);
            parkTap(98 + 90 * (index % 4), 198 + 62 * (index / 4));
            break;
        }
}
void paint() {
    nextState();
    ui.update(view, now);
    Reading r{now, true, !d[lateral] && !d[forwardG], -d[angle] * .1f, d[lateral] * .001f, d[forwardG] * .001f,
              {}};
    ui.motion(r);
    bool dirty = ui.levels(sound());
    Pose p = ui.pose();
    d[page] = int(ui.screen());
    d[demo] = int(ui.demo());
    d[stage] = int(view.stage);
    d[rangeMode] = int(ui.rangeMode());
    d[faceIndex] = ui.face();
    static Backlight backlight;
    d[currentLight] = backlight.tick(ui.brightness(), ui.fadeLight(), now);
    d[poseAngle] = p.level;
    d[tiltX] = p.tiltX;
    d[tiltY] = p.tiltY;
    d[tiltEnabled] = p.enabled;
    d[wholeMatrix] = !ui.matrixGravity();
    dirty |= d[shot] != lastShot || d[lookX] != lastLookX || d[lookY] != lastLookY || d[depthBoost] != lastDeep;
    lastDeep = d[depthBoost];
    lastLookX = d[lookX];
    lastLookY = d[lookY];
    // Only the volumetric dial consumes the G pose inside its own camera.
    // The other faces keep the fast common planar projection.
    const bool kinetic = ui.digitsOnly() || (shelf().at(ui.face()).motion() && ui.screen() == Screen::Home);
    dirty |= (projectedSurface || kinetic) && (last.tiltX != p.tiltX || last.tiltY != p.tiltY);
    lastShot = d[shot];
    if (ready && !dirty && p == last)
        return;
    if (!ready || dirty) {
        projectedSurface = false;
        ui.render(src, edge, kinetic ? p : Pose{});
        glass.index(src, edge);
    }
    Pose transform = p;
    if (projectedSurface || kinetic)
        transform.tiltX = transform.tiltY = 0;
    glass.draw(src, panel, edge, transform);
    last = p;
    ready = true;
    for (int i = 0; i < edge * edge; ++i) {
        uint32_t c = panel[i];
        rgba[i] = 0xff000000u | ((c >> 11) * 255 / 31) | ((((c >> 5) & 63) * 255 / 63) << 8) |
                  (((c & 31) * 255 / 31) << 16);
    }
}
} // namespace

extern "C" __attribute__((import_module("studio"), import_name("surface"))) int
drawSurface(uint16_t *, int index, int speed, int gear, int soc, int km, int range, int over, int alert,
            int footer, int shot, int tiltX, int tiltY, int lookX, int lookY, int depthBoost, unsigned fixedColor);
namespace dial {
EnergyArea previewSurface(int index, const Snapshot &s, bool range, bool over, bool alert, bool footer, uint32_t fixedColor) {
    const int center =
        drawSurface(src, index, s.drive.speed, s.drive.gear, s.battery.soc, s.battery.km, range, over, alert,
                    footer, d[shot], d[tiltX], d[tiltY], d[lookX], d[lookY], d[depthBoost], fixedColor);
    projectedSurface = center > 0;
    return center ? EnergyArea{center & 65535, 79, 38, center >> 16} : EnergyArea{};
}
} // namespace dial

#define WEB(name) extern "C" __attribute__((export_name(#name)))
// The same C++ renderer can target a driver-owned RGB565 buffer on device.
static dial::halo::Renderer haloRenderer;
static dial::halo::Result haloStats;
WEB(haloFrame)
int haloFrame(uint16_t *dst, int speed, int gear, int soc, int km, int range, int over, int alert, int footer,
              int tiltX, int tiltY, int hueOffset, unsigned accent, unsigned fixedColor) {
    using dial::halo::side;
    static_assert(side == edge);
    dial::halo::Input in;
    in.speed = speed;
    in.gear = char(gear);
    in.soc = soc;
    in.km = km;
    in.range = range;
    in.over = over;
    in.alert = alert;
    in.footer = footer;
    in.tiltX = tiltX;
    in.tiltY = tiltY;
    in.hueOffset = hueOffset;
    in.accent = fixedColor ? fixedColor : accent;
    in.fixedTint = fixedColor != 0;
    haloStats = haloRenderer.render(dst, side, in);
    return haloStats ? (haloStats.tapX << 16) | haloStats.tapY : 0;
}
WEB(hasProjectedSurface) int hasProjectedSurface() {
    return projectedSurface;
}
WEB(haloTriangles) int haloTriangles() {
    return haloStats.triangles;
}
static FacePack upload{};
WEB(faceBuffer) uint8_t *faceBuffer() {
    return reinterpret_cast<uint8_t *>(&upload);
}
WEB(addFace) int addFace(int replace) {
    int target = shelf().target(upload, replace);
    if (target < 0 || !shelf().set(target, upload))
        return -1;
    return target;
}
WEB(setColor) void setColor(int i, unsigned rgb) {
    if (i < 0 || i >= shelf().size() || rgb > 0xffffff) return;
    auto colors = ui.savedColors();
    colors[i] = rgb;
    ui.restoreColors(colors);
    ready = false;
}
WEB(faceColor) unsigned faceColor(int i) {
    return i >= 0 && i < shelf().size() ? ui.color(i) : 0;
}
WEB(setRetroColors) void setRetroColors(unsigned outer, unsigned inner, unsigned needle, unsigned digits) {
    auto colors = ui.savedColors();
    auto &inks = colors[retroFace];
    inks.outer = outer;
    inks.accent = inner;
    inks.needle = needle;
    inks.digits = digits;
    if (!inks.valid() || ui.demo() || ui.editingColor()) return;
    ui.restoreColors(colors);
    ui.invalidatePlate();
    ready = false;
}
WEB(retroColor) unsigned retroColor(int index) {
    const auto &inks = ui.palette(retroFace);
    const unsigned values[] = {inks.outer, inks.accent, inks.needle, inks.digits};
    return index >= 0 && index < 4 ? values[index] : 0;
}
static int colorChanged = -1;
WEB(takeColorChange) int takeColorChange() {
    int index = colorChanged;
    colorChanged = -1;
    return index;
}
WEB(controls) int *controls() {
    return d;
}
WEB(pixels) uint32_t *pixels() {
    return rgba;
}
WEB(project) int project(int x, int y) {
    auto p = glass.project(x, y);
    return (std::clamp(p.x, 0, 465) << 16) | std::clamp(p.y, 0, 465);
}
WEB(preview) int preview(int ms) {
    auto g = previewG(ms);
    return int(std::lround(g.side * 1000) + 1000) * 4096 + int(std::lround(g.forward * 1000) + 1000);
}
// An isolated spring for the built-in 8 second benchmark route. It never
// advances the interactive dashboard's clock, pose, or vehicle data.
WEB(benchPose) int benchPose(int ms) {
    MotionEffect simulation;
    Mount params;
    params.swing = 3;
    Pose p;
    for (int t = 0; t <= std::clamp(ms, 0, 8000); t += 20)
        p = simulation.update(params, previewG(t), true, t);
    return (p.tiltX + 1000) * 4096 + p.tiltY + 1000;
}
WEB(logical) int logical(int x, int y) {
    auto p = glass.touch(x, y);
    return (std::clamp(p.x, 0, 465) << 16) | std::clamp(p.y, 0, 465);
}
WEB(energyAt) int energyAt(int x, int y) {
    auto p = glass.touch(x, y);
    return ui.energyAt(p.x, p.y);
}
// Calls are synchronous and use a virtual clock. Pausing a frame for markup
// also freezes the on-screen UI, the pairing simulation and the spring.
WEB(frame) void frame(int ms, int command, int x, int y) {
    now = ms;
    switch (command) {
    case 1:
        reset(Mode::Normal);
        break;
    case 2:
        reset(Mode::Normal, true);
        break;
    case 3:
        reset(Mode::Wizard);
        break;
    case 4:
        reset(Mode::Offline);
        break;
    case 5: {
        if (!ui.demo() && ui.screen() == Screen::Home && mode == Mode::Normal && moving(view) &&
            !energyAt(x, y))
            reset(Mode::Normal, true);
        else {
            auto point = glass.touch(x, y);
            handle(point.x, point.y);
        }
        break;
    }
    case 6:
        fillExample();
        break;
    case 7:
        if (mode == Mode::Pair) {
            mode = Mode::Verify;
            started = now;
            view.stage = Stage::Verifying;
            view.seconds = 0;
        }
        break;
    case 8:
        reset(Mode::Normal, true);
        parkTap(316, 323);
        break;
    case 14:
        ui.customize(now);
        break;
    case 13: { // Signed upward travel in display pixels. Only commit on lift.
        auto r = ui.slideLight(x, y == 1 ? LightSlide::Preview : y == 2 ? LightSlide::Commit : LightSlide::Cancel, now);
        if (r.op == Op::Light)
            d[light] = r.light;
        break;
    }
    case 12:
        reset(Mode::Offline);
        view = disconnected(Stage::Sleeping);
        break;
    case 11: // Redraw the selected renderer or palette at the current pose.
        ready = false;
        break;
    case 10:
        ui.selectFace(d[faceIndex]);
        break;
    case 9:
        reset(Mode::Normal, true);
        parkTap(316, 323);
        parkTap(233, 299);
        break;
    }
    if (ui.savingColor()) {
        colorChanged = ui.face();
        ui.colorSaved(true);
    }
    paint();
}
