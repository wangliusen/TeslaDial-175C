#pragma once
#include "imu_predictor.hpp"
#include <algorithm>

namespace dial {
// Speed in km/h. The radio returns a bin; the latent speed need not be an integer.
// Project and condition at observation time, then use only IMU samples already in hand.
struct BinVelocity {
    float mean=0, var=0;
    static constexpr float r=.15f*.15f;
    void init(float y) { mean=y; var=r+1.f/12.f; }
    bool update(float y,float delta,float noise) {
        const float mu=mean+delta, p=var+noise;
        const float sd=std::sqrt(p+r);
        const float a=(y-.5f-mu)/sd,b=(y+.5f-mu)/sd;
        constexpr float h=.7071067812f;
        // Difference of tail probabilities is stable even when both CDFs approach 1.
        const float mass=.5f*(a>0 ? std::erfc(a*h)-std::erfc(b*h)
                                   : std::erfc(-b*h)-std::erfc(-a*h));
        if (!(mass>1.e-6f) || !(p>0.f)) { init(y); return false; }
        const float u=.3989422804f*std::exp(-.5f*a*a),v=.3989422804f*std::exp(-.5f*b*b);
        const float z=(u-v)/mass, k=p/(p+r);
        mean=mu+k*sd*z;
        var=p*(1.f-k*std::clamp(z*z-(a*u-b*v)/mass,0.f,1.f));
        if (!std::isfinite(mean) || !(var>0.f) || std::abs(mean-y)>.75f) {
            init(y); return false;
        }
        return true;
    }
};

// 40 points also cover the preceding observation for the filter update.
// This is a display observer only. The BLE speed, packet timing and logs stay raw.
class QuantizedPredictor final : public InertialDigit<MountProjection5,100000,true,true,true,true,16> {
    using Base=InertialDigit<MountProjection5,100000,true,true,true,true,16>;
public:
    struct Config {
        int ageMs=120;
        float process=.45f, first=.65f, second=1.70f, gate=.80f;
        bool filter=true;
    };
private:
    Config cfg_{};
    bool expired_=false, gentleOK_=false, mayRepeat_=false;
    int64_t leadAt_=-1;
    // Three aligned readings alone can be a transient. Also require an
    // uninterrupted 100 ms integral and a supported trailing half-window.
    bool aligned(int64_t now,int dir,float minA,float minDelta,float minTail=.38f) const {
        if (size_<4 || now<last_ || now-last_>25000) return false;
        for (int k=1;k<=4;k++) {
            const auto &s=samples_[(next_+slots-k)%slots];
            if (now-s.t>100000 || s.ax*dir<minA) return false;
        }
        float recent=0,tail=0;
        return estimate(now,recent) && recent*dir>=minDelta &&
            estimate(now,tail,last_-50000) && tail*dir>=minTail*recent*dir;
    }
    BinVelocity state_{};
    int64_t obs_=-1;
    float offset_=0.f;
    void forget() { obs_=-1; offset_=0.f; anchor_=-1; drift_=residual_=0.f; }
    // Propagate an independent sub-digit track with measured IMU increments.
    // Each valid BLE integer clamps the track to its quantization cell.
    // State at the observation epoch is separate from the most recent digit.
    int64_t anchor_=-1;
    float drift_=0.f, residual_=0.f;
    bool brakingLead_=false;
    void observeTrack(int64_t now,int before) {
        // Display tuning epochs (microseconds), not measured radio latency.
        // Anchor 240 ms before receipt; integrate to 105 ms behind the
        // last sample. The newer 105 ms serve as independent direction checks.
        const int64_t at=now-240000;
        float whole=0,back=0;
        if (at<0 || !estimate(now,back,at)) {
            anchor_=-1; residual_=drift_=0.f; return;
        }
        if (anchor_>=0 && at>anchor_ && before*change_>=0 &&
            estimate(now,whole,anchor_)) {
            const float dt=float(at-anchor_)*1.e-6f;
            const float innovation=residual_+whole-back+dt*drift_-float(change_);
            residual_=std::clamp(.62f*innovation,-.48f,.48f);
            drift_=std::clamp(drift_-.20f*innovation,-1.5f,1.5f);
        } else drift_=residual_=0.f;
        anchor_=at;
    }
    // Feed only fresh, agreeing motion to a live, speed-only transaction.
    // A duplicate may refine the track, never initiate a fresh advance.
    bool project(int64_t now) {
        if (anchor_<0 || !sign_ || !change_ || held_ || raw_<8 || raw_>64 ||
            last_<=received_ || now-last_>25000 || now<last_ ||
            last_-received_>175000 || std::abs(change_)>2 ||
            (!trend_ && !gentleOK_)) return false;
        const int64_t end=last_-105000;
        float all=0,tail=0,recent=0,wide=0,closing=0;
        if (end<=anchor_ || !estimate(now,all,anchor_) || !estimate(now,tail,end) ||
            !estimate(now,recent) || !estimate(now,wide,last_-220000) ||
            !estimate(now,closing,last_-50000)) return false;
        const int by=(digit_-raw_)*sign_;
        if (by<0 || by>=2 || (by && (leadAt_<0 || now-leadAt_<30000 || !trend_))) return false;
        const float minRate=(sign_<0 && raw_<=25) ? 4.5f : (by ? 4.f : 3.5f);
        if (recent*sign_<minRate*.10f || wide*sign_<minRate*.22f ||
            closing*sign_<minRate*.025f || closing*sign_<recent*sign_*.26f) return false;
        const float distance=(residual_+all-tail+drift_*float(end-anchor_)*1.e-6f)*sign_;
        const float confirm=(residual_+all+drift_*float(last_-anchor_)*1.e-6f)*sign_;
        if (distance<by+.62f || confirm<by+1.25f) return false;
        const int next=raw_+(by+1)*sign_;
        if (next<6 || next>65) return false;
        shift_=all-tail; leadAt_=now; mayRepeat_=false;
        digit_=next; lead_=true; held_=false;
        ++stats.gentle;
        return true;
    }
public:
#ifdef LAB65_REPLAY
    int eligible=0, updates=0, recovered=0;
    QuantizedPredictor()=default;
    explicit QuantizedPredictor(Config c):cfg_(c) {}
#endif
    struct Stats {
        uint32_t gentle=0, slowKept=0, repeatKept=0, repeatBack=0,
                 slowBack=0, partialBack=0, reversed=0, expired=0;
    } stats;
    bool expiredLead() const { return expired_; }
    void reset() {
        Base::reset(); forget(); expired_=gentleOK_=mayRepeat_=false; leadAt_=-1; brakingLead_=false;
    }

