#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

// Lab5 through lab6.4. This observer owns a DISPLAY digit only. All clocks are monotonic
// device microseconds. No camera input, vehicle commands or persistent state.
namespace dial {
struct Axes5 {
    float x{}, y{}, z{};
    Axes5 operator+(Axes5 b) const { return {x+b.x,y+b.y,z+b.z}; }
    Axes5 operator-(Axes5 b) const { return {x-b.x,y-b.y,z-b.z}; }
    Axes5 operator*(float k) const { return {x*k,y*k,z*k}; }
    float dot(Axes5 b) const { return x*b.x+y*b.y+z*b.z; }
    float squared() const { return dot(*this); }
    Axes5 cross(Axes5 b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    Axes5 unit() const { return *this*(1.f/std::sqrt(squared())); }
};

// Fixed mount, glass facing driver. Follow pitch changes with the bias-corrected
// gyro. Bound drift toward the stationary mount, never learn gravity from a
// sustained drive acceleration. Projection is upstream of the animation filter.
struct MountProjection5 {
    Axes5 gravity{};
    void init(Axes5 up, Axes5) { gravity=up; }
    float update(Axes5 a, Axes5 rate, float dt, Axes5 up, Axes5 front) {
        gravity=(gravity+gravity.cross(rate)*(.01745329252f*dt)+(up-gravity)*dt).unit();
        return (a-gravity).dot(front);
    }
};

template<class Projection = MountProjection5, int windowUs = 100000, bool continuousImu = false,
         bool guardedFast = false, bool guardedRepeat = false, bool latePartial = false,
         int extraSlots = 0>
class InertialDigit {
    friend class QuantizedPredictor;
    static_assert(!guardedFast || continuousImu);
    static_assert(!guardedRepeat || guardedFast);
    static_assert(!latePartial || guardedRepeat);
    static_assert(windowUs >= 50000 && windowUs <= 100000);
    struct Point { int64_t t; float ax; };
    // At 16 ms or more per sample, 24 points cover 100 ms before receipt
    // plus 180 ms afterwards, including the fractional oldest interval.
    static constexpr int slots = (continuousImu ? 24 : 12) + extraSlots;
    Point samples_[slots]{};
    int next_=0, size_=0, still_=0, zeroPackets_=0;
    bool parked_=false;
    int64_t last_=-1, stillStart_=0, stopped_=-1;
    Axes5 up_{}, front_{}, bias_{}, mean_{}, rateMean_{};
    Projection projection_{};
    bool calibrated_=false;
    int raw_=-1, digit_=-1, change_=0, sign_=0;
    int64_t received_=-1, sent_=-1, due_=0, pending_=0;
    unsigned seq_=0;
    bool live_=false, lead_=false, trend_=false;
    int64_t evaluated_=-1;
    bool held_=false;
    float shift_=0;
    int support_=0;

    // Only for retaining an existing one-digit lead on one duplicate. A bump
    // may invalidate a complete 100 ms integral, but cannot start a new lead.
    bool shortSupport(int64_t now, int lead) const {
        if (support_<3 || std::abs(lead)!=1 || last_>now) return false;
        const auto p=samples_[(next_+slots-1)%slots];
        const auto q=samples_[(next_+slots-2)%slots];
        const auto r=samples_[(next_+slots-3)%slots];
        return r.t>=received_ && r.t<q.t && q.t<p.t && p.t<=now &&
               now-p.t<=35000 && now-r.t<=100000 &&
               p.t-q.t<=45000 && q.t-r.t<=45000 &&
               p.ax*lead>0 && q.ax*lead>0 && r.ax*lead>0 &&
               (p.ax+q.ax+r.ax)*lead>.60f;
    }

    void learn(int64_t t, Axes5 a, Axes5 rate) {
        if (stopped_<0 || t<stopped_ || t-stopped_>(parked_?750000:400000) || rate.squared()>36.f ||
            a.squared()<.81f || a.squared()>1.21f ||
            (still_ && ((a-mean_).squared()>.0004f || (rate-rateMean_).squared()>4.f))) {
            still_=0;
            return;
        }
        if (!still_) { stillStart_=t; mean_=a; rateMean_=rate; }
        const float w=1.f/float(++still_);
        mean_=mean_+(a-mean_)*w;
        rateMean_=rateMean_+(rate-rateMean_)*w;
        if (t-stillStart_<1100000 || still_<45 || zeroPackets_<3) return;
        still_=size_=0;
        up_=mean_.unit();
        const float span=std::sqrt(up_.x*up_.x+up_.y*up_.y);
        calibrated_=span>.80f;
        if (!calibrated_) return;
        front_={up_.x*up_.z/span,up_.y*up_.z/span,-span};
        bias_=rateMean_;
        projection_.init(up_,front_);
    }

