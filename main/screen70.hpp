#pragma once
#include "storage69.hpp"
#include <atomic>
#include <cstring>
#include <cstdio>

namespace dial::screen70 {
// The renderer and LCD worker only enqueue. One low priority consumer owns
// the ring, runs the NVS calls and emits an extension after L67 and L69.
enum Type : unsigned {
    Intercept=1, SignalError, ManualSleep, TimerSleep, KeyWake, TouchWake,
    AutoWake, CommandError, CommandRecovered, LateDma, DmaRecovered, DrawFailed
};
struct Context {
    uint32_t stage=0,gear=0,speed=0,light=0,flags=0,trip=0;
};
struct Row {
    uint32_t w[16]{};
    uint32_t digest() const {
        uint32_t h=2166136261u;
        auto bytes=reinterpret_cast<const unsigned char*>(w);
        for(unsigned i=0;i<60;i++) h=(h^bytes[i])*16777619u;
        return h;
    }
    bool valid() const {return w[0]==7001 && w[1] && w[2] && w[4]>=1 && w[4]<=12 && w[15]==digest();}
};
static_assert(sizeof(Row)==64);
inline constexpr unsigned capacity=12;
inline constexpr const char *space="lab70screen";
inline Row ring[capacity]{};
inline std::atomic<bool> ready{false};
inline std::atomic<uint32_t> lastFrame{UINT32_MAX},trip{0},skipped{0};
inline uint32_t token=0,reason=0,serial=0,errors=0;
inline QueueHandle_t inbox=nullptr;
inline bool writable=false;
inline void key(char (&name)[8],unsigned index){
    std::snprintf(name,sizeof(name),"s%02u",index);
}
inline void init(uint32_t boot,uint32_t reset) {
    token=boot; reason=reset;
    nvs_handle_t h{};
    const auto rc=nvs_open(space,NVS_READONLY,&h);
    writable=rc==ESP_OK || rc==ESP_ERR_NVS_NOT_FOUND;
    if(!writable) ++errors;
    if(rc==ESP_OK) {
        for(unsigned i=0;i<capacity;++i) {
            char name[8];key(name,i);
            Row r{};
            size_t len=sizeof r;
            auto status=nvs_get_blob(h,name,&r,&len);
            if(status==ESP_ERR_NVS_NOT_FOUND) continue;
            if(status!=ESP_OK || len!=sizeof r || !r.valid() || (r.w[1]-1)%capacity!=i) {
                ++errors;
                if(status!=ESP_OK || len!=sizeof r || r.w[0]!=7001) writable=false;
                continue;
            }
            ring[i]=r;
            serial=std::max(serial,r.w[1]);
        }
        nvs_close(h);
        // An interrupted replacement may have left a stale key one lap behind.
        for (auto &r:ring) if (r.w[1] && serial-r.w[1]>=capacity) {
            r={}; ++errors;
        }
    }
    inbox=xQueueCreate(8,sizeof(Row));
    if(!inbox) ++errors;
    ready.store(true);
}
inline void note(const Context &ctx,uint32_t ms,Type type,uint32_t a=0,uint32_t b=0) {
    if(!ready.load() || !inbox) {++skipped;return;}
    const auto last=lastFrame.load();
    const auto age=last==UINT32_MAX ? UINT32_MAX : (ms-last<0x80000000u?ms-last:0);
    const Row r{{7001,0,token,ms,unsigned(type),ctx.stage,ctx.gear,ctx.speed,ctx.light,ctx.flags,
                 a,b,age,reason,ctx.trip,0}};
    if(xQueueSend(inbox,&r,0)!=pdTRUE) ++skipped;
}
inline bool save(unsigned i) {
    if(!writable) return false;
    // Keep room for all missing L67 / L69 entries as well as the settings reserve.
    unsigned reserve=160+3+4;
    for(const auto &x:road66::ring) if(!x.valid()) reserve+=(sizeof(x)+31)/32+2;
    for(const auto &e:diag69::storage::entries) if(!e.record.valid()) reserve+=(sizeof(e)+31)/32+2;
    nvs_stats_t stat{};
    if(nvs_get_stats(nullptr,&stat)!=ESP_OK || stat.free_entries<reserve) return false;
    nvs_handle_t h{};
    if(nvs_open(space,NVS_READWRITE,&h)!=ESP_OK) return false;
    char name[8]; key(name,i);
    Row read{}; size_t len=sizeof read;
    const bool ok=nvs_set_blob(h,name,&ring[i],sizeof(Row))==ESP_OK && nvs_commit(h)==ESP_OK &&
        nvs_get_blob(h,name,&read,&len)==ESP_OK && len==sizeof read && read.valid() &&
        std::memcmp(&read,&ring[i],len)==0;
    nvs_close(h);
    return ok;
}
inline void service() {
    if(!ready.load() || !inbox) return;
    Row r{};
    if(xQueueReceive(inbox,&r,0)!=pdTRUE) return;
    if(serial==UINT32_MAX) {++errors;return;}
    r.w[1]=++serial;
    r.w[15]=r.digest();
    if(!r.valid()){++errors;return;}
    const unsigned i=(serial-1)%capacity;
    ring[i]=r;
    if(!save(i)) ++errors;
}
inline void report() {
    if(!ready.load()) return;
    unsigned count=0,last=0;
    for(const auto &r:road66::ring) if(r.valid()) last=std::max(last,unsigned(r.id));
    for(const auto &r:ring) if(r.valid()) ++count;
    nvs_stats_t stats{};
    if(nvs_get_stats(nullptr,&stats)!=ESP_OK) {++errors;stats.free_entries=0;}
    const auto lost=skipped.load();
    char buf[160];
    auto header=[&](char tag) {
        std::snprintf(buf,sizeof(buf),"L70,%c,%u,%u,%u,%u,%u,%u,%u",tag,unsigned(token),unsigned(reason),
                      count,unsigned(errors),unsigned(lost),unsigned(stats.free_entries),last);
        road66::line(buf);
    };
    header('H');
    for(unsigned j=0;j<capacity;j++){
        const auto &r=ring[(serial%capacity+j)%capacity];
        if(!r.valid()) continue;
        const auto p=reinterpret_cast<const uint8_t*>(&r);
        constexpr char hex[]="0123456789abcdef";
        std::memcpy(buf,"L70,R,",6);
        for(unsigned i=0;i<sizeof(r);++i){
            buf[6+2*i]=hex[p[i]>>4];buf[7+2*i]=hex[p[i]&15];
        }
        buf[6+2*sizeof(r)]=0;
        road66::line(buf);
    }
    header('Z');
    std::fflush(stdout);
}
} // namespace dial::screen70
