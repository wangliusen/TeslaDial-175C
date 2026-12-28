#pragma once
#include <algorithm>
#include <cstdint>

namespace dial::ambient {
// x is 0.1 lx, measured at the lanyard opening. Interpolate between knots.
// These are panel percentages, not quantized steps or calibrated luminance.
constexpr int curve(int x) {
    struct Knot { int x, level; };
    constexpr Knot knots[]={{0,8},{10,9},{50,13},{150,20},{300,28},{700,38},
                            {1700,53},{5000,72},{12000,88},{30000,100}};
    Knot prev=knots[0];
    if(x<=0)return prev.level;
    for(Knot p:knots) {
        if(x<=p.x) {
            const int span=p.x-prev.x;
            return prev.level+((p.level-prev.level)*(x-prev.x)+span/2)/span;
        }
        prev=p;
    }
    return 100;
}

// One owner: the UI task. Layout::light stays at the user's last absolute
// choice for offline use and rollback. Only a completed swipe changes it.
class Control {
    int window[3]{}, index=0, count=0, votes=0;
    int base=0, reference=0, level=0, latest=0;
    int64_t last=-1, holdUntil=0, stepAt=0;
    bool anchorNext=false;
    void observe(int next) {
        latest=window[index]=next;
        index=(index+1)%3;
        if(count<3)++count;
        if(!base){base=next;return;}
        if(count<3)return;
        const auto mid=std::clamp(window[2],std::min(window[0],window[1]),
                                             std::max(window[0],window[1]));
        const int diff=mid-base;
        // At ~5 Hz, reject short shadows and single headlight spikes.
        if(diff>=3)votes=std::max(0,votes)+1;
        else if(diff<=-3)votes=std::min(0,votes)-1;
        else {votes=0;return;}
        if(votes>=2||votes<=-3){base=mid;votes=0;}
    }
public:
    static constexpr int expiryMs=1500, holdMs=2000;
    bool online(int64_t ms)const{return last>=0&&ms-last<expiryMs;}
    int nominal()const{return base;}
    int value(int fallback)const{return level?level:fallback;}
    // Keep the chosen value at the current light level, then interpolate
    // toward the ends of the range. Do not apply a fixed offset in sunlight.
    int target(int manual,int point)const{
        if(!point)return manual;
        if(!reference)return point;
        if(point==reference)return manual;
        const bool up=point>reference;
        const int width=up?100-reference:reference-1;
        const int distance=up?point-reference:reference-point;
        const int range=up?100-manual:manual-1;
        const int shift=(distance*range+width/2)/width;
        return manual+(up?shift:-shift);
    }
    // The low byte identifies the matching layout. Ignore stale or corrupt
    // anchors after a rollback or an interrupted write to the separate key.
    uint16_t preference(int manual)const{
        return reference?uint16_t((reference<<8)|manual):0;
    }
    void restore(uint16_t packed,int manual){
        const int ref=packed>>8;
        reference=(ref>=curve(0)&&ref<=100&&(packed&255)==manual)?ref:0;
    }
    void commit(int64_t ms,int manual) {
        reference=online(ms)?base:0;
        anchorNext=!reference;
        // A swipe made offline is the new reference when the first usable
        // sample returns. Never anchor it to the pre-disconnect environment.
        if(anchorNext)base=0;
        level=manual;
        holdUntil=ms+holdMs;
        stepAt=ms;
        count=index=votes=0;
    }
    void update(int64_t ms,int reading,int manual,bool dragging,bool firstFrame) {
        const bool stale=!online(ms);
        if(stale){count=index=votes=0;}
        // Consume samples throughout a touch, but don't learn a finger shadow.
        if(reading>=0){
            last=ms;
            if(!dragging&&ms>=holdUntil){
                observe(curve(reading));
                if(anchorNext){reference=base;anchorNext=false;}
            }
        }
        if(!base||dragging||ms<holdUntil||!online(ms)||anchorNext){
            stepAt=ms;
            return;
        }
        int dest=target(manual,base);
        // If the measured light reverses mid-ramp, stop at the new reading
        // while the median filter validates the reversal. Never keep climbing
        // toward a headlight that has already passed.
        if(level&&level<dest&&latest+3<=base)
            dest=std::clamp(target(manual,latest),level,dest);
        if(level&&level>dest&&latest>=base+3)
            dest=std::clamp(target(manual,latest),dest,level);
        if(!level){
            level=firstFrame?dest:manual;
            stepAt=ms;
        }
        if(level==dest){stepAt=ms;return;}
        // Use wall time, independent of LCD frame count or extra BLE wakeups.
        const int period=level<dest?20:40;
        const int elapsed=int(std::clamp<int64_t>(ms-stepAt,0,100));
        const int move=elapsed/period;
        if(move){
            level+=std::clamp(dest-level,-move,move);
            stepAt=ms-elapsed%period;
        }
    }
};
} // namespace dial::ambient