    // Trapezoids on measured dt, including a fractional oldest interval.
    // The integration endpoint is the last *available* sensor sample.
    bool estimate(int64_t now, float &kmh, int64_t from=-1) const {
        if (!calibrated_ || size_<3 || last_>now || now-last_>35000) return false;
        const int64_t start=from>=0?from:last_-windowUs;
        if (start>=last_) return false;
        int k=(next_+slots-1)%slots;
        float area=0;
        for (int i=1; i<size_; ++i) {
            const auto b=samples_[k];
            k=(k+slots-1)%slots;
            const auto a=samples_[k];
            const int64_t dt=b.t-a.t, n=b.t-(a.t>start?a.t:start);
            if (dt<=0 || dt>45000 || n<=0 || n>dt) return false;
            area+=float(n)*(b.ax+.5f*(a.ax-b.ax)*(float(n)/float(dt)));
            if (a.t<=start) {
                kmh=area*3.6e-6f;
                return std::isfinite(kmh);
            }
        }
        return false;
    }

    void advance(int64_t now) {
        if (!due_ || now<due_) return;
        if (now>received_+180000) { due_=0; return; }
        if (last_<due_ || last_<=evaluated_ || now<last_) return;
        evaluated_=last_;
        float recent=0;
        // Current acceleration must still support the raw direction. Use
        // a single integral anchored to the BLE sample for the digit itself.
        // Require sustained recent motion AND enough integrated displacement.
        // Low-speed braking keeps the stricter gate even on a steady trend.
        const float threshold=guardedFast
            ? (raw_<=25 ? (trend_ && sign_>0 ? .35f : .425f) : (trend_ ? .30f : .425f))
            : (raw_<=25 ? .50f : (trend_ ? .35f : .45f));
        if (received_<windowUs || !estimate(now,recent) || recent*sign_<threshold ||
            !estimate(now,shift_,received_-windowUs)) return;
        const float change=shift_*sign_;
        if (change<(guardedFast ? .65f : .50f)) return;
        int steps=change>=1.50f?2:1;
        if ((sign_<0 && raw_==6) || (sign_>0 && raw_==65)) steps=1;
        const int next=raw_+steps*sign_;
        // No reversal within a single observation. A new raw observation
        // always has precedence, including a real change of direction.
        if ((next-digit_)*sign_>0) {
            digit_=next;
            lead_=true;
            held_=false;
        }
    }
public:
    // A radio state change invalidates every speed/timer and integration
    // interval. Retain only the fixed mount calibration for this boot.
    void reset() {
        live_=lead_=trend_=false;
        held_=false;
        evaluated_=-1;
        received_=sent_=stopped_=last_=-1;
        due_=pending_=0;
        raw_=digit_=-1;
        change_=sign_=still_=size_=zeroPackets_=support_=0;
        shift_=0;
        if (calibrated_) projection_.init(up_,front_);
    }
    bool calibrated() const { return calibrated_; }
    bool ready(int64_t t) const { float shift; return estimate(t,shift); }
    float shift() const { return shift_; }
    int64_t deadline() const { return continuousImu?0:due_; }
    bool sampling() const { return continuousImu && due_!=0; }

    void motion(int64_t t, Axes5 a, Axes5 rate) {
        if (t<=last_ || t<0 || !std::isfinite(a.squared()) || !std::isfinite(rate.squared())) {
            size_=still_=support_=0; return;
        }
        const auto dt=t-last_;
        const bool restart=last_<0 || dt>45000;
        last_=t;
        if (restart) {
            still_=size_=support_=0;
            if (calibrated_) projection_.init(up_,front_);
        }
        learn(t,a,rate);
        if (!calibrated_) return;
        const auto omega=rate-bias_;
        if (a.squared()<.55f || a.squared()>1.70f || omega.squared()>35.f*35.f) {
            size_=support_=0;
            projection_.init(up_,front_);
            return;
        }
        const float acceleration=9.80665f*projection_.update(a,omega,restart?0.f:float(dt)*1e-6f,up_,front_);
        if (!std::isfinite(acceleration) || std::abs(acceleration)>5.f || omega.squared()>8.f*8.f) {
            size_=support_=0; return;
        }
        if (std::abs(a.dot(up_)-1.f)>.14f || std::abs(a.dot(up_.cross(front_)))>.23f) {
            size_=0; return;
        }
        samples_[next_]={t,acceleration};
        if constexpr (guardedFast) { if (support_<3) ++support_; }
        next_=(next_+1)%slots;
        if (size_<slots) ++size_;
    }