    int receive(unsigned seq,int64_t sent,int64_t now,int speed,int gear,bool valid) {
        const bool timely=valid && live_ && gear=='D' && speed>=6 && speed<=65 &&
            seq==seq_+1 && sent>=0 && sent>sent_ && sent-sent_<=400000 &&
            now>received_ && now-received_<=280000 && now>=sent && now-sent<=280000;
        const int by=digit_-raw_, previousDigit=digit_, before=change_;
        expired_=false;
        gentleOK_=timely && (speed-raw_)*before>=0 && std::abs(speed-raw_)==1 &&
                  speed>=7 && speed<65;
        const bool repeat=timely && lead_ && speed==raw_;
        // A short disturbance may interrupt a full integral. Only retain a single
        // *existing* step once, with two good post-disturbance samples. Never
        // create a new step from an unchanged BLE integer.
        const auto p=samples_[(next_+slots-1)%slots],q=samples_[(next_+slots-2)%slots];
        const bool pair=size_>=2 && q.t>=received_ && p.t>q.t && p.t-q.t<=25000 &&
            now>=p.t && now-p.t<=25000 && now-q.t<=50000;
        const bool bridge=repeat && !held_ && std::abs(by)==1 && before*by>0 &&
            pair && p.ax*by>.50f && q.ax*by>.50f;
        const int dir=(by>0)-(by<0);
        const bool reversed=repeat && pair && p.ax*dir<-.80f && q.ax*dir<-.80f;
        // A stale or skipped reply cannot extend a prediction. A late duplicate
        // may retain just one existing step. A second duplicate additionally
        // needs a continuing integral and a bounded lead age at renewal.
        const bool linked=valid && live_ && lead_ && gear=='D' && speed>=6 && speed<=65 &&
            seq==seq_+1 && sent>=0 && sent>sent_ && sent-sent_<=400000 &&
            now>received_ && now-received_<=400000 && now>=sent && now-sent<=400000;
        const int delta=speed-raw_;
        const bool one=linked && !delta && std::abs(by)==1 && leadAt_>=0 && now>=leadAt_;
        const bool firstDuplicate=one && timely && !held_ && before*by>0;
        const bool slow=one && !timely && !held_ && before*by>0 &&
            now-sent<=380000 && now-received_<=380000 && aligned(now,dir,.28f,.22f);
        const bool continued=one && mayRepeat_ && timely && held_ && before==0 &&
            now-leadAt_<=430000 && aligned(now,dir,.30f,.23f);
        // A brief flattening of deceleration may straddle a quantized packet.
        // Keep just the existing -1 once, only with fresh, non-reversing motion.
        float recentBrake=0,shortBrake=0;
        const bool coast=one && by==-1 && !held_ && before<0 && brakingLead_ &&
            pair && !reversed && now-sent<=380000 && now-received_<=380000 &&
            now-leadAt_<=350000 && p.ax<.42f && q.ax<.42f &&
            estimate(now,shortBrake,last_-50000) && shortBrake<=.025f &&
            (estimate(now,recentBrake) ? recentBrake<=.035f :
                (timely && size_>=4 && now-leadAt_<=260000 && shortBrake<=0.f));
        brakingLead_=false;
        Base::receive(seq,sent,now,speed,gear,valid);
        if (reversed) { digit_=raw_; lead_=held_=false; }
        else if (bridge && !lead_) {
            digit_=previousDigit;
            lead_=held_=true;
#ifdef LAB65_REPLAY
            ++recovered;
#endif
        }
        const bool coastOnly=coast && !lead_ && !slow && !continued;
        if (!lead_ && (slow || continued || coast)) {
            digit_=previousDigit;
            lead_=held_=true;
            if (!timely) ++stats.slowKept; else ++stats.repeatKept;
        }
        if (linked && !lead_ && (previousDigit-speed)*by>0) {
            if (delta*by<0 || reversed) ++stats.reversed;
            else if (delta) ++stats.partialBack;
            else if (!timely) ++stats.slowBack;
            else ++stats.repeatBack;
        }
        mayRepeat_=firstDuplicate && lead_ && !coastOnly;
        if (!lead_) leadAt_=-1;
        const auto obs=now-int64_t(cfg_.ageMs)*1000;
        if (!timely || !ready(now) || std::abs(change_)>3 || obs<0) {
            forget(); return digit_;
        }
#ifdef LAB65_REPLAY
        ++eligible;
#endif
        float hist=0,back=0;
        if (cfg_.filter && obs_>=0 && obs>obs_ && before*change_>=0 &&
            estimate(now,hist,obs_) && estimate(now,back,obs)) {
            // Both integrals end at the same sample, so there is no double counting.
            const float noise=cfg_.process*cfg_.process*float(obs-obs_)/210000.f;
            if (state_.update(speed,hist-back,noise)) {
#ifdef LAB65_REPLAY
                ++updates;
#endif
            }
        } else state_.init(speed);
        observeTrack(now,before);
        obs_=obs;
        offset_=std::clamp(state_.mean-speed,-.5f,.5f);
        return digit_;
    }

