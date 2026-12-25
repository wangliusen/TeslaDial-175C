#pragma once
#include "power77_adc.hpp"
#include "sleep72.hpp"

namespace dial::power77 {
// One owner, the existing low-priority telemetry writer. NVS writes are
// bounded checkpoints, never per sample and never in the shutdown path.
constexpr unsigned capacity=8;
constexpr char space[]="lab77power";
struct Journal {
    Row ring[capacity]{};
    Track active{};
    uint32_t token=0, reason=0, serial=0, errors=0, skipped=0;
    uint32_t lastRead=0,lastAttempt=0,lastSaved=0;
    uint32_t *rtc=nullptr;
    bool writable=false, started=false, saved=false, pending=true, tried=false;
    bool firstFaultSaved=false;
    int prior=-1;
    static void key(char (&name)[8],unsigned i) { std::snprintf(name,sizeof name,"b%02u",i); }
    void open(uint32_t boot, uint32_t reset, uint32_t *backup) {
        token=boot; reason=reset; rtc=backup;
        nvs_handle_t h{};
        auto rc=nvs_open(space,NVS_READONLY,&h);
        writable=rc==ESP_OK || rc==ESP_ERR_NVS_NOT_FOUND;
        if (!writable) ++errors;
        if (rc==ESP_OK) {
            for (unsigned i=0;i<capacity;++i) {
                char name[8]; key(name,i);
                Row r{}; size_t n=sizeof r;
                auto result=nvs_get_blob(h,name,&r,&n);
                if (result==ESP_ERR_NVS_NOT_FOUND) continue;
                if (result!=ESP_OK || n!=sizeof r || r.w[0]!=7701) {
                    ++errors; writable=false; continue;
                }
                if (!r.valid() || (r.w[1]-1)%capacity!=i) { ++errors; continue; }
                ring[i]=r;
                serial=std::max(serial,r.w[1]);
            }
            nvs_close(h);
        }
        for (auto &r:ring) if (r.w[1] && serial-r.w[1]>=capacity) { r={}; ++errors; }
        // Use surviving RTC bytes only for an already committed matching boot.
        // Never recover random cold-start SRAM or carry data across upgrades.
        if (rtc && serial && reset!=1 && reset!=11 && reset!=12) {
            Row newer{};
            std::memcpy(newer.w,rtc,sizeof newer);
            const unsigned index=(serial-1)%capacity;
            auto &old=ring[index];
            if (newer.valid() && old.valid() && newer.w[1]==old.w[1] &&
                newer.w[2]==old.w[2] && newer.w[4]==old.w[4] && newer.w[3]>old.w[3] &&
                newer.w[12]>=old.w[12]) {
                prior=int(index);
                old=newer;
            }
        }
        if (serial==UINT32_MAX) { ++errors; writable=false; return; }
        ++serial;
        active.begin(serial,boot,reset,sensor);
        ring[(serial-1)%capacity]=active.row;
        started=true;
    }
    static unsigned reserve() {
        // Preserve unused capacity in every older journal, settings headroom,
        // the largest older rewrite and namespace/blob overhead.
        unsigned n=sleep72::reserve()+1+sleep72::cost(sizeof(Row));
        for (const auto &r:sleep72::ring)
            if (!r.valid()) n+=sleep72::cost(sizeof(r));
        return n;
    }
    bool save(unsigned index) {
        nvs_stats_t stats{};
        if (!writable || !ring[index].valid()) { ++skipped; return false; }
        if (nvs_get_stats(nullptr,&stats)!=ESP_OK) { ++errors;return false; }
        if (stats.free_entries<reserve()) { ++skipped;return false; }
        nvs_handle_t h{};
        if (nvs_open(space,NVS_READWRITE,&h)!=ESP_OK) { ++errors;return false; }
        char name[8]; key(name,index);
        Row check{}; size_t n=sizeof check;
        const auto &r=ring[index];
        const bool ok=nvs_set_blob(h,name,&r,sizeof r)==ESP_OK && nvs_commit(h)==ESP_OK &&
            nvs_get_blob(h,name,&check,&n)==ESP_OK && n==sizeof r && check.valid() &&
            std::memcmp(&check,&r,sizeof r)==0;
        nvs_close(h);
        if (!ok) ++errors;
        return ok;
    }
    void tick(uint32_t ms, bool road, bool usb) {
        if (!started || ms-lastRead<50) return;
        lastRead=ms;
        Sample s{};
        if (readSample) s=readSample(ms);
        else s.fault=true;
        if (active.observe(s,ms,road,usb)) pending=true;
        const unsigned index=(serial-1)%capacity;
        ring[index]=active.row;
        if (rtc) std::memcpy(rtc,active.row.w,sizeof active.row);
        // If a supply vanishes, never rush a flash commit. A complete loss
        // can only leave the last good checkpoint and the next boot reason.
        if (active.healthySince==UINT32_MAX || ms-active.healthySince<250) return;
        // One early save for the first sag, then rate-limit repeated
        // transitions. Failed attempts also back off. Do not wear the flash
        // by checkpointing a noisy power input on every crossing.
        const bool fault=active.row.w[11]!=UINT32_MAX || active.row.w[14];
        const bool urgent=saved && fault && !firstFaultSaved;
        if (tried && ms-lastAttempt < (urgent ? 2000u : 30000u)) return;
        if (saved && !pending && ms-lastSaved < (road ? 60000u : 600000u)) return;
        tried=true; lastAttempt=ms;
        if (urgent) firstFaultSaved=true;
        if (!save(index)) return;
        saved=true; pending=false; lastSaved=ms;
        if (fault) firstFaultSaved=true;
        if (prior>=0 && save(unsigned(prior))) prior=-1;
    }
    void report() const {
        unsigned count=0,last=0;
        for (const auto &r:road66::ring) if (r.valid()) last=std::max(last,unsigned(r.id));
        for (const auto &r:ring) if (r.valid()) ++count;
        nvs_stats_t stats{};
        const bool known=nvs_get_stats(nullptr,&stats)==ESP_OK;
        char buf[160];
        auto header=[&](char tag) {
            std::snprintf(buf,sizeof buf,"L77,%c,%u,%u,%u,%u,%u,%u,%u",tag,
                          unsigned(token),unsigned(reason),count,unsigned(errors)+!known,
                          unsigned(skipped),known?unsigned(stats.free_entries):0,last);
            road66::line(buf);
        };
        header('H');
        for (unsigned j=0;j<capacity;++j) {
            const auto &r=ring[(serial%capacity+j)%capacity];
            if(!r.valid()) continue;
            auto data=reinterpret_cast<const uint8_t *>(&r);
            constexpr char hex[]="0123456789abcdef";
            std::memcpy(buf,"L77,R,",6);
            for (unsigned i=0;i<sizeof r;++i) {
                buf[6+2*i]=hex[data[i]>>4];
                buf[7+2*i]=hex[data[i]&15];
            }
            buf[6+2*sizeof r]=0;
            road66::line(buf);
        }
        header('Z');
        std::fflush(stdout);
    }
};
inline Journal journal{};
inline std::atomic<bool> ready{false};
inline void init(uint32_t boot,uint32_t reset,uint32_t *rtc) {
    journal.open(boot,reset,rtc);
    ready.store(true);
}
inline void service(uint32_t ms,bool usb) {
    if (ready.load()) journal.tick(ms,screen70::trip.load()!=0,usb);
}
inline void report() {
    if (ready.load()) journal.report();
}
} // namespace dial::power77
