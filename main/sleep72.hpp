#pragma once
#include "screen70.hpp"
#include <atomic>
#include <cstring>
#include <cstdio>

namespace dial::sleep72 {
// Producers only enqueue transition records. The telemetry task owns all ring
// state and persistence, so reporting and flash commits cannot race one another.
enum Type : unsigned {
    Suspect=1, Confirmed=2, Cancelled=3, Parked=4, Uncertain=5,
    Incomplete=6, Timer=7, Restored=8
};
struct Context {
    uint32_t stage=0,gear=0,speed=uint32_t(-9999),trip=0;
    uint32_t sleep=UINT32_MAX,lock=UINT32_MAX,presence=UINT32_MAX;
    uint32_t flags=0,age=UINT32_MAX,detail=0;
};
struct Row {
    uint32_t w[16]{};
    uint32_t digest() const {
        const auto p=reinterpret_cast<const unsigned char*>(w);
        uint32_t hash=2166136261u;
        for(unsigned i=0;i<15*sizeof(uint32_t);++i) hash=(hash^p[i])*16777619u;
        return hash;
    }
    bool valid() const {
        return w[0]==7201 && w[1] && w[2] && w[4]>=Suspect && w[4]<=Restored &&
               w[15]==digest();
    }
};
static_assert(sizeof(Row)==64);
inline constexpr unsigned capacity=10;
inline constexpr const char *space="lab72sleep";
inline Row ring[capacity]{};
inline std::atomic<bool> ready{false};
inline std::atomic<uint32_t> skipped{0};
inline QueueHandle_t inbox=nullptr;
inline uint32_t token=0,reason=0,serial=0,errors=0;
inline bool writable=false;
inline void key(char (&name)[8],unsigned index) {
    std::snprintf(name,sizeof(name),"e%02u",index);
}
// Called once per boot. Never creates a namespace, writes or erases at boot.
inline void init(uint32_t boot,uint32_t reset) {
    token=boot;reason=reset;
    nvs_handle_t h{};
    auto rc=nvs_open(space,NVS_READONLY,&h);
    writable=rc==ESP_OK || rc==ESP_ERR_NVS_NOT_FOUND;
    if(!writable) ++errors;
    if(rc==ESP_OK) {
        for(unsigned i=0;i<capacity;++i) {
            char name[8]; key(name,i);
            Row row{};
            size_t n=sizeof(row);
            const auto status=nvs_get_blob(h,name,&row,&n);
            if(status==ESP_ERR_NVS_NOT_FOUND) continue;
            if(status!=ESP_OK || n!=sizeof(row) || row.w[0]!=7201) {
                writable=false; ++errors; continue;
            }
            if(!row.valid() || (row.w[1]-1)%capacity!=i) { ++errors; continue; }
            ring[i]=row;
            serial=std::max(serial,row.w[1]);
        }
        nvs_close(h);
        // A failed overwrite may leave an obsolete entry in a valid slot.
        for(auto &r:ring) if(r.w[1] && serial-r.w[1]>=capacity) {
            r={}; ++errors;
        }
    }
    inbox=xQueueCreate(8,sizeof(Row));
    if(!inbox) ++errors;
    ready.store(true);
}
inline void note(const Context &ctx,uint32_t ms,Type type) {
    if(!ready.load() || !inbox) { ++skipped;return; }
    const Row r{{7201,0,token,ms,uint32_t(type),ctx.stage,ctx.gear,ctx.speed,ctx.trip,
                 ctx.sleep,ctx.lock,ctx.presence,ctx.flags,ctx.age,ctx.detail,0}};
    if(xQueueSend(inbox,&r,0)!=pdTRUE) ++skipped;
}
constexpr unsigned cost(unsigned n) {return (n+31)/32+2;}
inline unsigned reserve() {
    // Protect settings, namespace creation, this write and the largest older
    // replacement, plus *all* unoccupied slots in the three older journals.
    unsigned n=160+4+cost(sizeof(Row))+cost(sizeof(diag69::storage::Entry));
    for(const auto &r:road66::ring) if(!r.valid()) n+=cost(sizeof(r));
    for(unsigned i=0;i<diag69::storage::capacity;++i) {
        const auto &e=diag69::storage::entries[i];
        if(!e.valid(i)) n+=cost(sizeof(e));
    }
    for(const auto &r:screen70::ring) if(!r.valid()) n+=cost(sizeof(r));
    return n;
}
inline bool save(unsigned i) {
    if(!writable) return false;
    nvs_stats_t stats{};
    if(nvs_get_stats(nullptr,&stats)!=ESP_OK || stats.free_entries<reserve()) return false;
    nvs_handle_t h{};
    if(nvs_open(space,NVS_READWRITE,&h)!=ESP_OK) return false;
    char name[8]; key(name,i);
    Row copy{};
    size_t n=sizeof(copy);
    const bool ok=nvs_set_blob(h,name,&ring[i],sizeof(Row))==ESP_OK && nvs_commit(h)==ESP_OK &&
        nvs_get_blob(h,name,&copy,&n)==ESP_OK && n==sizeof(copy) && copy.valid() &&
        std::memcmp(&copy,&ring[i],sizeof(copy))==0;
    nvs_close(h);
    return ok;
}
// Always service the queue, including when USB is absent. On NVS failure keep
// the current RAM record readable, and signal the loss in both frame headers.
inline void service() {
    if(!ready.load() || !inbox) return;
    Row r{};
    if(xQueueReceive(inbox,&r,0)!=pdTRUE) return;
    if(serial==UINT32_MAX) { ++errors;return; }
    r.w[1]=serial+1;
    r.w[15]=r.digest();
    if(!r.valid() || r.w[2]!=token) { ++errors;return; }
    const unsigned i=serial%capacity;
    ++serial;
    ring[i]=r;
    if(!save(i)) ++errors;
}
// Called by the same consumer immediately after the L70 footer.
inline void report() {
    if(!ready.load()) return;
    unsigned count=0,last=0;
    for(const auto &r:road66::ring) if(r.valid()) last=std::max(last,unsigned(r.id));
    for(const auto &r:ring) if(r.valid()) ++count;
    nvs_stats_t stats{};
    if(nvs_get_stats(nullptr,&stats)!=ESP_OK) { ++errors;stats.free_entries=0; }
    const auto lost=skipped.load();
    char buf[160];
    auto header=[&](char tag) {
        std::snprintf(buf,sizeof(buf),"L72,%c,%u,%u,%u,%u,%u,%u,%u",tag,unsigned(token),unsigned(reason),
                      count,unsigned(errors),unsigned(lost),unsigned(stats.free_entries),last);
        road66::line(buf);
    };
    header('H');
    for(unsigned j=0;j<capacity;++j) {
        const auto &r=ring[(serial%capacity+j)%capacity];
        if(!r.valid()) continue;
        const auto p=reinterpret_cast<const uint8_t*>(&r);
        constexpr char hex[]="0123456789abcdef";
        std::memcpy(buf,"L72,R,",6);
        for(unsigned i=0;i<sizeof(r);++i) {
            buf[6+2*i]=hex[p[i]>>4];buf[7+2*i]=hex[p[i]&15];
        }
        buf[6+2*sizeof(r)]=0;
        road66::line(buf);
    }
    header('Z');
    std::fflush(stdout);
}
} // namespace dial::sleep72
