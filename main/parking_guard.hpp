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

    // One connection owns permission to read the car. Only evidence that
    // the screen should remain protected may survive a reconnection.
    enum class Change { None, Suspect, Confirmed, Cancelled, Parked, Uncertain, Incomplete, Timer, Restored };
    static constexpr int firstCheckMs=250, confirmMs=1000;
    bool protectedDrive=false, reconnecting=false, parked=false, checking=false;
    bool needFresh=false, hadGap=false, reportedUnknown=false, reportedIncomplete=false;
    int64_t lastMove=-1, checkedAt=-1;
    unsigned checks=0;
    Mode lastCheck=Mode::Check;
    Drive last{};
    uint32_t sleep=UINT32_MAX,lock=UINT32_MAX,presence=UINT32_MAX;
    void resetLink() {
        ParkingGuard fresh;
        fresh.protectedDrive=protectedDrive;
        fresh.reconnecting=protectedDrive;
        fresh.lastMove=lastMove;
        fresh.last=last;
        fresh.hadGap=hadGap;
        fresh.reportedIncomplete=reportedIncomplete;
        *this=fresh;
    }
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
    bool allowed() const { return !pending && !checking && mode == Mode::Ready; }
    bool due(int64_t now) const { return !pending && (checking || !driving) && now >= next; }
    Change drive(const Drive &d, int64_t now) {
        const bool active=d.gear=='D' || d.gear=='R' || d.gear=='N' || d.speed>0;
        const bool exact=d.gear=='P' && d.speed==0 && d.exactZero;
        last=d;
        parked=exact;
        Change event=Change::None;
        if (active) {
            protectedDrive=driving=true;
            lastMove=now;
            reconnecting=false;
            reportedIncomplete=false;
        } else if (exact) {
            if (driving) next=0;
            protectedDrive=driving=reconnecting=reportedIncomplete=false;
        } else if (protectedDrive) {
            // A rounded zero or a missing gear is not proof of parking.
            // Do not manufacture a gear, speed or new movement timestamp.
            if (lastMove<0 || now-lastMove>5000) {
                if (driving) next=0;
                driving=false;
            }
            if (!reportedIncomplete) {
                reportedIncomplete=true;
                event=Change::Incomplete;
            }
        }
        if (d.speed>=0 && d.speed<=280) {
            needFresh=false;
            if (hadGap) { hadGap=false;return Change::Restored; }
        }
        return event;
    }
    // The vehicle library dispatches a status before completing its matched
    // VCSEC transaction, synchronously in the same decoded message. Never
    // carry a notification into a later status-less command completion.
    void beginMessage() {
        if (pending) reply=Mode::Check;
    }
    void begin() {
        pending=true;
        reply=Mode::Check;
    }
    Change observe(const VCSEC_VehicleStatus &s, int64_t now) {
        sleep=uint32_t(s.vehicleSleepStatus);
        lock=uint32_t(s.vehicleLockState);
        presence=uint32_t(s.userPresence);
        const Mode seen=classify(s);
        if (pending) reply=seen;
        if (seen==Mode::Asleep || (seen==Mode::Locked && (!driving || checking || reportedIncomplete))) {
            if (protectedDrive) {
                if (!checking) {
                    checking=needFresh=hadGap=true;
                    mode=lastCheck=Mode::Check;
                    checks=0;
                    checkedAt=-1;
                    reportedUnknown=false;
                    next=now+firstCheckMs;
                    return Change::Suspect;
                }
                // Repeated notifications never count as a second check or
                // push the next check into the future.
                return Change::None;
            }
            const bool changed=mode!=seen;
            mode=seen;
            driving=false;
            hadGap=true;
            next=now+idleMs;
            if (changed) return Change::Parked;
        } else if (quiet() && seen==Mode::Ready && !pending) {
            next=now;
        }
        return Change::None;
    }
    Change finish(bool success,int64_t now) {
        if (!pending) return Change::None;
        pending=false;
        if (checking) {
            // A notification alone cannot grant permission or blank the
            // display. Count only completed passive status transactions.
            if (!success || reply==Mode::Check) {
                checks=0;
                lastCheck=Mode::Check;
                next=now+retryMs;
                if (!reportedUnknown) {reportedUnknown=true;return Change::Uncertain;}
                return Change::None;
            }
            if (reply==Mode::Ready) {
                checking=false;
                mode=Mode::Ready;
                next=now+parkedMs;
                // Visibility is restored only by a fresh speed, never by reply.
                return Change::Cancelled;
            }
            if (lastCheck!=reply) checks=0;
            if (!checks || now-checkedAt>=confirmMs) {
                ++checks;
                lastCheck=reply;
                checkedAt=now;
            }
            next=now+confirmMs;
            if (checks<2) return Change::None;
            mode=reply;
            checking=protectedDrive=driving=false;
            next=now+idleMs;
            return Change::Confirmed;
        }
        if (!success || reply==Mode::Check) {
            if (!quiet()) mode=Mode::Check;
            next=now+(quiet()?idleMs:retryMs);
            return Change::None;
        }
        mode=reply;
        next=now+(quiet()?idleMs:parkedMs);
        return Change::None;
    }
};
} // namespace dial
