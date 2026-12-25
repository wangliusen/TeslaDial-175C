#pragma once
#include <cstdint>

// Offline candidate. All times are monotonic microseconds on the same device.
// One owner processes events. Call reset() on disconnect/mode change.
// A received speed always wins over a simultaneous scheduled tick.
namespace dial {
template<bool conservative = true>
class BlePredictor {
public:
    static constexpr int64_t staleUs = 400000;
    void reset() { *this = BlePredictor{}; }
    int64_t deadline() const { return due_; }
    int display() const { return displayed_; }

    int receive(unsigned seq, int64_t sent, int64_t now, int speed, int gear, bool valid) {
        const bool usable = valid && gear == 'D' && speed >= 0 && speed <= 280 &&
                            sent >= 0 && sent <= now && now - sent <= staleUs;
        const bool continuous = usable && valid_ && seq == seq_ + 1 &&
            sent > sent_ && sent - sent_ <= staleUs && now > received_ && now - received_ <= staleUs;
        const int change = continuous ? speed - raw_ : 0;
        const int64_t gap = continuous ? maxOf(now - received_, now - sent) : 0;
        // Bridge only the first unchanged packet. Never mask an observed turn.
        const bool hold = continuous && lead_ && change == 0 && gap <= (conservative ? 300000 : 280000);
        if (!continuous) steps_ = 0;
        else {
            for (int i = count_ - 1; i > 0; --i) history_[i] = history_[i-1];
            history_[0] = {change, gap, now - received_};
            if (steps_ < count_) ++steps_;
        }
        seq_ = seq;
        sent_ = sent;
        received_ = now;
        valid_ = usable;
        raw_ = speed >= 0 && speed <= 280 ? speed : -1;
        if (!hold) displayed_ = raw_;
        lead_ = false;
        due_ = 0;
        pending_ = 0;
        if (steps_ >= 2 && speed > 5 && speed <= 65 && change != 0 &&
            (change < 0 || speed < 50)) {
            const int sign = change > 0 ? 1 : -1;
            const int delay = trendDelay(sign);
            if (delay) {
                pending_ = now + delay;
                next_ = speed + sign;
            }
        }
        return displayed_;
    }

    // A candidate can only be armed by an actual subsequent speed-only query.
    void request(unsigned seq, int64_t now, bool speedOnly) {
        due_ = speedOnly && seq == seq_ + 1 && now >= received_ && now - received_ <= 12000
            ? pending_ : 0;
        pending_ = 0;
    }

    int tick(int64_t now) {
        if (now - received_ > staleUs) {
            reset();
        } else if (due_ && now >= due_) {
            // Discard a late wakeup instead of flashing an old estimate.
            if (now - due_ <= 40000) {
                displayed_ = next_;
                lead_ = true;
            }
            due_ = 0;
        }
        return displayed_;
    }

private:
    static int64_t maxOf(int64_t a, int64_t b) { return a > b ? a : b; }
    int trendDelay(int sign) const {
        const int last = history_[0].change * sign;
        const int prior = history_[1].change * sign;
        if (prior < 1 || prior > 3 || last > 3 ||
            maxOf(history_[0].gap, history_[1].gap) > 250000) return 0;
        if (last + prior >= 3) {
            // When the trend just strengthened, insist on a fast two-packet span.
            return prior >= 2 || history_[0].gap + history_[1].gap <= span_ ? 40000 : 0;
        }
        if (raw_ <= 25) return 80000;
        if (steps_ < count_) return 0;
        int64_t elapsed = 0;
        for (auto step : history_) {
            if (step.change != sign || step.gap > 250000) return 0;
            elapsed += step.interval;
        }
        return elapsed <= regular_ ? 80000 : 0;
    }
    struct Step { int change; int64_t gap, interval; };
    // The quicker comparison profile is only for measuring the stability tradeoff.
    static constexpr int count_ = conservative ? 6 : 5;
    static constexpr int64_t span_ = conservative ? 410000 : 430000;
    static constexpr int64_t regular_ = conservative ? 1320000 : 1030000;
    Step history_[count_]{};
    unsigned seq_ = 0;
    int64_t sent_ = 0, received_ = 0, due_ = 0, pending_ = 0;
    int steps_ = 0, raw_ = -1, displayed_ = -1, next_ = -1;
    bool valid_ = false, lead_ = false;
};
} // namespace dial
