#pragma once
#include <algorithm>
#include <atomic>
#include <cstdint>

namespace dial::diag69 {
// The radio host only increments a counter. Everything in Trace belongs to
// the controller. No USB, flash, heap allocation or additional car requests.
inline std::atomic<uint32_t> inboxDrops{0};
struct Record {
    uint32_t w[60]{};
    uint32_t digest() const {
        uint32_t h=2166136261u;
        auto p=reinterpret_cast<const unsigned char*>(w);
        for (unsigned i=0;i<59*sizeof(uint32_t);++i) h=(h^p[i])*16777619u;
        return h;
    }
    bool valid() const {
        return w[0]==6901 && w[1] && w[2] && w[2]<=w[1] && w[3] &&
               w[6]<=3 && w[19]<=9 && w[59]==digest();
    }
};
struct Bin {
    uint32_t start=0;
    uint8_t signal=128, good=0, errors=0, interval=0;
    uint8_t write=0, ack=0, rx=0, speed=0;
    unsigned spacing=0, busy=0, ble=0, imu=0;
    static uint32_t pack(unsigned a,unsigned b,unsigned c,unsigned d) {
        return a|(b<<8)|(c<<16)|(d<<24);
    }
    void store(uint32_t *p) const {
        p[0]=start;
        p[1]=pack(signal,good,errors,interval);
        p[2]=pack(write,ack,rx,speed);
        p[3]=std::min(spacing,4095u)|(std::min(busy,1023u)<<12)|
             (std::min(ble,31u)<<22)|(std::min(imu,31u)<<27);
    }
    static void increment(uint8_t &v) { if (v<255) ++v; }
};
class Trace {
    Bin bins[9]{};
    unsigned count=0, head=0;
    int64_t slot=-1, entry=-1, failure=-1;
    Record row{};
    uint32_t boot=0, reason=0;
    bool interim=false;
    static unsigned ms(int64_t us) { return unsigned(std::min<int64_t>(us/1000,UINT32_MAX-1)); }
    uint32_t elapsed(int64_t us) const { return us<failure?0:ms(us-failure); }
    Bin &at(int64_t us) {
        auto n=us/500000;
        if (slot<0 || n-slot>=9) {
            slot=slot<0?n:n-8;
            head=0; count=1; bins[0]={}; bins[0].start=uint32_t(slot*500);
        }
        while (slot<n) {
            head=(head+1)%9;
            count=std::min(9u,count+1);
            bins[head]={}; bins[head].start=uint32_t(++slot*500);
        }
        return bins[head];
    }
  public:
    void init(uint32_t id,uint32_t reset) { boot=id; reason=reset; }
    void newLink() { slot=entry=-1; count=0; }
    void enter(int64_t now,unsigned depth,unsigned motion,uint32_t sample=0) {
        auto &b=at(now);
        if (entry>=0) b.spacing=std::max(b.spacing,ms(now-entry));
        entry=now;
        b.ble=std::max(b.ble,depth);
        b.imu=std::max(b.imu,motion);
        if (sample) {
            b.interval=uint8_t(sample>>8);
            auto v=uint8_t(sample);
            if (v==128) Bin::increment(b.errors);
            else { b.signal=v; Bin::increment(b.good); }
        }
    }
    void leave(int64_t now) {
        if (entry<0) return;
        auto &b=at(now);
        b.busy=std::max(b.busy,ms(now-entry));
    }
    void submitted(int64_t now) { Bin::increment(at(now).write); }
    void acked(int64_t now) { Bin::increment(at(now).ack); }
    void received(int64_t now) { Bin::increment(at(now).rx); }
    void accepted(int64_t now,int units) {
        auto &b=at(now);
        if (units>0 && units<256) b.interval=uint8_t(units);
        Bin::increment(b.speed);
    }
    bool pending() const { return failure>=0; }
    void freeze(int64_t now,uint32_t id,uint32_t trip,uint32_t heap,uint32_t stack) {
        leave(now);
        at(now);
        failure=now; interim=false;
        row={};
        auto w=row.w;
        w[0]=6901; w[1]=id; w[2]=trip; w[3]=boot; w[4]=reason;
        w[5]=uint32_t(now/1000);
        std::fill(w+8,w+18,UINT32_MAX);
        w[19]=count;
        for (unsigned i=0;i<count;i++) bins[(head+10-count+i)%9].store(w+20+4*i);
        w[56]=heap; w[57]=stack; w[58]=inboxDrops.load();
    }
    void scan(int64_t now) {
        if (!pending()) return;
        auto w=row.w;
        if (!w[7]++) w[8]=elapsed(now);
        w[9]=elapsed(now);
        std::fill(w+10,w+16,UINT32_MAX);
    }
    void mark(unsigned index,int64_t now) {
        if (pending() && index>=10 && index<=16 && row.w[index]==UINT32_MAX)
            row.w[index]=elapsed(now);
    }
    void error(unsigned step,unsigned code) {
        if (pending()) row.w[17]=(step<<16)|(code&0xffffu);
    }
    bool overdue(int64_t now) const { return pending() && !interim && elapsed(now)>=15000; }
    Record snapshot(unsigned state,int64_t now) {
        row.w[6]=state;
        row.w[18]=elapsed(now);
        if (state==1) mark(16,now);
        if (state==1 || state==3) failure=-1;
        if (state==2) interim=true;
        row.w[59]=row.digest();
        return row;
    }
};
inline Trace trace;
} // namespace dial::diag69
