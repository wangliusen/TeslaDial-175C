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
    bool ready_ = false, awaitingLow_ = false;
    int64_t next_ = 0;

  public:
    // 0 idle, 1 confirmed short press, 2 all ones, 3 mismatched flag/ID,
    // 4 failed clear, 5 read failed, 6 suppressed or initialization error.
    uint8_t event = 0, raw = 0, again = 0, chip = 0;
    template <typename Bus> bool poll(Bus &bus, int64_t now) {
        event = raw = again = chip = 0;
        if (now < next_)
            return false;
        auto reject = [&](uint8_t why) {
            event = why;
            return false;
        };
        if (!ready_) {
            next_ = now + 2000;
            uint8_t value = 0;
            if (!bus.read(0x03, chip)) return reject(5);
            if (chip != 0x4a) return reject(chip == 0xff ? 2 : 3);
            if (!bus.read(enable, value)) return reject(5);
            if (!bus.write(status, mask)) return reject(4);
            if (!(value & mask) && !bus.write(enable, value | mask)) return reject(6);
            ready_ = true;
            next_ = now + 60;
            return false;
        }
        next_ = now + 60;
        if (!bus.read(status, raw)) {
            next_ = now + 500;
            return reject(5);
        }
        if (raw == 0xff) return reject(2);
        if (!(raw & mask)) {
            awaitingLow_ = false;
            return false;
        }
        // Confirm a latched event independently. Other IRQ bits may change.
        if (!bus.read(0x03, chip)) return reject(5);
        if (chip != 0x4a) return reject(chip == 0xff ? 2 : 3);
        if (!bus.read(status, again)) return reject(5);
        if (again == 0xff) return reject(2);
        if (!(again & mask)) return reject(3);
        if (!bus.write(status, mask)) return reject(4);
        // A successful write alone cannot prove that a stuck bit cleared.
        // Require a low flag before rearming. Never publish two toggles
        // from a single latched event if the readback fails.
        const bool repeated = awaitingLow_;
        awaitingLow_ = true;
        uint8_t after = 0;
        if (!bus.read(status, after)) return reject(5);
        if (after == 0xff) return reject(2);
        if (after & mask) return reject(4);
        awaitingLow_ = false;
        if (repeated) return reject(6);
        event = 1;
        return true;
    }
    bool ready() const { return ready_; }
};
} // namespace dial
