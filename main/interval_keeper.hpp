#pragma once
#include <cstdint>
namespace dial {
// Only observed drive-only replies count. Acceptance of the host API call
// by itself does not prove the negotiated interval ever changed.
class IntervalKeeper {
    int64_t last_=-1, next_=0, confirmBy_=-1;
    unsigned seq_=0, misses_=0;
    uint32_t slow_=0, fast_=0;
    bool confirmed_=false;
    void fail(int64_t now) {
        confirmBy_=-1;
        if (misses_<maxMisses) ++misses_;
        next_=now+(misses_==1?30000:60000);
    }
public:
    static constexpr unsigned needed=8, success=3, maxMisses=3, maxAttempts=8;
    static constexpr int normal=8, target=6; // 1.25 ms each
    uint32_t attempts=0, fallbacks=0, longest=0;
    void interrupted() {
        slow_=fast_=0;
        last_=-1;
        confirmed_=false;
        // Do not drop the budget, cooldown or an outstanding observation deadline.
    }
    void observe(unsigned seq,int64_t now,int units) {
        if (last_<0 || seq!=seq_+1 || now<=last_ || now-last_>400)
            slow_=fast_=0;
        last_=now; seq_=seq;
        if (confirmBy_>=0 && now>=confirmBy_) fail(now);
        if (units==target) {
            slow_=0;
            ++fast_;
            if (longest<fast_) longest=fast_;
            if (fast_>=success) {
                confirmed_=true;
                confirmBy_=-1;
                misses_=0;
            }
        } else if (units==normal) {
            fast_=0;
            if (++slow_>=success && confirmed_) {
                ++fallbacks;
                confirmed_=false;
            }
        } else {
            slow_=fast_=0;
        }
    }
    bool eligible(int64_t now,bool live,bool fresh,char gear,int units) const {
        return live && fresh && gear=='D' && units==normal && slow_>=needed &&
               last_>=0 && now>=last_ && now-last_<=300 && now>=next_ && confirmBy_<0 &&
               attempts<maxAttempts && misses_<maxMisses;
    }
    void record(int64_t now,bool submitted) {
        ++attempts;
        slow_=0;
        if (submitted) {
            confirmBy_=now+4000;
            next_=now+10000;
        } else fail(now);
    }
};
} // namespace dial
