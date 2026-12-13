#pragma once
#include "model.hpp"
#include "vcsec.pb.h"

namespace dial {
// A new BLE connection never inherits permission to read infotainment.
// Status notifications can pause the stream or prompt a check. Only a
// successful status request can authorize starting it again.
struct ParkingGuard {
    enum class Mode { Check, Ready, Locked, Asleep };
    static constexpr int parkedMs = 4000, idleMs = 10000, retryMs = 3000;
    Mode mode = Mode::Check;
    int64_t next = 0;
    bool pending = false;
    Mode reply = Mode::Check;
    bool driving = false;

    static Mode classify(const VCSEC_VehicleStatus &s) {
        if (s.vehicleSleepStatus == VCSEC_VehicleSleepStatus_E_VEHICLE_SLEEP_STATUS_ASLEEP)
            return Mode::Asleep;
        if (s.vehicleLockState == VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_LOCKED ||
            (s.vehicleLockState == VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_INTERNAL_LOCKED &&
             s.userPresence == VCSEC_UserPresence_E_VEHICLE_USER_PRESENCE_NOT_PRESENT))
            return Mode::Locked;
        if (s.vehicleSleepStatus != VCSEC_VehicleSleepStatus_E_VEHICLE_SLEEP_STATUS_AWAKE)
            return Mode::Check;
        switch (s.vehicleLockState) {
        case VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_UNLOCKED:
        case VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_SELECTIVE_UNLOCKED:
        case VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_INTERNAL_LOCKED:
            return Mode::Ready;
        default:
            return Mode::Check;
        }
    }
    bool quiet() const { return mode == Mode::Locked || mode == Mode::Asleep; }
    bool allowed() const { return !pending && mode == Mode::Ready; }
    bool due(int64_t now) const { return !pending && !driving && now >= next; }
    void drive(const Drive &d) {
        const bool active = d.gear == 'D' || d.gear == 'R' || d.gear == 'N' || d.speed > 0;
        if (driving && !active)
            next = 0; // Recheck immediately when parking, even after a long trip.
        driving = active;
    }
    void begin() {
        pending = true;
        reply = Mode::Check;
    }
    void observe(const VCSEC_VehicleStatus &s, int64_t now) {
        const Mode seen = classify(s);
        if (pending)
            reply = seen;
        if (seen == Mode::Asleep || (seen == Mode::Locked && !driving)) {
            mode = seen;
            driving = false;
            next = now + idleMs;
        } else if (quiet() && seen == Mode::Ready && !pending) {
            next = now; // Never resume from a notification alone.
        }
    }
    void finish(bool success, int64_t now) {
        pending = false;
        if (!success || reply == Mode::Check) {
            if (!quiet())
                mode = Mode::Check;
            next = now + (quiet() ? idleMs : retryMs);
            return;
        }
        mode = reply;
        next = now + (quiet() ? idleMs : parkedMs);
    }
};
} // namespace dial
