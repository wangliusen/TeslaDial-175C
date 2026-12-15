#pragma once
#include "faces.hpp"
#include "speed_face.hpp"
#include "dial_clock.hpp"
#include "brightness.hpp"
#include "motion.hpp"
#include "phone.hpp"
#include "side_keys.hpp"
#include <string>

namespace dial {
enum class Screen {
    Welcome,
    Vin,
    Confirm,
    Progress,
    Done,
    Trouble,
    Home,
    Menu,
    Link,
    Light,
    // Keep published simulator page IDs stable when removing data pages.
    Forget = 13,
    Settings = 16,
    Motion = 22,
    Align,
    Preview,
    Styles,
    StylePreview,
    Phone = 29,
    Clock,
    Adjust,
    ClockPreview,
    Schedule,
    Colors, ColorPreview
};
class Ui {
  public:
    void begin(const Snapshot &s, int light, int64_t now, Preferences prefs = {}, Mount mount = {},
               bool rangeMode = false);
    int face() const { return face_; }
    void selectFace(int index) {
        face_ = (index >= 0 && index < shelf().size()) ? index : 0;
        animation_ = {};
        candidate_ = face_;
        dirty_ = true;
    }
    void faceSaved(bool ok) {
        faceUnsaved_ = !ok;
        dirty_ = true;
    }
    void enablePhone() { phoneEnabled_ = true; }
    PhoneStage phoneStage() const { return phoneStage_; }
    bool wantsPhone() const;
    void phoneReady(const PhoneCode &code);
    void phoneConnected(bool connected);
    void phoneReceived();
    void phoneFailed();
    void offerVin(const char *value);
    bool rangeMode() const { return rangeMode_; }
    bool energyAt(int x, int y) const {
        if (page_ != Screen::Home && page_ != Screen::Preview && page_ != Screen::StylePreview)
            return false;
        const int shown = page_ == Screen::StylePreview ? candidate_ : face_;
        return energyArea_.contains(x, y) || (shown == matrixFace && energyArea_.halfWidth &&
               x >= 51 && x <= 115 && y >= 126 && y <= 338);
    }
    const Mount &mount() const { return mount_; }
    bool fixedOrientation() const {
        if (page_ == Screen::StylePreview)
            return fixedFace(candidate_);
        return fixedFace(face_) && (onDial() || page_ == Screen::Preview || page_ == Screen::ColorPreview ||
                                    page_ == Screen::Motion);
    }
    bool wantsImu() const {
        if (page_ == Screen::Phone || asleep_ || fixedOrientation())
            return false;
        return mount_.level || mount_.swing || page_ == Screen::Align || page_ == Screen::Motion;
    }
    void motion(const Reading &sample, bool available = true);
    void saveResult(bool ok) {
        unsaved_ = !ok;
        dirty_ = true;
    }
    Pose pose();
    bool wantsAudio() const { return false; }
    bool levels(const Spectrum &) const { return dirty_; }
    const panel::Instruments &instruments() const { return animation_.instruments; }
    const panel::Damage &damage() const { return animation_.updateMask; }
    bool matrixGravity() const { return matrixGravity_; }
    void setMatrixGravity(bool on) {
        matrixGravity_ = on;
        animation_ = {};
        dirty_ = true;
    }
    bool digitsOnly() const {
        const auto &f = shelf().at(face_);
        return (page_ == Screen::Home || page_ == Screen::Preview) &&
               (face_ == matrixFace ? matrixGravity_ && (demo_ || state_.stage == Stage::Live) : f.motion() && f.spec().digitsOnly);
    }
    void invalidatePlate() { animation_.cached = false; }
    bool takeSpeedDelta(speed::Delta &out);
    bool partialFrame() const { return page_ == Screen::Home && animation_.partial; }
    struct Readout {
        int face, speed, soc, km, badge;
        char gear;
        bool demo, range;
        FaceColors palette;
        bool operator==(const Readout &) const = default;
    };
    Readout readout() const;
    bool dirty() const { return dirty_; }
    const Preferences &prefs() const { return prefs_; }
    bool update(const Snapshot &s, int64_t now);
    bool onDial() const {
        return !asleep_ && page_ == Screen::Home && !waiting_ && !showingClock() &&
               (demo_ || state_.stage == Stage::Live);
    }
    bool hud() const { return hud_ && onDial(); }
    void sideKey(SideKey key, int64_t now);
    bool editingColor() const { return page_ == Screen::Colors || page_ == Screen::ColorPreview; }
    void customize(int64_t now);
    using Colors = std::array<FaceColors, capacity>;
    const Colors &savedColors() const { return demo_ ? restoreColors_ : colors_; }
    void restoreColors(const Colors &colors) { colors_ = colors; }
    const FaceColors &palette(int index) const { return colors_[index]; }
    uint32_t color(int index) const { return colors_[index].accent; }
    const FaceColors &draftPalette() const { return draftPalette_; }
    uint32_t draftColor() const { return draftPalette_.*inks_[part_]; }
    bool savingColor() const { return pendingColor_; }
    void colorSaved(bool ok);
    Request slideLight(int lift, LightSlide phase, int64_t now);
    Request touch(int x, int y, int64_t now, int swipe = 0);
    // True when the face has already applied perspective to this frame.
    bool render(uint16_t *buf, int stride, Pose pose = {}, bool projectLevel = false,
                HaloFrame haloFrame = HaloFrame::Native);
    DialClock clock;
    BrightnessPlan plan;
    const BrightnessPlan &savedPlan() const { return demo_ ? restorePlan_ : plan; }
    void planSaved(bool ok) {
        planError_ = !ok;
        dirty_ = true;
    }
    bool fadeLight() const {
        return !fixedOrientation() && dragLight_ < 0 && overrideLight_ < 0 && plan.automatic && !dim_ &&
               !showingClock() && !asleep_ && clock.minutes(now_) >= 0;
    }
    bool asleep() const { return asleep_; }
    bool showingClock() const {
        return (sleeping_ && !demo_ && page_ == Screen::Home) || page_ == Screen::ClockPreview;
    }
    void timeoutSaved(bool ok) {
        timeoutError_ = !ok;
        dirty_ = true;
    }
    int brightness() const {
        if (asleep_)
            return 0;
        int target = dragLight_ >= 0 ? dragLight_ : overrideLight_ >= 0 ? overrideLight_
                                                                        : plan.target(clock.minutes(now_), light_);
        return dim_ ? std::min(target, 10) : showingClock() ? std::min(target, 15) : target;
    }
    Screen screen() const { return page_; }
    bool demo() const { return demo_; }
    const std::string &vin() const { return vin_; }

