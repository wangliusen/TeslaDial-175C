#pragma once
#include <algorithm>
#include <cstdint>

namespace dial {
// A write can fail before the owner dequeues DISCONNECT. Keep the first
// callback by connection generation. The owner copies it under a short lock.
// All timestamps are esp_timer microseconds. No peer identifiers are saved.
struct Gap67 {
    uintptr_t tag=0;
    int64_t at=-1, closeAt=-1;
    uint32_t code=UINT32_MAX, units=0, latency=0, supervision=0, closeResult=UINT32_MAX;
    void begin(uintptr_t current) { *this={}; tag=current; }
    void capture(uintptr_t origin,int64_t now,int why,unsigned interval,unsigned delay,unsigned timeout) {
        if (!tag || tag!=origin || at>=0) return;
        at=now;
        code=uint32_t(why);
        units=interval;
        latency=delay;
        supervision=timeout;
    }
    void closing(uintptr_t origin,int64_t now,int result) {
        if (tag==origin) { closeAt=now; closeResult=uint32_t(result); }
    }
    void describe(uintptr_t expected,int64_t failed,int64_t checked,uint32_t *out) const {
        const bool matched=tag && tag==expected;
        const bool known=matched && at>=0;
        // If local termination came first, the event alone cannot establish origin.
        out[0]=known?code:UINT32_MAX;
        out[1]=!known?0:(closeAt>=0 && at>=closeAt)?3:at<=failed?1:2;
        out[2]=known?uint32_t(std::min<int64_t>(at>failed?at-failed:failed-at,UINT32_MAX-1)):UINT32_MAX;
        out[3]=known?units:0;
        out[4]=known?latency:UINT32_MAX;
        out[5]=known?supervision:0;
        out[6]=matched?closeResult:UINT32_MAX;
        out[7]=checked<failed?UINT32_MAX:uint32_t(std::min<int64_t>((checked-failed)/1000,UINT32_MAX-1));
    }
};
} // namespace dial
