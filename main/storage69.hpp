#pragma once
#include "trace69.hpp"
#include "roadlog66.hpp"
#include <atomic>
#include <cstring>
#include <cstdio>

namespace dial::diag69 {
namespace storage {
// Unique per insertion, independent of L67 IDs (which may repeat after power loss).
// A phase update replaces its own key without advancing the eviction order.
constexpr unsigned capacity=8;
constexpr auto ns="lab69diag";
struct Entry {
    Record record{};
    uint32_t serial=0, guard=0;
    uint32_t seal() const { return serial ^ record.w[59] ^ 0x69444941u; }
    bool valid(unsigned index) const {
        return guard==(seal()^index) && record.valid();
    }
};
static_assert(sizeof(Record)==240 && sizeof(Entry)==248);
inline Entry entries[capacity]{};
inline bool dirty[capacity]{};
inline uint32_t cursor=0, boot=0, reason=0, errors=0;
inline bool writable=false;
inline QueueHandle_t queue=nullptr;
inline std::atomic<bool> ready{false};
inline std::atomic<uint32_t> skipped{0};

inline void key(char (&name)[4],unsigned index) {
    name[0]='d'; name[1]=char('0'+index); name[2]=0;
}
inline bool same(const Record &a,const Record &b) {
    return a.w[1]==b.w[1] && a.w[3]==b.w[3];
}
// Failed writes can leave holes or very old keys in flash. Choose by actual
// age rather than serial modulo capacity, including on the first post-boot fault.
inline unsigned victim() {
    unsigned oldest=0;
    for (unsigned i=0;i<capacity;++i) {
        if (!entries[i].record.w[1]) return i;
        if (cursor-entries[i].serial>cursor-entries[oldest].serial) oldest=i;
    }
    return oldest;
}
inline bool persist(unsigned index) {
    if (!writable) return false;
    // Preserve room for settings, any remaining L67 keys, both namespaces,
    // and two extra entries per single-chunk blob (data header and index).
    constexpr unsigned legacyCost=(sizeof(road66::Record)+31)/32+2;
    constexpr unsigned writeCost=(sizeof(Entry)+31)/32+2;
    unsigned reserve=160+2+writeCost;
    for (const auto &r:road66::ring) if (!r.valid()) reserve+=legacyCost;
    nvs_stats_t stats{};
    if (nvs_get_stats(nullptr,&stats)!=ESP_OK || stats.free_entries<reserve) return false;
    nvs_handle_t h{};
    if (nvs_open(ns,NVS_READWRITE,&h)!=ESP_OK) return false;
    char name[4]; key(name,index);
    const auto &row=entries[index];
    Entry check{};
    size_t n=sizeof(check);
    const bool ok=nvs_set_blob(h,name,&row,sizeof(row))==ESP_OK && nvs_commit(h)==ESP_OK &&
        nvs_get_blob(h,name,&check,&n)==ESP_OK && n==sizeof(check) &&
        check.valid(index) && std::memcmp(&check,&row,n)==0;
    nvs_close(h);
    return ok;
}
} // namespace storage

// Once on the controller, after L67 restore. No creation, erase or write on boot.
inline void initStore(uint32_t bootToken,uint32_t resetReason) {
    namespace s=storage;
    s::boot=bootToken; s::reason=resetReason;
    nvs_handle_t h{};
    auto rc=nvs_open(s::ns,NVS_READONLY,&h);
    s::writable=rc==ESP_OK || rc==ESP_ERR_NVS_NOT_FOUND;
    if (!s::writable) ++s::errors;
    if (rc==ESP_OK) {
        bool found=false;
        for (unsigned i=0;i<s::capacity;++i) {
            char name[4]; s::key(name,i);
            s::Entry item{};
            size_t n=sizeof(item);
            auto r=nvs_get_blob(h,name,&item,&n);
            if (r==ESP_ERR_NVS_NOT_FOUND) continue;
            if (r!=ESP_OK || n!=sizeof(item) || item.record.w[0]!=6901) {
                s::writable=false; ++s::errors; continue;
            }
            if (!item.valid(i)) { ++s::errors; continue; }
            s::entries[i]=item;
            // Modular comparison also works as the 32-bit insertion counter wraps.
            if (!found || item.serial-s::cursor<0x80000000u) {
                s::cursor=item.serial+1; found=true;
            }
        }
        nvs_close(h);
    }
    s::queue=xQueueCreate(6,sizeof(Record));
    if (!s::queue) ++s::errors;
    s::ready.store(true);
}
inline void postRecord(const Record &row) {
    namespace s=storage;
    if (!s::ready.load() || !s::queue || xQueueSend(s::queue,&row,0)!=pdTRUE) ++s::skipped;
}
// Single consumer, called even while USB is disconnected.
inline void serviceStore() {
    namespace s=storage;
    if (!s::ready.load() || !s::queue) return;
    Record row{};
    if (xQueueReceive(s::queue,&row,0)!=pdTRUE) return;
    if (!row.valid() || row.w[3]!=s::boot) { ++s::errors; return; }
    unsigned i=0;
    for (;i<s::capacity;++i) if (s::same(row,s::entries[i].record)) break;
    if (i==s::capacity) {
        i=s::victim();
        s::entries[i].serial=s::cursor++;
    } else {
        const auto &old=s::entries[i].record;
        if (std::memcmp(&old,&row,sizeof(row))==0) {
            if (!s::dirty[i]) return;
        } else if (old.w[6]==1 || old.w[6]==3 || row.w[6]==0 || row.w[18]<old.w[18]) {
            return;
        }
    }
    auto &entry=s::entries[i];
    entry.record=row;
    entry.guard=entry.seal()^i;
    s::dirty[i]=!s::persist(i);
    if (s::dirty[i]) ++s::errors; // RAM export still includes the latest stage
}

// Called only by the same writer immediately after a complete L67 snapshot.
inline void reportStore(int64_t /*now*/) {
    namespace s=storage;
    if (!s::ready.load()) return;
    unsigned count=0,last=0;
    for (const auto &r:road66::ring) if (r.valid()) last=std::max(last,unsigned(r.id));
    unsigned order[s::capacity];
    for (unsigned i=0;i<s::capacity;++i) {
        if (!s::entries[i].valid(i)) continue;
        unsigned j=count++;
        while (j && s::cursor-s::entries[i].serial>s::cursor-s::entries[order[j-1]].serial) {
            order[j]=order[j-1]; --j;
        }
        order[j]=i;
    }
    nvs_stats_t stats{};
    const bool known=nvs_get_stats(nullptr,&stats)==ESP_OK;
    if (!known) ++s::errors;
    const unsigned freeNvs=known?unsigned(stats.free_entries):0;
    const unsigned skipped=s::skipped.load();
    char buf[6+sizeof(Record)*2+1];
    auto frame=[&](char tag) {
        std::snprintf(buf,sizeof(buf),"L69,%c,%u,%u,%u,%u,%u,%u,%u",tag,unsigned(s::boot),
            unsigned(s::reason),count,unsigned(s::errors),skipped,freeNvs,last);
        road66::line(buf);
    };
    frame('H');
    constexpr char hex[]="0123456789abcdef";
    for (unsigned j=0;j<count;++j) {
        const unsigned i=order[j];
        auto p=reinterpret_cast<const uint8_t*>(&s::entries[i].record);
        std::memcpy(buf,"L69,R,",6);
        for (unsigned k=0;k<sizeof(Record);++k) {
            buf[6+2*k]=hex[p[k]>>4]; buf[7+2*k]=hex[p[k]&15];
        }
        buf[sizeof(buf)-1]=0;
        road66::line(buf);
    }
    frame('Z');
    std::fflush(stdout);
}
} // namespace dial::diag69
