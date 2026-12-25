#pragma once
#include "road66.hpp"
#include "energy86.hpp"
#include "esp_timer.h"
#include <atomic>
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

namespace dial::road66 {
// Only the telemetry worker writes or emits records. Controller owns State.
// A record costs at most a few NVS entries. Do not allocate in the pairing namespace.
constexpr auto space="lab67rec";
inline Record ring[slots];
// Leave the older energy85 key intact for rollback.
constexpr auto energyKey="energy86";
inline energy86::Row latestEnergy{}, savedEnergy{};
inline QueueHandle_t energyBox=nullptr;
inline QueueHandle_t mailbox=nullptr;
inline std::atomic<bool> ready{false};
inline std::atomic<uint32_t> skipped{0},errors{0};
inline uint32_t bootSerial=0;
inline bool writable=false;
inline void key(char (&buf)[12],unsigned index) {
    std::snprintf(buf,sizeof(buf),"e%02u",index%slots);
}
// The selector lives outside the ring. It is never written on boot, trip
// completion, speed updates or reconnect. An accepted P tap commits one byte.
// First 6.8 boot defaults to 10 ms. Old firmware retains its own manual choice.
constexpr auto preference="itvl68";
inline bool choose(State &s,Stage stage,bool known,Drive d,bool wantShort) {
    if (!s.canChoose(stage,known,d)) return false;
    if (s.selectedShort==wantShort && !s.saveError) return true;
    const uint8_t requested=wantShort?6:8;
    s.saveError=true;
    nvs_stats_t stats{};
    if (nvs_get_stats(nullptr,&stats)!=ESP_OK || stats.free_entries<160) return false;
    nvs_handle_t h{};
    if (nvs_open(space,NVS_READWRITE,&h)!=ESP_OK) return false;
    uint8_t check=0;
    bool ok=nvs_set_u8(h,preference,requested)==ESP_OK && nvs_commit(h)==ESP_OK &&
            nvs_get_u8(h,preference,&check)==ESP_OK && check==requested;
    nvs_close(h);
    if (!ok) return false;
    s.saveError=false;
    s.selectedShort=wantShort; // leave the last trip's target and totals intact
    return true;
}
inline void restore(State &policy) {
    nvs_handle_t h{};
    auto rc=nvs_open(space,NVS_READONLY,&h);
    writable=rc==ESP_OK || rc==ESP_ERR_NVS_NOT_FOUND;
    policy.saveError=!writable;
    policy.selectedShort=false; // 10 ms, including the first boot
    if (rc==ESP_OK) {
        uint8_t stored=0;
        auto read=nvs_get_u8(h,preference,&stored);
        if (read==ESP_OK && (stored==6 || stored==8)) policy.selectedShort=stored==6;
        else if (read!=ESP_ERR_NVS_NOT_FOUND) policy.saveError=true;
        for (unsigned i=0;i<slots;i++) {
            char name[12]; key(name,i);
            Record row{};
            size_t n=sizeof(row);
            auto r=nvs_get_blob(h,name,&row,&n);
            if (r==ESP_ERR_NVS_NOT_FOUND) continue;
            if (r!=ESP_OK || n!=sizeof(row) || !row.valid() || row.id%slots!=i) {
                writable=false; continue;
            }
            ring[i]=row;
            policy.restore(row);
        }
        size_t size=sizeof(latestEnergy);
        const auto status=nvs_get_blob(h,energyKey,&latestEnergy,&size);
        if (status!=ESP_OK || size!=sizeof(latestEnergy) || !latestEnergy.valid()) {
            if (status!=ESP_ERR_NVS_NOT_FOUND) ++errors;
            latestEnergy={};
        }
        savedEnergy=latestEnergy;
        nvs_close(h);
    }
    if (!writable) ++errors;
    policy.useShort=policy.selectedShort;
    bootSerial=policy.serial;
    mailbox=xQueueCreate(6,sizeof(Record));
    energyBox=xQueueCreate(1,sizeof(energy86::Row));
    if (!mailbox || !energyBox) ++errors;
    ready.store(true);
}
inline void post(const Record &row) {
    if (row.id && (!mailbox || xQueueSend(mailbox,&row,0)!=pdTRUE)) ++skipped;
}
inline void postEnergy(const energy86::Row &row) {
    if (!energyBox || xQueueOverwrite(energyBox,&row)!=pdTRUE) ++skipped;
}
inline bool saveEnergy(const energy86::Row &row) {
    if (!writable || !row.valid()) return false;
    nvs_stats_t stats{};
    if (nvs_get_stats(nullptr,&stats)!=ESP_OK || stats.free_entries<170) return false;
    nvs_handle_t h{};
    if (nvs_open(space,NVS_READWRITE,&h)!=ESP_OK) return false;
    energy86::Row check{};
    size_t n=sizeof(check);
    bool ok=nvs_set_blob(h,energyKey,&row,sizeof(row))==ESP_OK && nvs_commit(h)==ESP_OK &&
            nvs_get_blob(h,energyKey,&check,&n)==ESP_OK && n==sizeof(check) &&
            std::memcmp(&check,&row,n)==0;
    nvs_close(h);
    return ok;
}
inline bool store(const Record &row) {
    if (!writable || !row.valid()) return false;
    nvs_stats_t stats{};
    if (nvs_get_stats(nullptr,&stats)!=ESP_OK || stats.free_entries<160) return false;
    nvs_handle_t h{};
    if (nvs_open(space,NVS_READWRITE,&h)!=ESP_OK) return false;
    char name[12]; key(name,row.id);
    Record check{};
    size_t n=sizeof(check);
    const bool ok=nvs_set_blob(h,name,&row,sizeof(row))==ESP_OK && nvs_commit(h)==ESP_OK &&
        nvs_get_blob(h,name,&check,&n)==ESP_OK && n==sizeof(check) && check.valid() &&
        check.id==row.id && check.hash==row.hash;
    nvs_close(h);
    return ok;
}
inline void service() {
    if (!ready.load()) return;
    Record row{};
    if (mailbox && xQueueReceive(mailbox,&row,0)==pdTRUE) {
        if (!store(row)) ++errors;
        if (row.valid()) ring[row.id%slots]=row;
    }
    if (!energyBox || xQueueReceive(energyBox,&latestEnergy,0)!=pdTRUE) return;
    static int64_t writtenAt=0;
    const auto now=esp_timer_get_time()/1000;
    if (!energy86::checkpoint(latestEnergy,savedEnergy,now-writtenAt)) return;
    if (saveEnergy(latestEnergy)) {
        savedEnergy=latestEnergy;
        writtenAt=now;
    } else ++skipped;
}
inline void line(const char *body) {
    uint32_t h=2166136261u;
    for (auto p=body;*p;p++) h=(h^uint8_t(*p))*16777619u;
    std::printf("%s,%08lx\n",body,(unsigned long)h);
}
inline bool report(int64_t now) {
    static int64_t next=0;
    if (!ready.load() || now<next) return false;
    next=now+3000000;
    unsigned count=0,last=0;
    for (auto &r:ring) if (r.valid()) { ++count; last=std::max(last,unsigned(r.id)); }
    char buf[252];
    auto frame=[&](char tag) {
        std::snprintf(buf,sizeof(buf),"L67,%c,%u,%u,%u,%u,%u",tag,unsigned(bootSerial),last,count,
                      unsigned(errors.load()),unsigned(skipped.load()));
        line(buf);
    };
    latestEnergy.format(buf);
    line(buf);
    frame('H');
    for (const auto &r:ring) {
        if (!r.valid()) continue;
        constexpr char hex[]="0123456789abcdef";
        auto p=reinterpret_cast<const uint8_t*>(&r);
        std::memcpy(buf,"L67,R,",6);
        for (unsigned i=0;i<sizeof(r);i++) {
            buf[6+2*i]=hex[p[i]>>4];buf[7+2*i]=hex[p[i]&15];
        }
        buf[6+2*sizeof(r)]=0;
        line(buf);
    }
    frame('Z');
    std::fflush(stdout);
    return true;
}
} // namespace dial::road66
