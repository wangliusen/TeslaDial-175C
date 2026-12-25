#pragma once
#include <algorithm>
#include <cstdint>

namespace dial {
// Run only on the single link owner, between completed reads. Leave time
// between optional link-layer procedures and never renegotiate on each poll.
struct LinkTuning {
    enum Step { None, Normal, Fast, Extend };
    int64_t next = 0;
    bool initialized = false, fast = false, extended = false;
    Step take(bool driving, int64_t now, uint16_t payload) {
        if (now < next)
            return None;
        if (!initialized || driving != fast) {
            initialized = true;
            fast = driving;
            next = now + 1200;
            return fast ? Fast : Normal;
        }
        if (driving && !extended && payload > 20) {
            extended = true;
            next = now + 1200;
            return Extend;
        }
        return None;
    }
};

// Timestamps are kept outside Snapshot. Repeated samples with an unchanged
// readout must not wake the renderer or count as another displayed change.
struct DriveTiming {
    int64_t sent = -1, received = -1;
    unsigned renderUs = 0;
    unsigned sample = 0;
    int64_t drawUs = -1;
    int rawDigit = -1, digit = -1, gear = 0;
};

struct DisplayStats {
    unsigned count = 0, localSum = 0, localMax = 0, totalSum = 0, totalMax = 0, within = 0;
    unsigned renderSum = 0, renderMax = 0;
    void add(DriveTiming timing, int64_t completed) {
        if (timing.sent < 0 || timing.received < timing.sent || completed < timing.received)
            return;
        unsigned local = unsigned(completed - timing.received);
        unsigned total = unsigned(completed - timing.sent);
        ++count;
        renderSum += timing.renderUs;
        renderMax = std::max(renderMax, timing.renderUs);
        localSum += local;
        localMax = std::max(localMax, local);
        totalSum += total;
        totalMax = std::max(totalMax, total);
        within += total <= 150;
    }
};
} // namespace dial
