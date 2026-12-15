#include "ui.hpp"
#include "faces.hpp"
#include "face_color.hpp"
#include <cstdio>
#include <cassert>
#include <cmath>
namespace dial {
using std::string;
static constexpr int lightLevels[] = {15, 35, 55, 75, 100};
static string num(int n, const char *unit = "") {
    return n == missing ? "-" : std::to_string(n) + unit;
}
static string displayName(int index) {
    if (index == speedFace)
        return "车速测试";
    if (index == retroFace) return "复古";
    return index == haloFace ? "流光" : index == jadeFace ? "墨玉" : index == matrixFace ? "点阵" : shelf().at(index).name;
}
// Local 20 s drive. The animation never writes to state_ or the BLE transport.
struct DemoDrive {
    int speed;
    float side, forward;
};
static DemoDrive driveAt(int64_t elapsed) {
    const float t = (elapsed % 20000) * .001f;
    auto phase = [t](float a, float b) { return std::clamp((t - a) / (b - a), 0.f, 1.f) * 3.14159265f; };
    auto curve = [&](float a, float b) { return .5f * (1.f - cosf(phase(a, b))); };
    auto wave = [&](float a, float b) { return t > a && t < b ? sinf(phase(a, b)) : 0.f; };
    const float accel = wave(0, 5), brake = wave(13, 18);
    return {int(lroundf(54 + 39 * (curve(0, 5) - curve(13, 18)))), .403f * (wave(8, 12) - wave(4, 8)),
            .346f * (accel - brake)};
}
bool Ui::parkedForDemo() const {
    return state_.stage == Stage::Live && state_.drive.gear == 'P' && state_.drive.speed == 0;
}
bool Ui::canDemo() const {
    if (state_.stage == Stage::Live)
        return parkedForDemo();
    // A paired dial can keep scanning in the background. Do not interrupt
    // a new enrollment, especially while waiting for a key card.
    return state_.stage != Stage::Card && (state_.known || !busy(state_.stage));
}
void Ui::exitDemo() {
    demo_ = false;
    clock = restoreClock_;
    plan = restorePlan_;
    prefs_ = restore_;
    mount_ = restoreMount_;
    matrixGravity_ = restoreGravity_;
    light_ = restoreLight_;
    overrideLight_ = restoreOverride_;
    overrideBand_ = restoreBand_;
    rangeMode_ = restoreRange_;
    hud_ = restoreHud_;
    colors_ = restoreColors_;
    selectFace(restoreFace_);
    scene_ = 0;
    previewEffect_ = {};
    go(state_.known || state_.stage == Stage::Live ? Screen::Home
       : state_.stage == Stage::Empty              ? Screen::Welcome
       : busy(state_.stage)                        ? Screen::Progress
                                                   : Screen::Trouble);
}
void Ui::nextDemo() {
    scene_ = (scene_ + 1) % sceneCount;
    rideMs_ = 0;
    previewEffect_ = {};
    dirty_ = true;
}
bool Ui::canCalibrate() const {
    return available_ && reading_.fresh(now_) && reading_.still &&
           (demo_ || (state_.stage == Stage::Live && state_.drive.gear == 'P' && !moving(state_)));
}
void Ui::motion(const Reading &input, bool available) {
    auto r = input.fresh(now_) ? input : Reading{};
    if (((page_ == Screen::Motion && !fixedFace(face_)) || page_ == Screen::Align) &&
        (available != available_ || r.still != reading_.still || r.upright != reading_.upright ||
         (r.ms < 0) != (reading_.ms < 0)))
        dirty_ = true;
    available_ = available;
    reading_ = r;
}
Pose Ui::pose() {
    if (!available_ || asleep_)
        return {};
    if (fixedOrientation()) {
        // Keep only deliberate installation offsets. No sensor drift, spring
        // settling or simulated cornering, even on the first frame after a switch.
        const int level = mount_.quarter == 3 ? -900 : mount_.quarter * 900;
        return Pose{hud() ? -level : level};
    }
    bool ride = page_ == Screen::Home && !demo_ && allowSwing(state_, {});
    auto live = effect_.update(mount_, reading_, ride, now_);
    if (hud()) {
        // Flip after projection in the panel driver. Negating roll here
        // keeps the reflection axis horizontal in the leveled dial.
        // On a flat dashboard gravity has no reliable in-plane heading.
        if (mount_.level && !reading_.upright)
            live.level = mount_.quarter == 3 ? -900 : 900 * mount_.quarter;
        live.level = -live.level;
    }
    if (demo_ && page_ == Screen::Home && !scene_) {
        const auto car = driveAt(rideMs_);
        Reading synthetic{now_, true, false, 0, car.side, car.forward, {}};
        auto preview = previewEffect_.update(mount_, synthetic, true, now_);
        preview.level = live.level;
        return preview;
    }
    if (page_ != Screen::Preview)
        return live;
    // A separate spring prevents any simulated momentum from reaching the live face.
    auto v = previewG(now_ - lastChange_);
    v.ms = now_;
    Mount settings{};
    settings.swing = mount_.swing;
    auto preview = previewEffect_.update(settings, v, true, now_);
    preview.level = live.level;
    return preview;
}
static const char *status(Stage s) {
    switch (s) {
    case Stage::Empty:
        return "未绑定";
    case Stage::Scanning:
        return "正在搜索车辆";
    case Stage::Gatt:
        return "正在连接蓝牙";
    case Stage::Card:
        return "请刷钥匙卡";
    case Stage::Verifying:
        return "正在验证数据";
    case Stage::Live:
        return "车辆已连接";
    case Stage::Standby:
        return "等待解锁";
    case Stage::Sleeping:
        return "车辆休眠中";
    case Stage::Retry:
        return "等待自动重连";
    case Stage::NotFound:
        return "未找到车辆";
    case Stage::Transport:
        return "蓝牙连接失败";
    case Stage::NoKey:
        return "钥匙未获授权";
    case Stage::Denied:
        return "未确认授权";
    case Stage::NoData:
        return "未收到车辆数据";
    case Stage::Storage:
        return "存储异常";
    case Stage::Radio:
        return "蓝牙初始化失败";
    case Stage::Stopped:
        return "已停止连接";
    }
    return "";
}
static const char *bleStep(BleStep step) {
    switch (step) {
    case BleStep::Name:
        return "计算车辆标识";
    case BleStep::Scan:
        return "启动蓝牙扫描";
    case BleStep::Unavailable:
        return "已找到车辆，等待可连接";
    case BleStep::Connect:
        return "建立蓝牙连接";
    case BleStep::Service:
        return "查找车辆服务";
    case BleStep::Characteristics:
        return "查找收发通道";
    case BleStep::Descriptor:
        return "查找订阅配置";
    case BleStep::Subscribe:
        return "订阅车辆数据";
    case BleStep::Mtu:
        return "协商数据包大小";
    case BleStep::Link:
        return "接收车辆数据";
    case BleStep::Write:
        return "发送数据";
    case BleStep::Session:
        return "验证会话";
    case BleStep::Inbox:
        return "接收队列";
    case BleStep::Host:
        return "蓝牙模块";
    case BleStep::None:
        return "蓝牙连接";
    }
    return "";
}
static string bleDetail(const BleStatus &ble) {
    string detail = bleStep(ble.step);
    if (ble.code) {
        char code[12];
        std::snprintf(code, sizeof(code), "  0x%04X", unsigned(ble.code));
        detail += code;
    }
    return detail;
}
void Ui::go(Screen p) {
    dragLight_ = -1;
    lightUntil_ = 0;
    if (page_ == Screen::Phone)
        phoneCode_ = {};
    if (p == Screen::Preview)
        previewEffect_ = {};
    energyArea_ = {};
    animation_ = {};
    page_ = p;
    dirty_ = true;
    count_ = 0;
    lastChange_ = now_;
}
bool Ui::canReceiveVin() const {
    return phoneEnabled_ && !demo_ && !waiting_ && !state_.hasKey && !state_.known && !busy(state_.stage) &&
           state_.stage != Stage::Live && state_.stage != Stage::Storage && state_.stage != Stage::Radio;
}
bool Ui::wantsPhone() const {
    return page_ == Screen::Phone && canReceiveVin() && phoneStage_ != PhoneStage::Expired &&
           phoneStage_ != PhoneStage::Failed;
}
void Ui::openVin() {
    tab_ = 1;
    if (fromPhone_)
        vin_.clear();
    fromPhone_ = false;
    phoneSeconds_ = 120;
    phoneStage_ = PhoneStage::Start;
    go(canReceiveVin() ? Screen::Phone : Screen::Vin);
}
void Ui::phoneReady(const PhoneCode &code) {
    if (!wantsPhone() || phoneStage_ != PhoneStage::Start)
        return;
    phoneCode_ = code;
    phoneStage_ = PhoneStage::Scan;
    dirty_ = true;
}
void Ui::phoneConnected(bool connected) {
    if (!wantsPhone() || phoneStage_ == PhoneStage::Start || phoneStage_ == PhoneStage::Received)
        return;
    auto next = connected ? PhoneStage::Connected : PhoneStage::Scan;
    if (next != phoneStage_) {
        phoneStage_ = next;
        dirty_ = true;
    }
}
void Ui::phoneReceived() {
    if (wantsPhone() && (phoneStage_ == PhoneStage::Scan || phoneStage_ == PhoneStage::Connected)) {
        phoneStage_ = PhoneStage::Received;
        phoneCode_ = {};
        dirty_ = true;
    }
}
void Ui::phoneFailed() {
    if (wantsPhone()) {
        phoneCode_ = {};
        phoneStage_ = PhoneStage::Failed;
        dirty_ = true;
    }
}
void Ui::offerVin(const char *value) {
    // Only the UI task can accept the draft. Enrollment still requires a new
    // tap on the rendered confirmation page, even for an already valid VIN.
    if (!wantsPhone() || phoneStage_ == PhoneStage::Start || !validVIN(value))
        return;
    vin_ = value;
    fromPhone_ = true;
    go(Screen::Confirm);
}
void Ui::begin(const Snapshot &s, int light, int64_t now, Preferences prefs, Mount mount, bool rangeMode) {
    rangeMode_ = rangeMode;
    hud_ = restoreHud_ = false;
    selectFace(0);
    mount_ = mount.valid() ? mount : Mount{};
    reading_ = {};
    effect_ = {};
    calibrated_ = unsaved_ = false;
    prefs_ = prefs.valid() ? prefs : Preferences{};
    demo_ = waiting_ = dim_ = sleeping_ = asleep_ = manualOff_ = false;
    scene_ = 0;
    now_ = lastTouch_ = now;
    state_ = s;
    fromPhone_ = false;
    vin_ = s.vin;
    light_ = light;
    overrideLight_ = -1;
    go(s.known                   ? Screen::Home
       : s.stage == Stage::Empty ? Screen::Welcome
       : busy(s.stage)           ? Screen::Progress
                                 : Screen::Trouble);
}
bool Ui::update(const Snapshot &s, int64_t now) {
    if (demo_ && page_ == Screen::Home && !scene_) {
        const auto before = rideMs_;
        rideMs_ = (rideMs_ + std::max<int64_t>(0, now - now_)) % 20000;
        dirty_ |= !fixedFace(face_) || driveAt(before).speed != driveAt(rideMs_).speed;
    }
    now_ = now;
    if (waiting_ && (s.stage != state_.stage || std::strcmp(s.vin, state_.vin) || now - lastChange_ > 1200))
        waiting_ = false;
    if (!(s == state_)) {
        if (!demo_) {
            const bool fixed = fixedFace(face_) && onDial() && s.stage == Stage::Live;
            dirty_ |= !fixed || s.drive.speed != state_.drive.speed;
            if (fixed && face_ == jadeFace)
                dirty_ |= s.drive.gear != state_.drive.gear || s.battery.soc != state_.battery.soc ||
                          (rangeMode_ && s.battery.km != state_.battery.km);
        }
        state_ = s;
    }
    // Offline sessions survive retries, but never hide a restored live
    // connection (including P). A parked demo still exits on any link loss.
    if (demo_ && (!canDemo() || (s.stage == Stage::Live) != (demoStart_ == Stage::Live) ||
                  (s.stage == Stage::Empty) != (demoStart_ == Stage::Empty)))
        exitDemo();
    if (!waiting_ && !demo_) {
        if (page_ == Screen::Phone && !canReceiveVin()) {
            vin_ = s.vin;
            go(s.known || s.stage == Stage::Live ? Screen::Home
               : busy(s.stage)                   ? Screen::Progress
                                                 : Screen::Trouble);
        }
        if (wantsPhone() && phoneStage_ != PhoneStage::Received) {
            int seconds = std::max(0, 120 - int((now - lastChange_) / 1000));
            if (phoneSeconds_ != seconds) {
                phoneSeconds_ = seconds;
                dirty_ = true;
            }
            if (!seconds) {
                phoneCode_ = {};
                phoneStage_ = PhoneStage::Expired;
            }
        }
        if (s.stage == Stage::Empty && page_ != Screen::Welcome && page_ != Screen::Vin &&
            page_ != Screen::Phone && page_ != Screen::Confirm) {
            vin_.clear();
            go(Screen::Welcome);
        } else if (page_ == Screen::Progress || page_ == Screen::Trouble) {
            if (s.stage == Stage::Live)
                go(Screen::Done);
            else if (busy(s.stage) && page_ != Screen::Progress)
                go(Screen::Progress);
            else if (!busy(s.stage) && page_ == Screen::Progress)
                go(Screen::Trouble);
        }
        if (page_ == Screen::Preview && (s.stage != Stage::Live || s.drive.gear != 'P'))
            go(Screen::Home);
        if (page_ == Screen::Done && now - lastChange_ > 2400)
            go(Screen::Home);
        if (editingColor() && s.stage != Stage::Live)
            go(Screen::Home);
        if (moving(s) && page_ != Screen::Home && !editingColor())
            go(Screen::Home);
    }
    if (editingColor() && now - lastTouch_ >= (moving(s) && !demo_ ? 12000 : 60000))
        go(Screen::Home);
    if (page_ == Screen::StylePreview && !demo_ && !parkedForDemo())
        go(Screen::Home);
    if (page_ == Screen::Preview && now - lastChange_ >= 16000)
        go(Screen::Motion);
    // Low-power checks and reconnects during standby must
    // neither wake the display nor restart its timer. Ordinary BLE loss alone
    // never starts this state.
    const bool sleeping = s.known && (s.stage == Stage::Sleeping || s.stage == Stage::Standby ||
                                      (sleeping_ && (s.stage == Stage::Scanning || s.stage == Stage::Gatt ||
                                                     s.stage == Stage::Verifying || s.stage == Stage::Retry)));
    if (sleeping != sleeping_) {
        sleeping_ = sleeping;
        lastTouch_ = now;
        if (!sleeping && s.stage == Stage::Live) {
            manualOff_ = false; // A new trip after confirmed standby wakes the dial.
            go(Screen::Home);
        }
        dirty_ = true;
    }
    clock.sync(s.vehicleUtc, now);
    if (overrideLight_ >= 0 && (!plan.automatic || plan.band(clock.minutes(now)) != overrideBand_)) {
        overrideLight_ = -1;
        dirty_ = true;
    }
    if (lightUntil_ && (now >= lightUntil_ || showingClock())) {
        lightUntil_ = 0;
        dragLight_ = -1;
        dirty_ = true;
    }
    const bool expired =
        ((sleeping_ && !demo_) || page_ == Screen::ClockPreview) && now - lastTouch_ >= clock.timeout * 60000LL;
    if (expired && page_ != Screen::Home && page_ != Screen::ClockPreview)
        go(Screen::Home);
    if ((expired || manualOff_) != asleep_) {
        asleep_ = expired || manualOff_;
        dirty_ = true;
    }
    if (!asleep_ && (showingClock() || page_ == Screen::Clock || page_ == Screen::Light)) {
        const auto minute = clock.minutes(now);
        if (minute != minute_)
            dirty_ = true;
        minute_ = minute;
    }
    bool idle =
        page_ == Screen::Home && !demo_ && !moving(s) && (s.stage != Stage::Live || s.drive.gear == 'P');
    if (!idle && !editingColor() && (!sleeping_ || demo_) && page_ != Screen::ClockPreview)
        lastTouch_ = now;
    dim_ = idle && !sleeping_ && now - lastTouch_ > 90000;
    if (!demo_ && s.stage != Stage::Live)
        animation_ = {};
    if (animation_.bandsLeft || animation_.fading || (animation_.floating && !dim_))
        dirty_ = true;
    return dirty_;
}
void Ui::zone(int x, int y, int w, int h, int code) {
#ifndef ESP_PLATFORM
    assert(count_ < 26);
    for (int i = 0; i < count_; i++) {
        const auto &z = zones_[i];
        assert(x + w <= z.x || z.x + z.w <= x || y + h <= z.y || z.y + z.h <= y);
    }
#endif
    if (code && count_ < 26)
        zones_[count_++] = {x, y, w, h, code};
}
Request Ui::slideLight(int lift, LightSlide phase, int64_t now) {
    Request r;
    if (page_ != Screen::Home || showingClock() || asleep_ || waiting_ || phase == LightSlide::None)
        return r;
    now_ = lastTouch_ = now;
    if (phase == LightSlide::Cancel) {
        dragLight_ = -1;
        lightUntil_ = 0;
        dirty_ = true;
        return r;
    }
    dim_ = false;
    if (dragLight_ < 0)
        originLight_ = brightness();
    // Absolute displacement from contact start. A full-diameter stroke
    // spans the range. Drop the first 20 px to prevent a jump on recognition.
    const int delta = (std::max(0, std::abs(lift) - 20) + 2) / 4;
    int value = std::clamp(originLight_ + (lift < 0 ? -delta : delta), 10, 100);
    dirty_ |= dragLight_ != value;
    dragLight_ = value;
    lightUntil_ = now + 5000; // Recover even if the controller loses the lift.
    if (phase == LightSlide::Commit) {
        dragLight_ = -1;
        lightUntil_ = now + 1100;
        if (plan.automatic) {
            overrideLight_ = value;
            overrideBand_ = plan.band(clock.minutes(now));
        } else if (light_ != value) {
            light_ = r.light = value;
            if (!demo_)
                r.op = Op::Light;
        }
    }
    return r;
}
void Ui::customize(int64_t now) {
    if (face_ == speedFace || (page_ != Screen::Home && page_ != Screen::Settings) || waiting_ || asleep_ ||
        (!demo_ && state_.stage != Stage::Live))
        return;
    now_ = lastTouch_ = now;
    dim_ = colorError_ = pendingColor_ = false;
    draftPalette_ = colors_[face_];
    part_ = face_ == retroFace && draftPalette_.needle != draftPalette_.accent ? 2 : 0;
    pickX_ = pickY_ = -1;
    go(Screen::Colors);
}
void Ui::colorSaved(bool ok) {
    if (!pendingColor_)
        return;
    pendingColor_ = false;
    if (ok) {
        colors_[face_] = draftPalette_;
        go(Screen::Home);
    } else {
        colorError_ = true;
        dirty_ = true;
    }
}
void Ui::sideKey(SideKey key, int64_t now) {
    if (key == SideKey::Power) {
        now_ = lastTouch_ = now;
        if (editingColor()) go(Screen::Home);
        manualOff_ = !asleep_;
        asleep_ = manualOff_;
        dim_ = false;
        dragLight_ = -1;
        lightUntil_ = 0;
        dirty_ = true;
    } else if (key == SideKey::Hud && onDial()) {
        hud_ = !hud_;
        now_ = lastTouch_ = now;
        dim_ = false;
        dragLight_ = -1;
        lightUntil_ = 0;
        animation_ = {};
        dirty_ = true;
    } else if (key == SideKey::Next && onDial()) {
        // Match a left swipe, even if the parked screen has dimmed.
        dim_ = false;
        touch(0, 0, now, 1);
    }
}
Request Ui::touch(int x, int y, int64_t now, int swipe) {
    Request r;
    now_ = lastTouch_ = now;
    if (dim_ || asleep_) {
        asleep_ = manualOff_ = false;
        dim_ = false;
        dirty_ = true;
        return r;
    }
    if (swipe) {
        if (page_ == Screen::Home && !waiting_ && (demo_ || state_.stage == Stage::Live))
            selectFace((face_ + shelf().size() + (swipe > 0 ? 1 : -1)) % shelf().size());
        return r;
    }
    // Keep local face and energy choices independent of menu access.
    if (!waiting_ && energyAt(x, y)) {
        rangeMode_ = !rangeMode_;
        dirty_ = true;
        return r;
    }
    if (waiting_ || (!demo_ && moving(state_) && !editingColor()))
        return r;
    if (demo_ && page_ == Screen::Home && demoTarget_.contains(x, y)) {
        nextDemo();
        return r;
    }
    int code = 0;
    for (int i = 0; i < count_; i++) {
        const auto &z = zones_[i];
        if (x >= z.x && y >= z.y && x < z.x + z.w && y < z.y + z.h) {
            code = z.code;
            break;
        }
    }
    if (!code)
        return r;
    dirty_ = true;
    if (editingColor()) {
        colorError_ = false;
        if (page_ == Screen::ColorPreview)
            go(Screen::Colors);
        else if (code == Back)
            go(Screen::Home);
        else if (code == PreviewColor)
            go(Screen::ColorPreview);
        else if (code == ApplyColor) {
            if (demo_ || draftPalette_ == colors_[face_]) {
                colors_[face_] = draftPalette_;
                go(Screen::Home);
            } else {
                pendingColor_ = true; // The device or simulator acknowledges the write synchronously.
            }
        } else if (code >= SelectInk && code < SelectInk + int(std::size(inks_))) {
            part_ = code - SelectInk;
            pickX_ = pickY_ = -1;
        } else if (code == OriginalColor) {
            pickX_ = pickY_ = -1;
            draftPalette_ = {};
            part_ = 0;
        } else if (code == ChooseColor || (code >= Swatch && code < Swatch + 8)) {
            pickX_ = code == ChooseColor ? x : -1;
            pickY_ = code == ChooseColor ? y : -1;
            const auto chosen = code == ChooseColor ? picker::color(x, y) : picker::presets[code - Swatch];
            draftPalette_.*inks_[part_] = chosen;
            if (part_ == 0)
                draftPalette_.needle = chosen;
        }
        return r;
    }
    if (code >= Key) {
        if (vin_.size() < 17)
            vin_ += char(code - Key);
    } else if (code == EditColor) {
        customize(now);
    } else if (code == ToggleMatrix) {
        setMatrixGravity(!matrixGravity_);
    } else if (code >= Swing) {
        mount_.swing = uint8_t(code - Swing);
    } else if (code >= EditBand) {
        int k = code - EditBand;
        draftPlan_.step(k / 4, (k % 4) >= 2, k % 2 ? 1 : -1);
    } else if (code >= SetLight) {
        plan.automatic = 0;
        overrideLight_ = -1;
        light_ = lightLevels[code - SetLight];
        if (!demo_)
            r.op = Op::Light;
        r.light = light_;
    } else if (code >= SetTab)
        tab_ = code - SetTab;
    else if (code >= EditTime) {
        int k = code - EditTime;
        edit_.step(k / 2, k % 2 ? 1 : -1);
    } else if (code >= SetTimeout)
        clock.setTimeout(DialClock::choices[code - SetTimeout]);
    else
        switch (code) {
        case Del: {
            if (!vin_.empty()) {
                vin_.pop_back();
            }
            break;
        }
        case GoVin:
            openVin();
            break;
        case ManualVin:
            fromPhone_ = false;
            go(Screen::Vin);
            break;
        case Next: {
            if (page_ == Screen::Trouble || page_ == Screen::Link) {
                vin_ = state_.vin;
                if (state_.hasKey)
                    fromPhone_ = false;
            }
            if (validVIN(vin_.c_str())) {
                go(Screen::Confirm);
            }
            break;
        }
        case Edit:
            if (fromPhone_ || page_ != Screen::Confirm)
                openVin();
            else
                go(Screen::Vin);
            break;
        case Demo:
            if (demo_ || !canDemo())
                break;
            demoStart_ = state_.stage;
            demo_ = true;
            scene_ = 0;
            rideMs_ = 0;
            previewEffect_ = {};
            restoreClock_ = clock;
            restorePlan_ = plan;
            restoreLight_ = light_;
            restoreOverride_ = overrideLight_;
            restoreBand_ = overrideBand_;
            restoreRange_ = rangeMode_;
            restoreHud_ = hud_;
            restore_ = prefs_;
            restoreMount_ = mount_;
            restoreGravity_ = matrixGravity_;
            restoreFace_ = face_;
            restoreColors_ = colors_;
            prefs_ = {};
            mount_.swing = 2;
            go(Screen::Home);
            break;
        case Exit:
            exitDemo();
            break;
        case Pair:
            if (validVIN(vin_.c_str()) && (!state_.hasKey || vin_ == state_.vin)) {
                r.op = Op::Pair;
                std::memcpy(r.vin, vin_.c_str(), 18);
                waiting_ = true;
                go(Screen::Progress);
            }
            break;
        case Stop:
            r.op = Op::Stop;
            waiting_ = true;
            go(Screen::Link);
            break;
        case Retry:
            r.op = Op::Retry;
            waiting_ = true;
            go(Screen::Progress);
            break;
        case Erase:
            r.op = Op::Forget;
            waiting_ = true;
            go(Screen::Link);
            break;
        case Forget:
            go(Screen::Forget);
            break;
        case Link:
            go(Screen::Link);
            break;
        case Open:
            go(Screen::Menu);
            break;
        case Home:
            go(Screen::Home);
            break;
        case Light:
            go(Screen::Light);
            break;
        case ToggleAuto:
            plan.automatic ^= 1;
            overrideLight_ = -1;
            break;
        case ShowSchedule:
            draftPlan_ = plan;
            go(Screen::Schedule);
            break;
        case SaveSchedule:
            plan = draftPlan_;
            overrideLight_ = -1;
            plan.automatic = 1;
            go(Screen::Light);
            break;
        case ClockPage:
            go(Screen::Clock);
            break;
        case PreviewClock:
            go(Screen::ClockPreview);
            break;
        case AdjustPage:
            edit_ = clock.minutes(now) < 0 ? Calendar{} : Calendar::fromMinutes(clock.minutes(now));
            go(Screen::Adjust);
            break;
        case SaveTime:
            clock.adjust(edit_, now);
            go(Screen::Clock);
            break;
        case ClockAuto:
            clock.manual = false;
            clock.offset = clock.autoOffset;
            break;
        case MotionPage:
            go(Screen::Motion);
            break;
        case ToggleLevel:
            mount_.level = !mount_.level;
            break;
        case AlignPage:
            calibrated_ = false;
            go(Screen::Align);
            break;
        case Calibrate:
            if (canCalibrate()) {
                mount_.bias = reading_.zero;
                calibrated_ = true;
            }
            break;
        case Turn90:
            mount_.quarter = (mount_.quarter + 1) % 4;
            break;
        case Mirror:
            mount_.mirror = !mount_.mirror;
            break;
        case ResetMount:
            mount_.bias = {};
            mount_.quarter = mount_.mirror = 0;
            calibrated_ = false;
            break;
        case Preview:
            if (mount_.swing && (demo_ || (state_.stage == Stage::Live && state_.drive.gear == 'P')))
                go(Screen::Preview);
            break;
        case StylesPage:
            candidate_ = face_;
            go(Screen::Styles);
            break;
        case PrevFace:
        case NextFace:
            candidate_ = (candidate_ + shelf().size() + (code == NextFace ? 1 : -1)) % shelf().size();
            break;
        case LookFace:
            if (demo_ || parkedForDemo())
                go(Screen::StylePreview);
            break;
        case UseFace:
            if (demo_ || parkedForDemo()) {
                selectFace(candidate_);
                go(Screen::Home);
            }
            break;
        case Config:
            go(Screen::Settings);
            break;
        case NextScene:
            nextDemo();
            go(Screen::Home);
            break;
        case ResumeDrive:
            scene_ = 0;
            rideMs_ = 0;
            previewEffect_ = {};
            go(Screen::Home);
            break;
        case Back:
            if (page_ == Screen::Schedule)
                go(Screen::Light);
            else if (page_ == Screen::Adjust || page_ == Screen::ClockPreview)
                go(Screen::Clock);
            else if (page_ == Screen::StylePreview)
                go(Screen::Styles);
            else if (page_ == Screen::Styles)
                go(Screen::Settings);
            else if (page_ == Screen::Preview || page_ == Screen::Align)
                go(Screen::Motion);
            else if (page_ == Screen::Motion)
                go(Screen::Settings);
            else if (page_ == Screen::Phone || page_ == Screen::Vin)
                go(state_.vin[0] ? Screen::Link : Screen::Welcome);
            else if (page_ == Screen::Confirm)
                go(state_.vin[0] ? Screen::Link : Screen::Vin);
            else if (page_ == Screen::Link)
                go(state_.known ? Screen::Menu : Screen::Trouble);
            else if (page_ == Screen::Forget)
                go(Screen::Link);
            else
                go(Screen::Menu);
            break;
        }
    return r;
}
Ui::Readout Ui::readout() const {
    auto s = demo_ ? sample(scene_) : state_;
    if (demo_ && !scene_) s.drive.speed = driveAt(rideMs_).speed;
    return {face_, s.drive.speed, s.battery.soc, rangeMode_ ? s.battery.km : missing,
            lightUntil_ ? brightness() : -1, s.drive.gear, demo_, rangeMode_, palette(face_)};
}
// After a full paint the panel itself retains the test face. Only use
// this shortcut while its transform, touch zones and demo label stay put.
bool Ui::takeSpeedDelta(speed::Delta &out) {
    if (face_ != speedFace || !onDial() || !animation_.cached || animation_.lastDemo != demo_)
        return false;
    const int value =
        demo_ ? (scene_ ? sample(scene_).drive.speed : driveAt(rideMs_).speed) : state_.drive.speed;
    out = {speed::Reading::from(animation_.current), speed::Reading::from(value)};
    if (!out.before.count || !out.after.count) {
        out = {};
        return false; // The "--" placeholder has a different advance.
    }
    animation_.current = value;
    dirty_ = false;
    return true;
}
bool Ui::render(uint16_t *buf, int stride, Pose pose, bool projectLevel, HaloFrame haloFrame) {
    count_ = 0;
    dirty_ = false;
    demoTarget_ = {};
    energyArea_ = {};
    Paint g(buf, stride, pose.tiltX, pose.tiltY);
    if (asleep_) {
        g.rect(0, 0, diameter, diameter, 0, black);
        return false;
    }
    animation_.partial = false;
    g.haloFrame = haloFrame;
    g.incremental = projectLevel && (!pose.level || digitsOnly() || face_ == jadeFace) && page_ == Screen::Home;
    if (projectLevel)
        g.level = pose.level;
    if (face_ == matrixFace && !digitsOnly()) {
        g.tiltX = g.tiltY = 0;
        g.incremental = false;
    }
    auto s = demo_ ? sample(page_ == Screen::Home || editingColor() ? scene_ : 0) : state_;
    // A live dial owns its whole surface. In particular Halo already replaces
    // every visible pixel, so an extra 434 kB clear would just evict the display cache.
    if (page_ != Screen::StylePreview && page_ != Screen::Preview && page_ != Screen::ColorPreview &&
        !(page_ == Screen::Home && s.stage == Stage::Live))
        g.rect(0, 0, diameter, diameter, 0, black);
    if (demo_ && !scene_) {
        const auto car = driveAt(rideMs_);
        s.drive.speed = car.speed;
    }
    auto head = [&](const string &title, const string &cap) {
        g.label(233, 55, cap, 18, mint, 1);
        g.label(233, 103, title, 30, snow);
    };
    auto button = [&](int cx, int cy, int w, int h, const string &name, int code, uint16_t fill = slab,
                      int font = 24) {
        g.rect(cx - w / 2, cy - h / 2, w, h, std::min(24, h / 2), fill);
        g.label(cx, cy - 1, name, font, code == 0 ? grey : fill == mint || fill == coral ? black : snow);
        zone(cx - w / 2, cy - h / 2, w, h, code);
    };
    auto foot = [&](const string &name, int code) {
        g.label(233, 392, name, 24, grey);
        zone(137, 364, 192, 57, code);
    };
    auto steps = [&](int n) {
        for (int i = 0; i < 3; i++)
            g.rect(190 + 31 * i, 47, 24, 5, 2, i < n ? mint : line);
    };
    auto txt = [&](int y, const string &t, uint16_t c = grey, int sz = 24) { g.label(233, y, t, sz, c); };
    auto pad = [](int v) { return (v < 10 ? "0" : "") + num(v); };
    auto current = [&]() {
        auto t = clock.minutes(now_);
        auto c = Calendar::fromMinutes(std::max<int64_t>(0, t));
        return t < 0 ? string("--:--") : pad(c.hour) + ":" + pad(c.minute);
    };
    string tail = s.vin[0] ? "VIN   •••  " + string(s.vin + 11) : "尚未保存车辆";
    switch (page_) {
    case Screen::Welcome:
        for (int j = 0; j < 4; j++)
            g.rect(194 + 21 * j, 95 - 10 * j, 12, 17 + 10 * j, 6, mint);
        txt(164, "连接你的特斯拉", snow, 30);
        txt(213, "停车挂 P 挡，保持车辆唤醒");
        txt(250, "准备好钥匙卡和车架号");
        button(233, 321, 270, 64, "开始连接", GoVin, mint);
        button(233, 392, 224, 52, "演示模式", Demo, deep);
        break;
    case Screen::Phone: {
        const bool scan = phoneStage_ == PhoneStage::Scan;
        if (scan) {
            txt(49, "手机扫码连接", snow, 30);
            // Four white modules on all sides, integer pixels, no antialiasing.
            constexpr int cell = 6, box = (PhoneCode::side + 8) * cell;
            constexpr int left = (diameter - box) / 2, top = 80;
            g.rect(left, top, box, box, 10, 0xffff);
            for (int y = 0; y < PhoneCode::side; ++y)
                for (int x = 0; x < PhoneCode::side; ++x)
                    if (phoneCode_.dark(x, y))
                        g.rect(left + (4 + x) * cell, top + (4 + y) * cell, cell, cell, 0, black);
            txt(349, "相机扫码加入热点  " + num(phoneSeconds_, " s"), grey, 18);
        } else if (phoneStage_ == PhoneStage::Connected) {
            head("在手机上粘贴 VIN", "手机已连接");
            txt(166, "未弹出页面？浏览器打开", grey, 18);
            txt(215, "http://192.168.4.1", mint, 30);
            txt(277, "发送后在圆屏确认", snow);
            txt(327, "热点剩余  " + num(phoneSeconds_, " s"), grey, 18);
        } else if (phoneStage_ == PhoneStage::Received) {
            txt(207, "已收到车架号", mint, 30);
            txt(260, "正在关闭热点", grey);
            break;
        } else if (phoneStage_ == PhoneStage::Start) {
            txt(211, "正在开启临时热点", snow);
        } else {
            head(phoneStage_ == PhoneStage::Expired ? "二维码已过期" : "热点开启失败", "手机录入");
            txt(177, "可重新扫码或手动输入");
            button(233, 265, 240, 62, "重新生成", GoVin, mint);
        }
        button(166, 394, 106, 49, "返回", Back, slab, 18);
        button(294, 394, 136, 49, "手动输入", ManualVin, deep, 18);
    } break;
    case Screen::Vin: {
        txt(44, "输入 VIN    " + std::to_string(vin_.size()) + "/17", grey, 18);
        txt(88, vin_.empty() ? "车架号在车机「软件」页" : vin_, vin_.empty() ? grey : snow,
            vin_.empty() ? 18 : 24);
        const char *tabs[] = {"123", "A-M", "N-Z"};
        for (int i = 0; i < 3; ++i)
            button(125 + i * 108, 137, 102, 44, tabs[i], SetTab + i, i == tab_ ? mint : slab);
        for (int i = 0; keys[tab_][i]; ++i) {
            char c = keys[tab_][i];
            button(98 + (i % 4) * 90, 198 + i / 4 * 62, 82, 55, string(1, c), vin_.size() < 17 ? Key + c : 0,
                   slab, 30);
        }
        if (tab_ == 0)
            button(278, 322, 82, 55, "A-M", SetTab + 1, deep, 18);
        if (tab_ != 1)
            button(368, 322, 82, 55, tab_ == 0 ? "N-Z" : "123", tab_ == 0 ? SetTab + 2 : SetTab, deep, 18);
        button(136, 387, 69, 49, "返回", Back, slab, 18);
        button(216, 387, 76, 49, "退格", vin_.empty() ? 0 : Del, slab, 18);
        bool valid = validVIN(vin_.c_str());
        button(314, 387, 105, 49, "下一步", valid ? Next : 0, valid ? mint : slab, 18);
    } break;
    case Screen::Confirm:
        steps(2);
        txt(86, "核对车架号后六位", snow, 24);
        txt(142, vin_.substr(11), mint, 52);
        txt(192, vin_, snow, 24);
        txt(238, "仅申请车辆监测权限", grey, 18);
        txt(265, "发送后按车机提示刷钥匙卡", grey, 18);
        button(233, 321, 268, 64, "发送配对申请", Pair, mint);
        foot(state_.hasKey ? "返回" : fromPhone_ ? "重新扫码" : "修改车架号", state_.hasKey ? Back : Edit);
        break;
    case Screen::Progress: {
        bool card = !waiting_ && s.stage == Stage::Card;
        steps(3);
        txt(101, waiting_ ? "准备连接" : s.retrying ? "正在重试连接" : status(s.stage), snow, 30);
        txt(154, tail, grey, 18);
        if (card) {
            txt(208, "将钥匙卡放在车内读卡区", snow);
            txt(250, "按车机提示确认添加");
        } else if (!waiting_ && s.stage == Stage::Verifying) {
            txt(210, "正在读取加密车辆数据", snow);
            txt(251, "请保持车辆唤醒");
        } else if (!waiting_ && (s.stage == Stage::Gatt || s.ble.step == BleStep::Unavailable)) {
            txt(211, bleStep(s.ble.step), snow);
            txt(250, "请保持车辆唤醒", grey, 18);
        } else {
            txt(211, "请留在车内并挂 P 挡", snow);
            txt(250, "无需打开车机媒体蓝牙", grey, 18);
        }
        if (s.seconds > 0 && !waiting_)
            txt(313, std::to_string(s.seconds) + " s", mint, 30);
        foot("停止连接", Stop);
    } break;
    case Screen::Done:
        head("连接成功", tail);
        txt(201, "已收到车辆数据", mint, 30);
        txt(257, "停车后轻触表盘打开菜单", grey, 18);
        button(233, 333, 242, 60, "进入表盘", Home, mint);
        break;
    case Screen::Trouble: {
        const bool transport = s.stage == Stage::Transport;
        head(transport && s.ble.step == BleStep::Unavailable ? "车辆暂不可连接"
             : transport && s.ble.disconnected               ? "蓝牙已断开"
                                                             : status(s.stage),
             tail);
        string a = "请靠近车辆并保持唤醒", b = "确认车辆支持低功耗蓝牙钥匙";
        switch (s.stage) {
        case Stage::Transport:
            if (s.ble.step == BleStep::Unavailable) {
                a = "车辆暂未接受新连接";
                b = "可暂停其他读车设备后重试";
            } else {
                a = bleDetail(s.ble);
                b = s.hasKey ? "若已刷卡，请先重新验证" : "请在车内挂 P 挡，保持车辆唤醒";
            }
            break;
        case Stage::NotFound:
            a = "核对车架号并靠近车辆";
            b = "请在车内挂 P 挡并唤醒中控屏";
            break;
        case Stage::Denied:
        case Stage::NoKey:
            a = "请检查车机的钥匙列表";
            b = "先验证已有钥匙，未添加再申请";
            break;
        case Stage::NoData:
            a = "当前未能验证读取权限";
            b = "请检查车辆是否支持监测钥匙";
            break;
        case Stage::Standby:
            a = "等待解锁";
            b = "表盘不会发送唤醒指令";
            break;
        case Stage::Sleeping:
            a = "请先在车内唤醒车辆";
            b = "表盘不会发送唤醒指令";
            break;
        case Stage::Storage:
        case Stage::Radio:
            a = "请重启设备再试";
            b = "若仍失败，请检查固件与硬件";
            break;
        case Stage::Stopped:
            a = "本机已停止连接";
            b = "如已刷卡，可先验证已有钥匙";
            break;
        default:
            break;
        }
        txt(173, a, snow);
        txt(220, b, grey, 18);
        if (s.vin[0]) {
            button(233, 277, 252, 52, s.hasKey ? "重新验证" : "重新连接", s.hasKey ? Retry : Next, mint);
            foot("连接设置", Link);
        } else
            txt(277, "需要重启", amber);
        if (canDemo())
            button(233, 334, 242, 46, "演示模式", Demo, deep);
    } break;
    case Screen::ClockPreview:
    case Screen::Home: {
        if (showingClock()) {
            const bool preview = page_ == Screen::ClockPreview;
            const auto t = clock.minutes(now_);
            const int shift = t < 0 ? 0 : int(t % 5 - 2) * 2;
            const auto accent = rgb(0x83ded6);
            g.arc(217, 2, 0, 360, rgb(0x172a2e));
            if (t >= 0)
                g.arc(217, 3, 0, int(t % 60 + 1) * 6, accent);
            g.rect(213, 53 + shift, 40, 40, 20, accent);
            g.rect(224, 47 + shift, 36, 36, 18, black);
            txt(122 + shift, preview ? "休眠预览" : s.stage == Stage::Sleeping ? "车辆休眠中" : "等待解锁",
                accent, 18);
            g.label(233, 211 + shift, current(), 112, snow, 1);
            if (t >= 0) {
                auto c = Calendar::fromMinutes(t);
                const char *week[] = {"周三", "周四", "周五", "周六", "周日", "周一", "周二"};
                txt(307 + shift,
                    num(c.year) + " / " + pad(c.month) + " / " + pad(c.day) + "    " + week[t / 1440 % 7],
                    accent, 24);
            } else
                txt(307, "请在菜单设置时间", amber, 24);
            txt(379, preview ? "轻触返回" : "轻触打开菜单", grey, 18);
            zone(0, 0, 466, 466, preview ? Back : Open);
            break;
        }
        if (s.stage == Stage::Live) {
            animation_.lightBadge = lightUntil_ != 0;
            energyArea_ = drawDrive(g, s, face_, demo_, rangeMode_, &animation_, now_, palette(face_));
            if (demo_)
                demoTarget_ = face_ == speedFace           ? EnergyArea{76, 52, 25, 233}
                              : face_ == retroFace         ? EnergyArea{296, 54, 20, 233}
                              : face_ == matrixFace        ? EnergyArea{83, 50, 25, 233}
                              : shelf().at(face_).motion() ? EnergyArea{127, 44, 24, 349}
                              : g.projected                ? EnergyArea{113, 57, 26, 233}
                                                           : EnergyArea{66, 52, 35, 337};
        } else {
            txt(72, status(s.stage), amber);
            txt(190, "--", grey, 232);
            txt(297, "等待车辆数据", grey, 18);
            txt(407, "轻触打开菜单", grey, 18);
            if (canDemo()) {
                button(233, 350, 240, 54, "演示模式", Demo, mint);
                zone(0, 0, 466, 323, Open);
                zone(0, 323, 113, 54, Open);
                zone(353, 323, 113, 54, Open);
                zone(0, 377, 466, 89, Open);
                break;
            }
        }
        zone(0, 0, 466, 466, Open);
    } break;
    case Screen::Menu:
        if (demo_) {
            txt(40, "演示模式", amber, 18);
            button(233, 84, 210, 48, scene_ ? "自动演示" : "切换场景", scene_ ? ResumeDrive : NextScene, deep);
            button(233, 174, 322, 62, "屏幕亮度", Light);
            button(233, 236, 322, 48, "时间与休眠", ClockPage);
        } else {
            txt(48, status(s.stage), mint, 18);
            txt(88, "表盘菜单", snow, 30);
            const bool enabled = canDemo();
            button(233, 158, 322, 56, enabled ? "演示模式" : "演示模式 · 请停车挂 P 挡", enabled ? Demo : 0,
                   enabled ? mint : slab, enabled ? 24 : 18);
            button(150, 228, 156, 56, "屏幕亮度", Light);
            button(316, 228, 156, 56, "时间与休眠", ClockPage);
        }
        button(150, 298, 156, 62, demo_ ? "退出演示" : "车辆连接", demo_ ? Exit : Link, deep);
        button(316, 298, 156, 62, "表盘设置", Config, deep);
        foot("返回表盘", Home);
        break;
    case Screen::Settings:
        head("表盘设置", demo_ ? "演示模式" : "停车设置");
        if (face_ != speedFace && (demo_ || s.stage == Stage::Live))
            button(233, 183, 300, 58, displayName(face_) + "  ·  配色", EditColor, slab);
        else
            txt(179, "当前表盘   " + displayName(face_), mint, 24);
        button(157, 276, 158, 54, fixedFace(face_) ? "固定方向" : "回正与倾斜", MotionPage, deep);
        button(320, 276, 156, 54, "切换表盘", StylesPage, mint);
        if (demo_) {
            txt(345, "下一个演示", mint, 18);
            zone(141, 327, 184, 36, NextScene);
        } else if (canDemo()) {
            txt(345, "演示模式  >", mint, 18);
            zone(141, 327, 184, 36, Demo);
        }
        foot("返回菜单", Back);
        break;
    case Screen::Colors: {
        using namespace picker;
        const bool rainbow = face_ == haloFace ||
                             (shelf().at(face_).motion() && shelf().at(face_).spec().stops > 1);
        const bool split = face_ == retroFace;
        const auto selected = draftColor();
        txt(split ? 24 : 41, colorError_ ? "未保存 · 请重试" : displayName(face_) + (demo_ ? " · 演示" : " · 配色"),
            colorError_ || demo_ ? amber : grey, 18);
        g.label(split ? 147 : 124, split ? 60 : 94, string(1, s.drive.gear), 30, s.drive.gear == 'R' ? amber : mint);
        txt(split ? 58 : 92, num(s.drive.speed), snow, split ? 40 : 70);
        g.label(split ? 318 : 350, split ? 62 : 100, "km/h", 18, grey);
        if (split) {
            constexpr const char *labels[] = {"联动", "外圈", "内圈", "指针", "数字"};
            static_assert(std::size(labels) == std::size(inks_));
            for (int i = 0; i < int(std::size(inks_)); ++i)
                button(93 + 70 * i, 109, 66, 42, labels[i], SelectInk + i, part_ == i ? mint : slab, 18);
        }
        // One column per hue, with lighter tints towards the lower edge.
        for (int row = 0; row < height; ++row) {
            auto *dst = buf + (top + row) * stride + left;
            for (int col = 0; col < width; ++col)
                dst[col] = rgb(picker::color(left + col, top + row));
        }
        zone(left, top, width, height, ChooseColor);
        if (pickX_ >= 0) {
            g.rect(pickX_-11, pickY_-11, 22, 22, 11, black);
            g.rect(pickX_-9, pickY_-9, 18, 18, 9, snow);
            g.rect(pickX_-6, pickY_-6, 12, 12, 6, rgb(selected));
        }
        for (int i = 0; i < 8; ++i) {
            int x = 65 + i * 48;
            if (selected == presets[i]) {
                g.rect(x-22, 237, 44, 44, 22, snow);
                g.rect(x-19, 240, 38, 38, 19, black);
            }
            g.rect(x-16, 243, 32, 32, 16, rgb(presets[i]));
            zone(x-24, 234, 48, 50, Swatch+i);
        }
        button(150, 318, 154, 48, rainbow ? "随速变色" : "默认配色", OriginalColor,
               draftPalette_ == FaceColors{} ? mint : slab, 24);
        if (selected) {
            char hex[8];
            std::snprintf(hex, sizeof hex, "#%06X", unsigned(selected & 0xffffff));
            g.rect(251, 305, 26, 26, 13, rgb(selected));
            g.label(337, 318, hex, 18, snow);
        } else
            g.label(309, 318, "点选颜色", 18, grey);
        button(133, 382, 92, 54, "取消", Back);
        button(233, 382, 92, 54, "预览", PreviewColor, deep);
        button(333, 382, 92, 54, demo_ ? "试用" : "保存", ApplyColor, mint);
        break;
    }
    case Screen::ColorPreview: {
        const bool combined = face_ == matrixFace || face_ == retroFace;
        drawDrive(g, s, face_, demo_ && !combined, rangeMode_, &animation_, now_, draftPalette_);
        const int y = face_ == retroFace ? 296 : face_ == matrixFace ? 70 : 36;
        g.rect(147, y - 16, 172, 32, 15, slab);
        txt(y, demo_ && combined ? "演示 · 轻触返回" : "预览 · 轻触返回", snow, 18);
        zone(0, 0, diameter, diameter, Back);
    } break;
    case Screen::Styles: {
        auto &f = shelf().at(candidate_);
        auto accent = f.motion() ? rgb(f.spec().colors[0].color) : rgb(f.find(GearLayer)->color);
        const bool enabled = demo_ || parkedForDemo();
        txt(50,
            faceUnsaved_ ? "未保存 · 本次有效"
            : demo_      ? "演示 · 退出后还原"
            : enabled    ? "表盘库"
                         : "请停车挂 P 挡",
            enabled && !faceUnsaved_ ? mint : amber, 18);
        txt(91, num(candidate_ + 1) + "  /  " + num(shelf().size()), grey, 18);
        button(72, 173, 68, 70, "<", PrevFace, slab, 30);
        button(394, 173, 68, 70, ">", NextFace, slab, 30);
        txt(155, displayName(candidate_), accent, 30);
        txt(197,
            (candidate_ == face_     ? string("已使用")
             : candidate_ < builtins ? string("内置")
                                     : string("自定义")) +
                "   v" + num(f.revision),
            grey, 18);
        button(150, 257, 151, 55, "预览", enabled ? LookFace : 0);
        button(316, 257, 151, 55, "使用", enabled ? UseFace : 0, enabled ? mint : slab);
        if (demo_)
            txt(326, "退出演示后还原", grey, 18);
        foot("返回设置", Back);
    } break;
    case Screen::StylePreview:
        energyArea_ = drawDrive(g, sample(0), candidate_, false, rangeMode_, &animation_, now_, palette(candidate_));
        if (candidate_ == retroFace) {
            g.rect(117, 282, 232, 28, 8, black);
            txt(296, "模拟预览  ·  轻触返回", amber, 18);
        } else if (candidate_ == matrixFace || candidate_ == speedFace) {
            txt(83, "模拟预览  ·  轻触返回", amber, 18);
        } else if (shelf().at(candidate_).motion()) {
            g.rect(122, 27, 222, 27, 8, black);
            txt(40, "模拟预览  ·  轻触返回", amber, 18);
        } else {
            g.rect(117, 317, 232, 28, 8, black);
            txt(333, "模拟预览  ·  轻触返回", amber, 18);
        }
        zone(0, 0, 466, 466, Back);
        break;
    case Screen::Motion:
    case Screen::Align: {
        if (fixedFace(face_) && page_ == Screen::Motion) {
            head("固定方向", displayName(face_));
            txt(165, "自动回正与倾斜已关闭", grey, 24);
            button(233, 236, 238, 58, "顺转 90°", Turn90, mint);
            txt(302, "方向偏移  " + num(mount_.quarter * 90, "°"), grey, 24);
            foot("返回设置", Back);
            break;
        }
        bool align = page_ == Screen::Align;
        bool valid = reading_.fresh(now_);
        bool parked = demo_ || (s.stage == Stage::Live && s.drive.gear == 'P');
        string cap = !available_                ? "画面缓存不足"
                     : unsaved_ && !demo_       ? "未保存 · 本次有效"
                     : !valid                   ? "传感器未就绪"
                     : !reading_.upright        ? "请竖起屏幕"
                     : demo_                    ? "演示 · 退出后还原"
                     : !parked                  ? "请停车挂 P 挡"
                     : align && calibrated_     ? "已完成静止校准"
                     : align && !reading_.still ? "请保持静止"
                                                : "六轴传感器正常";
        txt(48, cap, (!available_ || !valid || (!demo_ && unsaved_)) ? amber : mint, 18);
        txt(90, align ? "方向与校准" : "回正与倾斜", snow, 30);
        if (align) {
            button(233, 147, 288, 53, "静止校准", canCalibrate() ? Calibrate : 0, canCalibrate() ? mint : slab);
            txt(193, calibrated_ ? "已记录陀螺仪零偏" : "固定仪表，静止一秒后校准", calibrated_ ? mint : grey,
                18);
            button(148, 243, 167, 54, "顺转 90°", Turn90);
            button(318, 243, 157, 54, mount_.mirror ? "转向  反向" : "转向  正常", Mirror);
            button(233, 312, 248, 51, "恢复默认方向", ResetMount, deep);
            txt(353, "方向偏移  " + num(mount_.quarter * 90, "°"), grey, 18);
            foot("返回", Back);
        } else {
            button(233, 149, 294, 55, mount_.level ? "自动回正     开" : "自动回正     关", ToggleLevel,
                   mount_.level ? mint : slab);
            const auto &active = shelf().at(face_);
            if (face_ == matrixFace)
                button(233, 205, 230, 40, matrixGravity_ ? "数字重力  >" : "整盘倾斜  >", ToggleMatrix, deep, 18);
            else
                txt(207, active.motion() && active.spec().digitsOnly ? "数字重力" : "3D 倾斜", grey, 24);
            const char *levels[] = {"关", "轻", "标准", "强"};
            for (int i = 0; i < 4; ++i)
                button(104 + 86 * i, 257, 78, 54, levels[i], Swing + i, i == mount_.swing ? mint : slab);
            button(152, 325, 151, 52, "方向校准", AlignPage, deep);
            button(314, 325, 151, 52, "模拟倾斜", mount_.swing && parked && available_ ? Preview : 0, deep);
            foot("返回设置", Back);
        }
    } break;
    case Screen::Preview: {
        energyArea_ = drawDrive(g, sample(0), face_, false, rangeMode_, &animation_, now_, palette(face_));
        if (shelf().at(face_).motion())
            g.rect(122, 27, 222, 27, 8, black);
        txt(face_ == retroFace ? 296 : face_ == matrixFace ? 83 : shelf().at(face_).motion() ? 40 : 333, "模拟倾斜  ·  轻触退出", amber, 18);
        zone(0, 0, 466, 466, Back);
    } break;
    case Screen::Link:
        head("车辆连接", tail);
        txt(153, s.ble.step != BleStep::None && !busy(s.stage) ? bleDetail(s.ble) : status(s.stage),
            s.stage == Stage::Live ? mint : grey);
        if (busy(s.stage)) {
            button(233, 237, 258, 56, "停止连接", Stop);
        } else {
            if (s.hasKey)
                button(233, 212, 250, 52, "重新连接", Retry, deep);
            if (!s.known)
                button(233, 274, 250, 52, s.hasKey ? "再次申请配对" : "核对车架号", s.hasKey ? Next : Edit);
            if (s.known && s.stage != Stage::Stopped)
                button(233, 274, 250, 52, "停止连接", Stop);
            button(233, 336, 240, 50, "解除本机绑定", Forget, slab, 18);
        }
        foot("返回", Back);
        break;
    case Screen::Forget:
        head("解除本机绑定", tail);
        txt(169, "将删除本机钥匙和车架号", snow);
        txt(217, "请同时在车机「车锁」中", grey);
        txt(253, "移除对应钥匙");
        button(233, 322, 242, 61, "确认删除", Erase, coral);
        foot("取消", Back);
        break;
    case Screen::Clock:
        txt(45, demo_ ? "演示 · 退出后还原" : "时间与休眠", mint, 18);
        txt(94, current(), snow, 40);
        button(150, 150, 156, 49, "设置时间", AdjustPage, deep);
        button(316, 150, 156, 49, "休眠预览", PreviewClock, deep);
        txt(201, timeoutError_ ? "未保存 · 本次有效" : "时钟自动熄屏 · 分钟", timeoutError_ ? amber : grey,
            18);
        for (int i = 0; i < 6; ++i) {
            int v = DialClock::choices[i];
            button(68 + i * 66, 249, 58, 53, num(v), SetTimeout + i, v == clock.timeout ? mint : slab);
        }
        if (clock.manual)
            button(233, 322, 264, 47, "恢复自动校时", ClockAuto, deep, 18);
        else
            txt(322, clock.source ? "自动校时 · 北京时间" : "等待车辆校时", grey, 18);
        foot("返回菜单", Back);
        break;
    case Screen::Adjust: {
        txt(47, "设置日期与时间", mint, 18);
        string fields[] = {num(edit_.year, " 年"), pad(edit_.month) + " 月", pad(edit_.day) + " 日",
                           pad(edit_.hour) + " 时", pad(edit_.minute) + " 分"};
        for (int i = 0; i < 5; ++i) {
            int y = 99 + i * 56;
            button(120, y, 74, 48, "-", EditTime + 2 * i);
            txt(y, fields[i], snow, 24);
            button(346, y, 74, 48, "+", EditTime + 2 * i + 1);
        }
        button(173, 381, 108, 48, "取消", Back);
        button(293, 381, 108, 48, "保存", SaveTime, mint);
        break;
    }
    case Screen::Light: {
        const bool pending = plan.automatic && clock.minutes(now_) < 0;
        txt(48, demo_ ? "演示 · 退出后还原" : "屏幕亮度", grey, 18);
        txt(98, num(brightness(), "%"), mint, 40);
        button(150, 166, 156, 56, plan.automatic ? "自动 · 开" : "自动 · 关", ToggleAuto,
               plan.automatic ? mint : slab);
        button(316, 166, 156, 56, "设置时段", ShowSchedule, deep);
        for (int i = 0; i < 5; i++)
            button(83 + i * 75, 250, 67, 58, num(lightLevels[i]), SetLight + i,
                   !plan.automatic && lightLevels[i] == light_ ? mint : slab);
        txt(320,
            planError_       ? "未保存 · 本次有效"
            : pending        ? "等待校时 · 暂用手动亮度"
            : plan.automatic ? "按时间调节 · 点选数值切换手动"
                             : "手动亮度",
            planError_ || pending ? amber : grey, 18);
        foot("返回菜单", Back);
        break;
    }
    case Screen::Schedule:
        txt(47, "自动亮度", mint, 18);
        g.label(145, 81, "开始时间", 18, grey);
        g.label(321, 81, "亮度", 18, grey);
        for (int i = 0; i < 4; ++i) {
            int y = 125 + 55 * i, start = draftPlan_.start[i], base = EditBand + 4 * i;
            button(78, y, 48, 46, "-", base);
            g.label(145, y, pad(start / 4) + ":" + pad(start % 4 * 15), 24, snow);
            button(210, y, 46, 46, "+", base + 1);
            button(262, y, 46, 46, "-", base + 2);
            g.label(325, y, num(draftPlan_.percent[i], "%"), 24, mint);
            button(388, y, 48, 46, "+", base + 3);
        }
        txt(338, "保存后开启自动亮度", grey, 18);
        button(173, 384, 108, 48, "取消", Back);
        button(293, 384, 108, 48, "保存", SaveSchedule, mint);
        break;
    }
    if (lightUntil_ && page_ == Screen::Home && !showingClock() && !(face_ == speedFace && onDial())) {
        // Above the battery and gear. The bar remains legible at 10%.
        g.rect(166, 24, 134, 47, 20, slab);
        g.rect(194, 37, 11, 11, 5, amber);
        for (int sign : {-1, 1}) {
            g.rect(198, 41 + 10 * sign, 3, 3, 1, amber);
            g.rect(198 + 10 * sign, 41, 3, 3, 1, amber);
            for (int side : {-1, 1})
                g.rect(198 + 7 * side, 41 + 7 * sign, 3, 3, 1, amber);
        }
        g.label(249, 42, num(brightness(), "%"), 24, snow);
        g.rect(187, 59, 92, 5, 2, line);
        g.rect(187, 59, (92 * brightness() + 50) / 100, 5, 2, mint);
    }
    return g.projected;
}
} // namespace dial
