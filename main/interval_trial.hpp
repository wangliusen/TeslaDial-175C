#pragma once
#include "ble_timing.hpp"
#include "interval_keeper.hpp"
#include <cstdint>

namespace dial {
struct IntervalReport {
    struct Stats {
        uint32_t n=0;
        int means[5]{};
        bool operator==(const Stats&) const = default;
    } group[2]{};
    int payload=0, tx10=-1, rx10=-1; // -1 payload indicates more than one MTU.
    int att=0, modes=0;
    bool attempted=false;
    uint32_t attempts=0, fallbacks=0, longest=0;
    bool operator==(const IntervalReport&) const = default;
};

// Bounded retries per D-to-P trip. The ordinary negotiation
// still runs first. Only completed, unambiguous D speed polls count here.
class IntervalTrial {
    struct Bucket {
        uint64_t sums[5]{};
        uint32_t n=0;
    } buckets[2]{};
    int payload=0;
    int att=0, modes=0;
    uint64_t tx=0,rx=0;
    uint32_t good=0;
public:
    IntervalKeeper keeper{};
    static constexpr uint16_t normal=IntervalKeeper::normal, target=IntervalKeeper::target; // 1.25 ms units
    static constexpr int stable(uint16_t start, uint16_t end) {
        return start==end && start>=6 && start<=3200 ? int(start) : 0;
    }
    void add(const BlePollTiming& t,int units) {
        // Keep RTT statistics even for slow samples, reset the negotiation streak.
        keeper.observe(t.seq,t.lastRx/1000,t.lastRx-t.request<=400000?units:0);
        if (!good) payload=t.payload;
        else if (t.payload!=payload) payload=-1;
        if (!good) att=t.rxMtu;
        else if (att!=t.rxMtu) att=-1;
        modes|=t.receivedAs;
        tx+=uint32_t(t.txCount);
        rx+=uint32_t(t.rxCount);
        ++good;
        if (units!=normal && units!=target) return;
        auto &b=buckets[units==target];
        ++b.n;
        b.sums[0]+=t.lastRx-t.request;
        b.sums[1]+=t.firstWrite-t.request;
        b.sums[2]+=t.lastAck-t.firstWrite;
        b.sums[3]+=t.firstRx-t.lastAck;
        b.sums[4]+=t.lastRx-t.firstRx;
    }
    IntervalReport report() const {
        IntervalReport v;
        v.attempted=keeper.attempts!=0;
        v.attempts=keeper.attempts;
        v.fallbacks=keeper.fallbacks;
        v.longest=keeper.longest;
        v.payload=payload;
        v.att=att; v.modes=modes;
        if (good) {
            v.tx10=int((10*tx+good/2)/good);
            v.rx10=int((10*rx+good/2)/good);
        }
        for (int i=0;i<2;++i) {
            auto &out=v.group[i];
            auto &b=buckets[i];
            out.n=b.n;
            for (int j=0;j<5;++j)
                out.means[j]=b.n ? int((b.sums[j]+50ULL*b.n)/(100ULL*b.n)) : -1;
        }
        return v;
    }
};
} // namespace dial