    int receive(unsigned seq, int64_t sent, int64_t now, int speed, int gear, bool valid) {
        const bool fresh=valid && sent>=0 && now>=sent && now-sent<=400000;
        // P polls are 450 ms apart. Only the stationary calibration window
        // gets this allowance. Speed prediction always uses the shorter limits.
        parked_=gear=='P';
        if (fresh && (gear=='D' || parked_) && speed==0) {
            if (stopped_<0 || now<=stopped_ || now-stopped_>(parked_?750000:400000))
                still_=zeroPackets_=0;
            if (zeroPackets_<3) ++zeroPackets_;
            stopped_=now;
        } else {
            stopped_=-1;
            still_=zeroPackets_=0;
        }
        const bool usable=fresh && gear=='D' && speed>=0 && speed<=280;
        const bool continuous=usable && live_ && seq==seq_+1 && sent>sent_ &&
            sent-sent_<=400000 && now>received_ && now-received_<=400000;
        const int delta=continuous?speed-raw_:0;
        const bool timely=continuous && now-received_<=280000 && now-sent<=280000;
        bool hold=timely && lead_ && delta==0 && ready(now);
        if constexpr (continuousImu) {
            // If 30 -> 32 was predicted and the next speed is 31, keep 32
            // briefly. Never chase a duplicate, or bridge one a second time.
            const int advanceBy=digit_-raw_;
            // A partial catch-up is independently supported by the new
            // car reading. Requiring a full second sensor window here could
            // force 40->42->41->42 on a bump. No new lead is issued on a bump.
            const bool partial=delta*advanceBy>0 && last_>=0 && now>=last_ && now-last_<=35000;
            // Only retain an existing single lead, never initiate one.
            const auto p=samples_[(next_+slots-1)%slots],q=samples_[(next_+slots-2)%slots];
            const bool recovered=guardedRepeat && support_>=2 && std::abs(advanceBy)==1 &&
                q.t>=received_ && p.t>q.t && now>=p.t && now-p.t<=25000 &&
                now-q.t<=50000 && p.t-q.t<=25000 &&
                p.ax*advanceBy>1.f && q.ax*advanceBy>1.f;
            const bool firstRepeat=!held_ && (ready(now) || (guardedFast &&
                (shortSupport(now,advanceBy) || recovered)));
            // A partial catch-up consumed the hold only if the new motion is weak.
            float recent=0;
            const bool afterPartial=guardedRepeat && held_ && change_*advanceBy>0 &&
                shortSupport(now,advanceBy) && estimate(now,recent) &&
                recent*advanceBy>=.35f;
            const bool duplicate=delta==0 && (firstRepeat || afterPartial);
            hold=timely && lead_ && speed>5 && speed<=65 && (digit_-speed)*advanceBy>0 &&
                 (partial || duplicate);
            if constexpr (latePartial) {
                // A single late +1 on an existing +2 (or -1 on -2). Keep only
                // the digit already on screen. Require a fresh, same-direction
                // 100 ms integral and the three most recent valid samples.
                // 'timely' stays false: no new lead or repeat on the late reply.
                if (!timely && continuous && lead_ && partial && !held_ &&
                    speed>5 && speed<=65 && std::abs(delta)==1 && advanceBy==2*delta &&
                    shortSupport(now,delta) && estimate(now,recent) && recent*delta>=.35f) {
                    const auto age=std::max(now-received_,now-sent);
                    // Only retain a prior -2 when a slow but continuous -1
                    // catches up halfway. No new forecast or second extension.
                    const bool braking=delta==-1 && change_<0 && age<=390000 &&
                        recent<=-.50f && size_>=3 && now-p.t<=25000 &&
                        p.ax<-.8f && q.ax<-.8f && samples_[(next_+slots-3)%slots].ax<-.8f;
                    hold=age<=320000 || braking;
                }
            }
            held_=hold;
            evaluated_=now;
        }
        trend_=delta*change_>0;
        sign_=(delta>0)-(delta<0);
        change_=timely?delta:0;
        live_=usable;
        raw_=speed>=0 && speed<=280?speed:-1;
        received_=now;
        sent_=sent;
        seq_=seq;
        if (!hold) digit_=raw_;
        lead_=continuousImu && hold;
        pending_=due_=0;
        shift_=0;
        if (timely && speed>5 && speed<=65 && sign_ && std::abs(delta)<=3 && ready(now)) {
            pending_=now+((guardedFast || std::abs(delta)>=2) ? 20000 : 40000);
        }
        return digit_;
    }
    void request(unsigned seq, int64_t now, bool speedOnly) {
        due_=speedOnly && seq==seq_+1 && now>=received_ && now-received_<=12000 ? pending_ : 0;
        pending_=0;
    }
    int tick(int64_t now) {
        if (received_<0 || now<received_ || now-received_>400000) {
            pending_=due_=0;
            lead_=live_=held_=false;
            digit_=-1;
        } else if constexpr (continuousImu) {
            advance(now);
        } else if (due_ && now>=due_) {
            // Require a new raw change in the same direction as the integral.
            // Hysteresis for two successive same-direction BLE changes.
            const float threshold=raw_<=25 ? .50f : (trend_ ? .35f : .45f);
            if (now-due_<=20000 && estimate(now,shift_) && shift_*sign_>=threshold) {
                digit_=raw_+sign_;
                lead_=true;
            }
            due_=0;
        }
        return digit_;
    }
};
using ImuPredictor = InertialDigit<>;
using ContinuousPredictor = InertialDigit<MountProjection5,100000,true>;
using GuardedPredictor = InertialDigit<MountProjection5,100000,true,true>;
using RepeatGuardPredictor = InertialDigit<MountProjection5,100000,true,true,true>;
using LateGuardPredictor = InertialDigit<MountProjection5,100000,true,true,true,true>;
} // namespace dial
