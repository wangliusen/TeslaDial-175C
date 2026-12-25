#pragma once
#include <cstdint>

namespace dial {
// A phase locked 60 Hz clock. The 1 kHz RTOS timer may wake us up to a
// millisecond early. Input wakes still redraw immediately, without moving
// the next scheduled tick. Account for a deadline before starting the work
// so a 17 ms frame doesn't make the renderer sleep for another 16 ms.
struct FrameClock {
    int64_t next;
    unsigned remainder = 0;

    bool consume(int64_t now) {
        if (now + 999 < next) return false;
        if (now > next + 100000) next = now;
        do {
            remainder += 40;
            next += 16666 + remainder / 60;
            remainder %= 60;
        } while (next <= now + 999);
        return true;
    }
    unsigned waitMs(int64_t now) const {
        return now >= next ? 1u : unsigned((next - now + 999) / 1000);
    }
};
} // namespace dial
