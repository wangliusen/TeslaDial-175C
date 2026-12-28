#pragma once
#include <atomic>
#include "screen70.hpp"
#include "sleep72.hpp"
#include "power77.hpp"
#include <cstdio>
#include "driver/usb_serial_jtag.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "host/ble_gap.h"

namespace dial::telemetry {
// Only scalar observations, never VIN, radio addresses, raw packets or keys.
// The BLE and LCD threads only enqueue. No printf, waiting or polling there.
struct Event {
    char type;
    unsigned seq;
    int64_t a = 0, b = 0, c = 0;
    int raw = -1, speed = -1, gear = 0, flags = 0;
};
inline QueueHandle_t queue = nullptr;
// Keep USB output off the render task. Statistics are expendable and
// never consume an entry from the existing drive telemetry queue.
struct Rate {
    unsigned ticks, frames, render, dma, peak, over, te, heap;
    int idle,clips;
    int lux10,base,manual,applied;
    unsigned alsErrors;
};
// Registered before init(). Service the sensor even without USB, outside
// the input, renderer, LCD and BLE tasks.
inline void (*serviceLight)(int64_t ms)=nullptr;
inline QueueHandle_t rates = nullptr;
inline void postRate(const Rate &rate) {
    if (rates) xQueueOverwrite(rates, &rate);
}
// Separate, zero-wait producer/consumer channel, independent of USB.
struct MotionInput {
    int64_t sampled;
    float ax,ay,az,gx,gy,gz;
};
inline QueueHandle_t motionQueue = nullptr;
inline std::atomic<unsigned> lost{0};
inline std::atomic<int> preferred{-1}; // interval units from restored/manual setting
inline std::atomic<int> link{-1}, stage{-1};
inline void post(const Event &e) {
    if (queue && usb_serial_jtag_is_connected() && xQueueSend(queue, &e, 0)!=pdTRUE)
        ++lost;
}
inline void emit(const Event &e) {
    char line[176];
    int len = snprintf(line,sizeof(line),"TD1,%c,%u,%lld,%lld,%lld,%d,%d,%d,%d,%lld",
        e.type,e.seq,(long long)e.a,(long long)e.b,(long long)e.c,e.raw,e.speed,e.gear,e.flags,
        (long long)esp_timer_get_time());
    if (len<=0 || len>=int(sizeof(line))) return;
    uint32_t hash = 2166136261u;
    for (int i=0;i<len;i++) hash = (hash ^ uint8_t(line[i]))*16777619u;
    std::printf("%s,%08lx\n",line,(unsigned long)hash);
    std::fflush(stdout);
}
// Tag each observation so a reused connection handle cannot inherit old RSSI.
// Only the low-priority writer reads local controller state, including off USB.
inline std::atomic<uint32_t> radioTag{0}, meter{0};
inline uint32_t takeMeter(uint32_t tag) {
    const uint32_t sample=meter.exchange(0);
    return (sample>>16)==(tag&0xffff) ? (sample&0xffff) : 0;
}
inline void writer(void *) {
    int64_t next=0, nextSignal=0;
    uint32_t observed=0;
    int interval=-1,rssi=-128;
    for (;;) {
        Event e{};
        bool have=xQueueReceive(queue,&e,pdMS_TO_TICKS(50))==pdTRUE;
        road66::service();
        diag69::serviceStore();
        screen70::service();
        sleep72::service();
        const auto now=esp_timer_get_time();
        power77::service(uint32_t(now/1000),usb_serial_jtag_is_connected());
        if(serviceLight)serviceLight(now/1000);
        const uint32_t tag=radioTag.load();
        const int h=link.load();
        if (h<0 || tag!=observed) {
            interval=-1; rssi=-128; nextSignal=0; observed=tag;
        }
        if (h>=0 && now>=nextSignal) {
            nextSignal=now+450000;
            interval=-1; rssi=-128;
            ble_gap_conn_desc desc{};
            if (!ble_gap_conn_find(h,&desc)) {
                interval=int(desc.conn_itvl)*1250;
                int8_t signal=-128;
                if (!ble_gap_conn_rssi(h,&signal) && signal!=127) rssi=signal;
            }
            if (tag==radioTag.load() && h==link.load())
                meter.store((tag<<16)|(std::min<unsigned>(255,desc.conn_itvl)<<8)|uint8_t(rssi));
            else { interval=-1; rssi=-128; }
        }
        if (!usb_serial_jtag_is_connected()) continue;
        if (have) emit(e);
        Rate rate{};
        if (rates && xQueueReceive(rates, &rate, 0) == pdTRUE) {
            std::printf("TD80 tick_x10=%u lcd_x10=%u render_us=%u dma_us=%u max_dma_us=%u over16=%u te_us=%u heap=%u idle=%d clips=%d\n",
                        rate.ticks,rate.frames,rate.render,rate.dma,rate.peak,rate.over,rate.te,rate.heap,rate.idle,rate.clips);
            std::printf("ALS89 lux10=%d base=%d manual=%d panel=%d errors=%u\n",
                        rate.lux10,rate.base,rate.manual,rate.applied,rate.alsErrors);
            std::fflush(stdout);
        }
        if (now>=next) {
            next=now+1000000;
            emit({'H',lost.load(),now,interval,rssi,stage.load(),89,preferred.load(),0});
            if (road66::report(now)) { diag69::reportStore(now); screen70::report(); sleep72::report(); power77::report(); }
        }
    }
}
inline void init() {
    rates=xQueueCreate(1,sizeof(Rate));
    motionQueue=xQueueCreate(12,sizeof(MotionInput));
    queue=xQueueCreate(48,sizeof(Event));
    if (queue && xTaskCreate(writer,"dial-log",8192,nullptr,1,nullptr)!=pdPASS) {
        vQueueDelete(queue);
        queue=nullptr;
    }
}
}
