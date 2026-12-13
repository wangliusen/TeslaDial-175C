#pragma once
#include "model.hpp"

namespace dial {
// One outstanding query. Late replies cannot create a catch-up burst.
struct DriveStream {
    static constexpr int activeMs = 100, parkedMs = 450, staleMs = 1500;
    int64_t next = 0, sent = -1, received = -1, lastCarTime = -1;
    Drive value{};
    bool due(int64_t now, bool busy) const { return !busy && now >= next; }
    bool parked() const { return value.gear == 'P' && value.speed <= 0; }
    void begin(int64_t now) {
        sent = now;
        next = now + (parked() && fresh(now) ? parkedMs : activeMs);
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
        value = sample;
        received = now;
        if (!parked() && sent >= 0)
            next = std::min(next, sent + activeMs);
        return true;
    }
    Drive visible(int64_t now) const { return fresh(now) ? value : Drive{}; }
};

// Request both values with the next valid drive poll. If either is absent,
// allow one short passive charge-only read after a fresh drive reply.
struct BatteryStream {
    static constexpr int refreshMs = 15000, retryMs = 2000, staleMs = 60000;
    int64_t next = 0, retryAt = -1, socAt = -1, rangeAt = -1;
    Energy value{};
    bool include(int64_t now, bool driveFresh) {
        if (!driveFresh || now < next)
            return false;
        next = now + refreshMs;
        retryAt = now + retryMs;
        return true;
    }
    bool recover(int64_t now, int64_t lastDrive) {
        // Only a new drive reply can open a recovery slot. Never delay a
        // fresh sample by attaching a retry to a stalled or expired stream.
        if (retryAt < 0 || now < retryAt || now >= next || lastDrive < retryAt ||
            lastDrive > now || now - lastDrive > 100)
            return false;
        retryAt = -1;
        return true;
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
        // Only fields received in this poll cycle cancel the follow-up.
        // Cached values remain visible, but must not mask a missing refresh.
        if (retryAt >= 0 && socAt >= retryAt - retryMs && rangeAt >= retryAt - retryMs)
            retryAt = -1;
        return updated;
    }
    Energy visible(int64_t now) const {
        const auto fresh = [now](int64_t stamp) { return stamp >= 0 && now >= stamp && now - stamp < staleMs; };
        return {fresh(socAt) ? value.soc : missing, fresh(rangeAt) ? value.km : missing};
    }
};
} // namespace dial
