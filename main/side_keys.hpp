#pragma once
#include <cstdint>

namespace dial {
enum class SideKey : uint8_t { None, Power, Next, Hud };

// BOOT is active-low. Require a stable idle level after boot and generate
// just one event on release, even if the button was held for many frames.
class BootButton {
    int64_t changed_ = 0, pendingUntil_ = 0;
    bool raw_ = true, stable_ = true, armed_ = false;

  public:
    bool sample(bool down, int64_t now) {
        if (down != raw_) {
            raw_ = down;
            changed_ = now;
        }
        if (stable_ == raw_ || now - changed_ < 25)
            return false;
        stable_ = raw_;
        if (stable_)
            return false;
        bool fire = armed_;
        armed_ = true;
        return fire;
    }

    // Disambiguate on the display task's ordinary poll, including when a
    // stationary dial submits no frames. Never publish a provisional Next.
    static constexpr int doubleClickMs = 320;
    SideKey click(bool down, int64_t now) {
        if (sample(down, now)) {
            if (pendingUntil_) {
                pendingUntil_ = 0;
                return SideKey::Hud;
            }
            pendingUntil_ = now + doubleClickMs;
        }
        // A second down edge within the window gets its full debounce
        // and release time. A glitch can extend the wait only until lift.
        if (pendingUntil_ && now >= pendingUntil_ && !stable_ && !(raw_ && changed_ < pendingUntil_)) {
            pendingUntil_ = 0;
            return SideKey::Next;
        }
        return SideKey::None;
    }
};

// AXP2101 INTEN2 / INTSTS2 bit 3. Preserve all other enable bits, and
// acknowledge only the short press (write-one-to-clear). Never change rails,
// charging settings or the hardware long-press shutdown behavior.
class PowerButton {
    static constexpr uint8_t enable = 0x41, status = 0x49, mask = 0x08;
    bool ready_ = false;
    int64_t next_ = 0;

  public:
    template <typename Bus> bool poll(Bus &bus, int64_t now) {
        if (now < next_)
            return false;
        uint8_t value;
        if (!ready_) {
            next_ = now + 2000;
            if (!bus.read(0x03, value) || value != 0x4a || !bus.read(enable, value) ||
                !bus.write(status, mask) || (!(value & mask) && !bus.write(enable, value | mask)))
                return false;
            ready_ = true;
            next_ = now + 60;
            return false;
        }
        next_ = now + 60;
        if (!bus.read(status, value)) {
            next_ = now + 500;
            return false;
        }
        return (value & mask) && bus.write(status, mask);
    }
    bool ready() const { return ready_; }
};
} // namespace dial
