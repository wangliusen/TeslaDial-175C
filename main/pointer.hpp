#pragma once
#include "glass.hpp"
#include "face_color.hpp"
#include "ui.hpp"
#include <cstdlib>

namespace dial {
struct Tap {
    Point point{};
    Screen page{};
    int face = 0;
    bool demo = false, hud = false, onDial = false;
    int swipe = 0;
    LightSlide slide = LightSlide::None;
    int lift = 0;
    SideKey key = SideKey::None;
    bool held = false;
    bool matches(const Tap &b) const {
        return page == b.page && face == b.face && demo == b.demo && hud == b.hud && onDial == b.onDial;
    }
};

// Use the inverse transform from contact start, even if the demo moves underneath.
class Pointer {
    Glass map;
    Pose latest{};
    Tap displayed{}, pressed{};
    int64_t lastReport = 0, started = 0;
    Point previous{};
    bool sentColor = false;
    int dx = 0, dy = 0, lastLift = 0;
    bool vertical = false, sideways = false, sentPreview = false;
    bool ready = false, down = false, cancelled = false, dragged = false;

  public:
    bool active() const { return ready; }
    const Tap &page() const { return displayed; }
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
        // Contacts are physical. Undo the completed frame's mirror before
        // undoing its rotation and perspective. Keep this map until lift.
        y = panel::panelY(y, 1, down ? pressed.hud : displayed.hud);
        if (!down) {
            pressed = displayed;
            started = now;
            map.set(latest);
            pressed.point = map.touch(x, y);
            down = true;
        }
        auto p = map.touch(x, y);
        if (cancelled) return;
        dx = p.x - pressed.point.x;
        // A physical upward swipe should still increase the brightness.
        dy = pressed.hud ? pressed.point.y - p.y : p.y - pressed.point.y;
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
        if (!down || cancelled)
            return false;
        if (pressed.page == Screen::Home && !dragged && lastReport - started >= 700) {
            out = pressed;
            out.held = true;
            cancelled = true; // Consumed. Lift must not activate the new page.
            return true;
        }
        if (pressed.page == Screen::Colors && picker::inside(pressed.point.x, pressed.point.y)) {
            const Point p{pressed.point.x + dx, pressed.point.y + dy};
            if (!picker::inside(p.x, p.y) || (sentColor && p.x == previous.x && p.y == previous.y))
                return false;
            sentColor = true;
            out = pressed;
            previous = out.point = p;
            return true;
        }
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
        bool click = down && !cancelled && !sentColor && pressed.matches(displayed);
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
        sentColor = sentPreview = vertical = sideways = down = cancelled = dragged = false;
        return click;
    }
};
} // namespace dial
