#pragma once
#include "glass.hpp"
#include "ui.hpp"
#include <cstdlib>

namespace dial {
struct Tap {
    Point point{};
    Screen page{};
    int face = 0;
    bool demo = false;
    int swipe = 0;
    LightSlide slide = LightSlide::None;
    int lift = 0;
    SideKey key = SideKey::None;
    bool matches(const Tap &b) const { return page == b.page && face == b.face && demo == b.demo; }
};

// Use the inverse transform from contact start, even if the demo moves underneath.
class Pointer {
    Glass map;
    Pose latest{};
    Tap displayed{}, pressed{};
    int64_t lastReport = 0;
    int dx = 0, dy = 0, lastLift = 0;
    bool vertical = false, sideways = false, sentPreview = false;
    bool ready = false, down = false, cancelled = false, dragged = false;

  public:
    bool active() const { return ready; }
    void show(Tap page, Pose pose) {
        if (down && !pressed.matches(page))
            cancelled = true;
        displayed = page;
        latest = pose;
        ready = true;
    }
    void cancel() { cancelled = down; }
    void press(int x, int y, int64_t now = 0) {
        if (!ready)
            return;
        lastReport = now;
        if (!down) {
            pressed = displayed;
            map.set(latest);
            pressed.point = map.touch(x, y);
            down = true;
        }
        auto p = map.touch(x, y);
        dx = p.x - pressed.point.x;
        dy = p.y - pressed.point.y;
        dragged |= std::abs(dx) > 24 || std::abs(dy) > 24;
        // Lock only a deliberate stroke. A diagonal drag is never a tap.
        if (!vertical && !sideways && pressed.page == Screen::Home) {
            vertical = std::abs(dy) >= 40 && std::abs(dy) >= 2 * std::abs(dx);
            sideways = std::abs(dx) >= 64 && std::abs(dx) >= 2 * std::abs(dy);
        }
        if ((sideways && std::abs(dy) > 72) || (vertical && std::abs(dx) > 72))
            cancelled = true;
    }
    bool preview(Tap &out) {
        if (!vertical || cancelled || std::abs(dy + lastLift) < 4)
            return false;
        out = pressed;
        sentPreview = true;
        out.slide = LightSlide::Preview;
        out.lift = lastLift = -dy;
        return true;
    }
    // An absent CST9217 report is not an explicit lift. Allow two missed polls.
    bool missingReport(int64_t now, Tap &out) { return now - lastReport >= 50 && release(out); }
    bool release(Tap &out) {
        bool click = down && !cancelled && pressed.matches(displayed);
        if (vertical) {
            pressed.slide = click && std::abs(dy) >= 40 && std::abs(dy) >= 2 * std::abs(dx)
                                ? LightSlide::Commit
                                : LightSlide::Cancel;
            pressed.lift = -dy;
            click = pressed.matches(displayed) && (pressed.slide == LightSlide::Commit || sentPreview);
        } else if (dragged) {
            click &= pressed.page == Screen::Home && std::abs(dx) >= 64 && std::abs(dx) >= 2 * std::abs(dy);
            pressed.swipe = dx < 0 ? 1 : -1;
        }
        if (click)
            out = pressed;
        lastLift = 0;
        sentPreview = vertical = sideways = down = cancelled = dragged = false;
        return click;
    }
};
} // namespace dial
