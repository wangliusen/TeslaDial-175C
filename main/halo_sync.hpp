#pragma once
#include <cstdint>
#include "driver/gpio.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace dial::halo_sync {
namespace detail {
// CO5300 35h=00h, 44h=0. The falling edge ends vertical blanking.
// The ISR only timestamps edges. DMA notification ownership stays with present().
inline portMUX_TYPE guard = portMUX_INITIALIZER_UNLOCKED;
inline bool installed = false; // initialized once before starting the LCD task
struct History {
    int64_t edge[5]{};
    unsigned next = 0;
    int64_t last() const { return edge[(next + 4) % 5]; }
    unsigned period(int64_t now) const {
        const int64_t first = edge[next], span = last() - first;
        if (!first || span < 4 * 7500 || span > 4 * 35000) return 0;
        const int64_t p = span / 4;
        if (now < last() || now - last() > p + p / 8) return 0;
        for (unsigned i = 0; i < 4; ++i) {
            const auto d = edge[(next + i + 1) % 5] - edge[(next + i) % 5];
            if (d < p - p / 16 || d > p + p / 16) return 0;
        }
        return unsigned(p);
    }
};
struct State {
    History te;
    unsigned frameUs = 0, estimate = 0, waitUs = 0;
    bool scheduled = false, failed = false;
};
inline State state{};
static void IRAM_ATTR falling(void *) {
    const auto now = esp_timer_get_time();
    portENTER_CRITICAL_ISR(&guard);
    auto &te = state.te;
    te.edge[te.next] = now;
    if (++te.next == 5) te.next = 0;
    portEXIT_CRITICAL_ISR(&guard);
}
inline State read() {
    portENTER_CRITICAL(&guard);
    const auto s = state;
    portEXIT_CRITICAL(&guard);
    return s;
}
// Both scans advance down the physical screen. Center the middle row's
// write between consecutive reads: offset + D/2 ~= T. When D >= 2T
// no full-frame safe window exists even in the uniform-scan model.
inline int delayUs(const State &s, int64_t now) {
    const auto t = s.te.period(now), d = s.estimate;
    if (!t || !d || d >= 2 * t || s.frameUs >= 2 * t) return -1;
    const unsigned phase = unsigned(now - s.te.last()) % t;
    const unsigned wait = (2 * t - d / 2 - phase) % t;
    if (wait >= t - 750) return 0; // just missed the target by less than a tick
    return wait <= 18000 ? int(wait) : -1;
}
// Only the LCD task touches the in-flight measurement.
inline int64_t started = 0;
inline unsigned slept = 0;
inline bool scheduled = false;
} // namespace detail

inline void start() {
    if (detail::installed) return;
    constexpr auto pin = GPIO_NUM_13;
    gpio_config_t cfg{};
    cfg.pin_bit_mask = 1ULL << pin;
    cfg.mode = GPIO_MODE_INPUT;
    cfg.pull_up_en = GPIO_PULLUP_DISABLE;
    cfg.pull_down_en = GPIO_PULLDOWN_DISABLE;
    cfg.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&cfg) != ESP_OK) return;
    const auto rc = gpio_install_isr_service(0);
    if (rc != ESP_OK && rc != ESP_ERR_INVALID_STATE) return;
    if (gpio_set_intr_type(pin, GPIO_INTR_NEGEDGE) != ESP_OK) return;
    detail::installed = gpio_isr_handler_add(pin, detail::falling, nullptr) == ESP_OK;
}

// Call immediately before the first physical strip. One yielding delay
// at most, with no dependence on the arrival of another interrupt.
inline void begin() {
    const auto s = detail::read();
    const auto now = esp_timer_get_time();
    const int wait = detail::delayUs(s, now);
    const auto ticks = wait > 0 ? pdMS_TO_TICKS((wait + 999) / 1000) : 0;
    if (ticks) vTaskDelay(ticks);
    detail::started = esp_timer_get_time();
    detail::slept = ticks ? unsigned(detail::started - now) : 0;
    detail::scheduled = wait >= 0;
}
inline void end(bool success) {
    const auto us = success ? unsigned(esp_timer_get_time() - detail::started) : 0u;
    portENTER_CRITICAL(&detail::guard);
    auto &s = detail::state;
    s.frameUs = us;
    s.waitUs = detail::slept;
    s.scheduled = detail::scheduled;
    s.failed = !success;
    s.estimate = !us || us > 70000 ? 0 : s.estimate ? (3 * s.estimate + us + 2) / 4 : us;
    portEXIT_CRITICAL(&detail::guard);
}
inline void report() {
    const auto s = detail::read();
    const auto t = s.te.period(esp_timer_get_time());
    const char *mode = !detail::installed ? "unavailable" : s.failed ? "dma-error" : !t ? "no-lock"
                     : s.frameUs >= 2 * t ? "overrun" : !s.estimate ? "measuring"
                     : s.scheduled ? "scheduled" : "free";
    ESP_LOGW("dial", "UI ready, Halo TE GPIO13 %s period_us=%u frame_us=%u wait_us=%u",
             mode, t, s.frameUs, s.waitUs);
}
} // namespace dial::halo_sync