  private:
    enum Button {
        GoVin = 1,
        Demo,
        Back,
        Next,
        Edit,
        Pair,
        Stop,
        Retry,
        Forget,
        Erase,
        Open,
        Home,
        Light,
        Link,
        Exit,
        Del,
        Config,
        NextScene,
        MotionPage,
        ToggleLevel,
        AlignPage,
        Calibrate,
        Turn90,
        Mirror,
        Preview,
        ResetMount,
        StylesPage,
        PrevFace,
        NextFace,
        LookFace,
        UseFace,
        ResumeDrive,
        ManualVin,
        ClockPage,
        AdjustPage,
        SaveTime,
        PreviewClock,
        ClockAuto,
        ToggleAuto,
        ShowSchedule,
        SaveSchedule,
        SetTimeout,
        EditTime = SetTimeout + 6,
        SetTab = 60,
        SetLight = 65,
        EditBand = 70,
        Swing = 90,
        EditColor = 94, OriginalColor, PreviewColor, ApplyColor, ChooseColor,
        ToggleMatrix = 99,
        Swatch = 256, SelectInk = Swatch + 8,
        Key = 100
    };
    static_assert(EditTime + 10 <= SetTab && EditBand + 16 <= Swing);
    struct Zone {
        int x, y, w, h, code;
    };
    Zone zones_[26]{};
    int dragLight_ = -1, originLight_ = 0, overrideLight_ = -1, overrideBand_ = -1;
    int restoreOverride_ = -1, restoreBand_ = -1;
    int64_t lightUntil_ = 0;
    int count_ = 0, light_ = 70, tab_ = 0;
    Calendar edit_;
    DialClock restoreClock_;
    BrightnessPlan restorePlan_, draftPlan_;
    bool planError_ = false;
    int64_t minute_ = -1;
    bool sleeping_ = false, asleep_ = false, manualOff_ = false, timeoutError_ = false;
    int64_t lastTouch_ = 0, lastChange_ = 0, now_ = 0;
    bool dim_ = false, demo_ = false, dirty_ = true, waiting_ = false;
    std::string vin_;
    PhoneCode phoneCode_{};
    PhoneStage phoneStage_ = PhoneStage::Start;
    bool phoneEnabled_ = false, fromPhone_ = false;
    int phoneSeconds_ = 0;
    bool canReceiveVin() const;
    void openVin();
    Snapshot state_;
    Preferences prefs_, restore_;
    Mount mount_, restoreMount_;
    bool matrixGravity_ = true, restoreGravity_ = true;
    MotionEffect effect_, previewEffect_;
    Reading reading_;
    bool available_ = true, unsaved_ = false, calibrated_ = false;
    bool canCalibrate() const;
    Colors colors_{}, restoreColors_{};
    // The first tab links the inner scale and needle, as on earlier builds.
    static constexpr uint32_t FaceColors::*inks_[] = {
        &FaceColors::accent, &FaceColors::outer, &FaceColors::accent, &FaceColors::needle, &FaceColors::digits};
    int part_ = 0;
    FaceColors draftPalette_{};
    bool pendingColor_ = false, colorError_ = false;
    int pickX_ = -1, pickY_ = -1;
    int face_ = 0, candidate_ = 0, restoreFace_ = 0;
    bool faceUnsaved_ = false;
    int scene_ = 0, restoreLight_ = 75;
    int64_t rideMs_ = 0;
    Stage demoStart_ = Stage::Empty;
    bool canDemo() const;
    bool parkedForDemo() const;
    void exitDemo();
    void nextDemo();
    FaceAnimation animation_;
    EnergyArea energyArea_, demoTarget_;
    bool rangeMode_ = false, restoreRange_ = false;
    bool hud_ = false, restoreHud_ = false;
    Screen page_ = Screen::Welcome;
    void go(Screen page);
    void zone(int x, int y, int w, int h, int code);
};
} // namespace dial
