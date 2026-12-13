#pragma once
#include <algorithm>
#include <cstdint>

namespace dial {
enum class LightSlide { None, Preview, Commit, Cancel };
// Local time in quarter-hour slots. The last band wraps across midnight.
struct BrightnessPlan {
    uint8_t automatic = 1;
    uint8_t start[4] = {24, 32, 72, 80};
    uint8_t percent[4] = {60, 100, 50, 20};
    bool operator==(const BrightnessPlan &) const = default;
    bool valid() const {
        for (int i = 0; i < 4; ++i)
            if (start[i] >= 96 || (i && start[i] <= start[i - 1]) || percent[i] < 10 || percent[i] > 100 ||
                percent[i] % 5)
                return false;
        return automatic <= 1;
    }
    void step(int row, bool level, int delta) {
        if (level)
            percent[row] = std::clamp(percent[row] + 5 * delta, 10, 100);
        else
            start[row] = std::clamp(start[row] + delta, row ? start[row - 1] + 1 : 0,
                                    row == 3 ? 95 : start[row + 1] - 1);
    }
    int band(int64_t localMinute) const {
        if (localMinute < 0)
            return -1;
        int slot = int(localMinute % 1440) / 15;
        for (int i = 3; i >= 0; --i)
            if (slot >= start[i])
                return i;
        return 3;
    }
    int target(int64_t localMinute, int fallback) const {
        int i = band(localMinute);
        return automatic && i >= 0 ? percent[i] : fallback;
    }
};
static_assert(sizeof(BrightnessPlan) == 9);

// Fade a scheduled change over 1.2 seconds independently of render cadence.
// Manual changes, wake and the clock's brightness cap apply immediately.
struct Backlight {
    int from = -1, to = -1;
    int64_t start = 0;
    int tick(int target, bool fade, int64_t now) {
        if (to < 0 || !fade)
            return from = to = target;
        if (from == to && to == target)
            return to;
        int elapsed = int(std::clamp<int64_t>(now - start, 0, 1200));
        int value = (from * (1200 - elapsed) + to * elapsed + 600) / 1200;
        if (target != to) {
            start = now;
            from = value;
            to = target;
        } else if (elapsed == 1200)
            from = to;
        return value;
    }
};
} // namespace dial
