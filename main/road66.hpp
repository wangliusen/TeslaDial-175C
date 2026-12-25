#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <limits>
#include "model.hpp"

namespace dial::road66 {
// Controller-owned state. No allocations, I/O or wall clock in this policy.
constexpr unsigned slots=32, maxFaults=16;
constexpr int64_t maxVisibleMs=600, fastRetryMs=500, cooldownMs=15000;
constexpr int scanGuardMs=450;
// Overlap the normal scan guard with the first D retry only when GAP
// confirmed loss on this connection before local termination. The radio
// reports phase 1 before failure, phase 2 between failure and close.
inline int retryScanGuard(const uint32_t (&gap)[8]) {
    if (gap[0]==UINT32_MAX || (gap[1]!=1 && gap[1]!=2) ||
        gap[2]==UINT32_MAX || gap[7]==UINT32_MAX || gap[7]<fastRetryMs)
        return scanGuardMs;
    const int64_t afterFailure=gap[1]==2 ? (int64_t(gap[2])+999)/1000 : 0;
    const int64_t settled=std::clamp<int64_t>(int64_t(gap[7])-afterFailure,0,scanGuardMs);
    return scanGuardMs-int(settled);
}
constexpr unsigned fault=1, parked=2, version=6701;
inline uint32_t elapsed(int64_t now,int64_t then) {
    if (then<0 || now<then) return UINT32_MAX;
    return uint32_t(std::min<int64_t>(now-then,UINT32_MAX-1));
}
inline uint32_t ageUs(int64_t now,int64_t stamp) {
    return stamp<0 || stamp>now ? UINT32_MAX : elapsed((now-stamp)/1000,0);
}
inline Drive display(Drive d, int64_t now, int64_t received) {
    // Do not change polling, timestamps, permission gates or the measured speed.
    if (d.gear=='D' && elapsed(now,received)>=maxVisibleMs) {
        d.speed=missing;
        d.exactZero=false;
    }
    return d;
}
struct Record {
    uint32_t schema=version,id=0,trip=0,kind=0,target=0,at=0;
    // Fault: reason, step, status, closed, last stable units, last reply age,
    // request/write/ack/fragment ages, retry delay, request number.
    // Park: drops, recoveries, max reply gap, max reconnect, good, all,
    // 10 ms, 7.5 ms, attempts, fallbacks, longest, last reconnect.
    // 12..19 contain GAP context on faults and observer counts at park.
    uint32_t data[20]{}, hash=0;
    uint32_t digest() const {
        uint32_t h=2166136261u;
        auto p=reinterpret_cast<const unsigned char*>(this);
        for (unsigned i=0;i<sizeof(*this)-sizeof(hash);++i) h=(h^p[i])*16777619u;
        return h;
    }
    bool valid() const {
        return schema==version && id && trip && trip<=id && (kind==fault || kind==parked)
          && (target==6 || target==8) && hash==digest();
    }
};
static_assert(sizeof(Record)==27*sizeof(uint32_t));
struct State {
    uint32_t serial=0,trip=0,drops=0,recoveries=0,peakGap=0,peakRetry=0,lastRetry=0;
    int64_t start=-1,last=-1,down=-1,nextFast=0;
    bool active=false,moved=false,useShort=false,selectedShort=false,saveError=false;
    int lastUnits=0;
    void restore(const Record &row) {
        if (!row.valid() || row.id<=serial) return;
        serial=row.id;
        // Trip records never choose a mode. Only the explicit preference does.
    }
    bool canChoose(Stage stage,bool known,Drive d) const {
        return !active && stage==Stage::Live && known && d.gear=='P' &&
               d.speed==0 && d.exactZero;
    }
    uint32_t target() const { return useShort ? 6u : 8u; }
    Record make(unsigned kind,int64_t now) {
        return Record{version,++serial,trip,kind,target(),elapsed(now,start)};
    }
    void sample(int64_t now,char gear,int speed,int units) {
        if (gear=='D' && speed>=0 && !active) {
            active=true;
            useShort=selectedShort; // freeze the choice until P, including reconnects
            moved=false;
            start=now;
            trip=serial+1;
            drops=recoveries=peakGap=peakRetry=lastRetry=0;
            last=down=-1;lastUnits=0;
        }
        if (!active || speed<0 || speed>280) return;
        if (down>=0) {
            lastRetry=elapsed(now,down);
            peakRetry=std::max(peakRetry,lastRetry);
            ++recoveries;
            down=-1;
        }
        if (gear=='D') {
            if (last>=0) peakGap=std::max(peakGap,elapsed(now,last));
            moved |= speed>0;
            last=now;
            lastUnits=units;
        } else { last=-1; lastUnits=0; }
    }
    // Caller checks the live session, accepted D, known identity and retryability.
    int retry(int64_t now,int tries) {
        if (active && !tries && now>=nextFast && elapsed(now,last)<=5000) {
            nextFast=now+cooldownMs;
            return int(fastRetryMs);
        }
        return std::min(60000,3000*(1<<std::clamp(tries,0,5)));
    }
    Record lost(int64_t us,Stage reason,BleStatus err,const BlePollTiming &clock,
                int64_t fragment,int delay) {
        int64_t now=us/1000;
        if (!active || down>=0 || last<0) return {};
        down=now;
        if (++drops>maxFaults) return {};
        auto row=make(fault,now);
        uint32_t info[]={unsigned(reason),unsigned(err.step),err.code,unsigned(err.disconnected),
                         unsigned(lastUnits),elapsed(now,last),ageUs(us,clock.request),
                         ageUs(us,clock.firstWrite),ageUs(us,clock.lastAck),ageUs(us,fragment),
                         unsigned(delay),clock.seq};
        std::copy_n(info,12,row.data);
        row.hash=row.digest();
        return row;
    }
    Record finish(int64_t now,char gear,int speed,bool exact,const PhoneView &v) {
        if (!active || gear!='P' || speed!=0 || !exact) return {};
        active=false;
        if (!moved || !v.report || !v.count) return {};
        auto row=make(parked,now);
        const auto &r=v.intervals;
        uint32_t summary[]={drops,recoveries,peakGap,peakRetry,v.good,v.count,r.group[0].n,
                           r.group[1].n,r.attempts,r.fallbacks,r.longest,lastRetry};
        std::copy_n(summary,12,row.data);
        row.hash=row.digest();
        return row;
    }
};
} // namespace dial::road66
