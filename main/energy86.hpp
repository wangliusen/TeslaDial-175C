#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdio>

namespace dial::energy86 {
// A request has one terminal outcome. Bits 0 and 1 identify accepted
// fields. Keep aggregate counters only, never the actual values.
enum Result : unsigned {
    Empty, Percent, Range, Both, Timeout, TooLarge, Failed, Skipped, Interrupted, Count
};
struct Row {
    uint32_t boot=0;
    uint16_t outcomes[2][Count]{};
    uint16_t last=0, ms=0;
    unsigned count(unsigned lane) const {
        unsigned total=0;
        for (auto c:outcomes[lane]) total+=c;
        return total;
    }
    bool valid() const {
        if (!boot) return false;
        if (!last) return !count(0) && !count(1) && !ms;
        return last<=2*Count && outcomes[(last-1)/Count][(last-1)%Count];
    }
    void format(char (&buf)[252]) const {
        int n=std::snprintf(buf,sizeof(buf),"L86,E,%u",unsigned(boot));
        for (auto &lane:outcomes)
            for (auto c:lane)
                n+=std::snprintf(buf+n,sizeof(buf)-n,",%u",unsigned(c));
        std::snprintf(buf+n,sizeof(buf)-n,",%u,%u",unsigned(last),unsigned(ms));
    }
};
static_assert(sizeof(Row)==44);
struct Log {
    Row row{};
    int64_t started=-1, liveSince=-1;
    bool moving=false, noted=false;
    unsigned fields=0;
    void begin(int64_t now, bool driving) {
        started=now;
        moving=driving;
        fields=0;
    }
    bool noSlot(int64_t now) {
        if (noted || started>=0 || liveSince<0 || now-liveSince<5000) return false;
        noted=true;
        return true;
    }
    bool finish(int64_t now, Result result) {
        if (started<0) return false;
        if (fields) result=Result(fields & 3);
        auto &v=row.outcomes[moving][result];
        if (v<UINT16_MAX) ++v;
        row.last=1+unsigned(moving)*Count+result;
        row.ms=uint16_t(std::clamp<int64_t>(now-started,0,UINT16_MAX));
        noted=true;
        started=-1;
        return true;
    }
};
// Persist early attempts and the first complete reply in each lane.
// Afterwards checkpoint at most once a minute. Never write from BLE.
inline bool checkpoint(const Row &r,const Row &saved,int64_t elapsedMs) {
    if (r.boot!=saved.boot || elapsedMs>=60000) return true;
    for (unsigned lane=0;lane<2;++lane)
        if ((saved.count(lane)<2 && r.count(lane)>saved.count(lane)) ||
            (r.outcomes[lane][Both] && !saved.outcomes[lane][Both])) return true;
    return false;
}
}
