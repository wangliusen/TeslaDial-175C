#pragma once
#include "model.hpp"

namespace dial {
// One outstanding query. Late replies cannot create a catch-up burst.
struct DriveStream {
    static constexpr int activeMs = 50, probeMs = 100, parkedMs = 450, staleMs = 1500;
    int64_t next = 0, sent = -1, received = -1, lastCarTime = -1, changed = -1;
    Drive value{};
    unsigned consecutive = 0;
    bool due(int64_t now, bool busy) const { return !busy && now >= next; }
    bool parked() const { return value.gear == 'P' && value.speed <= 0; }
    int interval(int64_t now) const {
        if (!fresh(now))
            return probeMs;
        if (parked())
            return parkedMs;
        return value.gear == 'D' || value.gear == 'R' || value.gear == 'N' || value.speed > 0 ? activeMs
                                                                                              : probeMs;
    }
    void begin(int64_t now) {
        sent = now;
        next = now + interval(now);
    }
    bool fresh(int64_t now) const { return received >= 0 && now >= received && now - received < staleMs; }
    bool accept(const Drive &sample, int64_t carTime, int64_t now) {
        if (sample.speed == missing && sample.gear == '-')
            return false;
        // Compare only timestamps in the same vehicle clock domain. Some
        // cars quantize them to seconds, so equal stamps are legitimate.
        if (carTime > 0 && carTime < lastCarTime && fresh(now))
            return false;
        if (carTime > 0)
            lastCarTime = carTime;
        if (!fresh(now) || value.gear != sample.gear || value.speed != sample.speed)
            changed = now;
        const bool valid=sample.speed>=0 && sample.speed<=280;
        const bool close=fresh(now) && now>received && now-received<=400 && value.gear==sample.gear;
        consecutive=valid ? (close ? std::min(3u,consecutive+1) : 1u) : 0u;
        value = sample;
        received = now;
        if (sent >= 0)
            next = sent + interval(now);
        return true;
    }
    Drive visible(int64_t now) const { return fresh(now) ? value : Drive{}; }
};

// Reserve one independent, passive query immediately after a valid reply.
// This never changes the age or timestamp of the last measured speed.
struct BatteryStream {
    static constexpr int refreshMs=15000, retryMs=2000, staleMs=60000;
    static constexpr int movingRefreshMs=25000, movingRetryMs=5000;
    int64_t next=0, retryAt=-1, started=-1, socAt=-1, rangeAt=-1;
    bool lastMoving=false;
    Energy value{};
    void interrupted() {
        // Same car only. Keep field ages, discard unfinished attempts.
        retryAt=started=-1;
        lastMoving=false;
        next=socAt>=0 && rangeAt>=0 ? std::min(socAt,rangeAt)+refreshMs : 0;
    }
    int start(int64_t now, const DriveStream &d, bool driving, bool smallMtu) {
        if (!d.fresh(now) || d.received<=started) return 0;
        int window=0;
        if (!driving) {
            // P alone can authorize a passive read, never a parked control.
            if (d.value.gear!='P' || now-d.received>100 ||
                !(d.value.speed==missing || (d.value.speed==0 && d.value.exactZero))) return 0;
            window=smallMtu ? 1300 : 1050;
        } else {
            // Leave reverse, gear changes and unstable links to the speed poll.
            if (d.value.gear!='D' || d.value.speed<0 || d.value.speed>280 ||
                d.consecutive<3 || now-d.received>25 || now-d.changed<350 ||
                d.sent<0 || d.sent>d.received || now-d.sent>300) return 0;
            // Budget for a subsequent drive read and BLE write overhead.
            // A new drive request runs as soon as this slot finishes.
            window=std::min(350,535-int(now-d.sent));
        }
        // A failed moving read must not lock out the longer P window.
        const bool parkedAgain=!driving && lastMoving && (socAt<started || rangeAt<started);
        if (!parkedAgain && d.received<next) {
            if (retryAt<0 || d.received<retryAt) return 0;
            retryAt=-1;
        } else {
            next=now+(driving ? movingRefreshMs : refreshMs);
            retryAt=now+(driving ? movingRetryMs : retryMs);
        }
        lastMoving=driving;
        started=now;
        return window;
    }
    bool accept(const Energy &sample, int64_t now) {
        bool updated = false;
        if (sample.soc >= 0 && sample.soc <= 100 && now >= socAt) {
            value.soc = sample.soc;
            socAt = now;
            updated = true;
        }
        if (sample.km >= 0 && sample.km <= 3000 && now >= rangeAt) {
            value.km = sample.km;
            rangeAt = now;
            updated = true;
        }
        // A cached half from an earlier cycle cannot cancel a partial retry.
        if (retryAt>=0 && socAt>=started && rangeAt>=started) retryAt=-1;
        return updated;
    }
    Energy visible(int64_t now) const {
        const auto fresh = [now](int64_t stamp) { return stamp >= 0 && now >= stamp && now - stamp < staleMs; };
        return {fresh(socAt) ? value.soc : missing, fresh(rangeAt) ? value.km : missing};
    }
};
} // namespace dial