    int tick(int64_t now) {
        const int old=digit_;
        const int y=advanceDigit(now);
        if (y!=old) brakingLead_=lead_ && y==raw_-1 && sign_<0 && !held_;
        return y;
    }
private:
    int advanceDigit(int64_t now) {
        if (received_<0 || now<received_ || now-received_>400000) {
            if (lead_ && received_>=0 && now>received_+400000 && digit_!=raw_) {
                expired_=true;
                ++stats.expired;
            }
            forget(); leadAt_=-1; brakingLead_=false;
            return Base::tick(now);
        }
        if (obs_<0) return Base::tick(now);
        if (!due_) return digit_;
        if (now>received_+180000) { due_=0; return digit_; }
        if (last_<=evaluated_ || now<last_) return digit_;
        if (last_>=received_+1000 && project(now)) { evaluated_=last_; return digit_; }
        // Permit just the first step before 20 ms on a continuing trend.
        // The newest sample must postdate the reply. Keep the full distance
        // test below. This cannot start from a repeated or reversed reading.
        if (last_<due_) {
            // A three-unit BLE step must keep its usual dwell before advancing.
            if (!trend_ || std::abs(change_)>=3 || digit_!=raw_ || last_<received_+1000 ||
                size_<3 || now-last_>25000) return digit_;
            for (int k=1;k<=3;k++) {
                const auto &s=samples_[(next_+slots-k)%slots];
                if (now-s.t>75000 || s.ax*sign_<.60f) return digit_;
            }
            float delta=0;
            if (!estimate(now,delta) || delta*sign_<.55f) return digit_;
        }
        evaluated_=last_;
        // A single-step, same-direction move is eligible only after the BLE
        // integer changed. Use 200/100/50 ms signed integrals: if motion
        // is fading over the last 50 ms, leave timing to the normal path.
        // 49.5% rather than an exact half keeps a flat slope deterministic
        // with float integration and permits 1% variation of the tail mean.
        // Never extrapolate from duplicates or an IMU alone.
        if (gentleOK_ && digit_==raw_ && last_-received_>=50000 && last_-received_<=140000 &&
            aligned(now,sign_,.25f,.26f,.495f)) {
            float motion=0,anchored=0,prior=0;
            if (estimate(now,prior,last_-200000) && prior*sign_>=.52f &&
                estimate(now,motion,obs_) && estimate(now,anchored,received_-100000) &&
                anchored*sign_>=.44f && (motion+offset_)*sign_>=.64f) {
                shift_=motion;
                leadAt_=now; digit_+=sign_; lead_=true; held_=false;
                ++stats.gentle;
                return digit_;
            }
        }
        float recent=0;
        const float threshold=raw_<=25 ? (trend_ && sign_>0 ? .35f : .425f)
                                        : (trend_ ? .30f : .425f);
        float anchor=0;
        const auto p=samples_[(next_+slots-1)%slots],q=samples_[(next_+slots-2)%slots];
        const bool supported=!(raw_<=25 && sign_<0) && shortSupport(now,sign_) &&
            p.ax*sign_>.50f && q.ax*sign_>.50f;
        if (!estimate(now,recent) || recent*sign_<threshold*(supported?cfg_.gate:1.f) ||
            !estimate(now,shift_,obs_) || !estimate(now,anchor,received_-100000)) return digit_;
        const float distance=(shift_+offset_)*sign_;
        // A positive bin correction is not proof of continued motion. When
        // acceleration is weak and falling, demand the unassisted 100 ms
        // observer's evidence as well. The two halves use the same endpoint.
        if (distance<(supported?cfg_.first:.65f) || anchor*sign_<.50f) return digit_;
        if (recent*sign_<.40f && (anchor*sign_<.65f || recent*sign_<threshold)) {
            float tail=0;
            if (!estimate(now,tail,last_-50000) || (2.f*tail-recent)*sign_<0.f) return digit_;
        }
        // Reaching a second digit needs an independent minimum amount of motion.
        // Show the intermediate digit for at least one IMU tick.
        int steps=distance>=cfg_.second && anchor*sign_>=1.50f && digit_!=raw_ ? 2 : 1;
        if ((sign_<0 && raw_==6) || (sign_>0 && raw_==65)) steps=1;
        const int next=raw_+steps*sign_;
        if ((next-digit_)*sign_>0) {
            mayRepeat_=false; leadAt_=now; digit_=next; lead_=true; held_=false;
        }
        return digit_;
    }
};
} // namespace dial
