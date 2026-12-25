#pragma once
#include <cstdint>
#include "ble_timing.hpp"
#include "interval_trial.hpp"

namespace dial {
// Phone-only recording, one coherent view per published speed. No USB required.
// Units on screen: B = request to complete reply, R = unpredicted speed,
// P = displayed integer minus R. phase advances even on equal samples.
struct PhoneView {
    static constexpr int blank=-10000;
    int ms=-1, raw=blank, offset=blank, phase=-1;
    bool report=false, shortTrial=false, logError=false;
    uint32_t drops=0;
    bool manual=false,selectedShort=false,saveError=false;
    static constexpr int halfW=68,halfH=26,cy=376;
    static constexpr int center(int which) { return which?309:157; }
    static constexpr int choiceAt(int x,int y) {
        if (y<cy-halfH || y>=cy+halfH) return -1;
        for (int i=0;i<2;i++) if (x>=center(i)-halfW && x<center(i)+halfW) return i;
        return -1;
    }
    uint32_t good=0, count=0;
    int means[5]{}; // tenths of a millisecond. Total over all, parts over good only.
    IntervalReport intervals{};
    bool operator==(const PhoneView&) const = default;
    int item(int i) const { return i==0 ? ms : i==1 ? raw : i==2 ? offset : phase; }
};

class PhoneTrip {
    struct Totals {
        uint64_t us[5]{};
        uint32_t good=0,count=0;
        IntervalTrial trial{};
        bool moved=false, ended=false;
    } trip;
    int rtt=-1, raw=-1, phase=0;
    bool fast=false;
    static int mean10(uint64_t sum,uint32_t n) {
        return n ? int((sum+50ULL*n)/(100ULL*n)) : -1;
    }
public:
    IntervalTrial &trial() { return trip.trial; }
    void invalidate() { raw=-1; rtt=-1; }
    void accept(char gear,int speed,bool zero) {
        invalidate();
        if (gear!='D') trip.trial.keeper.interrupted();
        if (gear=='P' && speed==0 && zero) trip.ended=true;
        if (gear=='D') {
            if (trip.ended) trip={};
            if (speed>0 && speed<=280) trip.moved=true;
        }
    }
    void observe(const BlePollTiming &t,unsigned seq,int64_t request,int64_t last,
                 char gear,int speed,bool withCharge,int units=0) {
        invalidate();
        if (speed<0 || speed>280 || request<0 || last<request || last-request>60000000) return;
        raw=speed;
        phase^=1;
        fast=units==IntervalTrial::target;
        rtt=int((last-request+500)/1000);
        if (gear!='D' || withCharge || trip.ended || trip.count>=9999999) return;
        ++trip.count;
        trip.us[0]+=uint64_t(last-request);
        if (!t.matches(seq,request,last) || t.firstWrite<request || t.lastAck<t.firstWrite ||
            t.firstRx<t.lastAck || last<t.firstRx || t.payload<20 || t.payload>244 ||
            t.txBytes<=0 || t.txCount!=(t.txBytes+t.payload-1)/t.payload) return;
        trip.trial.add(t,units);
        ++trip.good;
        trip.us[1]+=uint64_t(t.firstWrite-request);
        trip.us[2]+=uint64_t(t.lastAck-t.firstWrite);
        trip.us[3]+=uint64_t(t.firstRx-t.lastAck);
        trip.us[4]+=uint64_t(last-t.firstRx);
    }
    PhoneView view(char gear,int speed,int shown,bool zero) const {
        PhoneView v;
        if (speed<0 || speed>280 || shown<0 || shown>280) return v;
        if (gear=='P' && speed==0 && zero && trip.ended && trip.moved && trip.count) {
            v.intervals=trip.trial.report();
            v.report=true;
            v.good=trip.good;
            v.count=trip.count;
            for (int i=0;i<5;++i) v.means[i]=mean10(trip.us[i],i?trip.good:trip.count);
            return v;
        }
        v.raw=speed;
        v.offset=shown-speed;
        if (speed==raw && rtt>=0) { v.ms=rtt; v.phase=phase+(fast?2:0); }
        return v;
    }
};
} // namespace dial
