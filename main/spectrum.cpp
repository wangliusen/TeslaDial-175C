#include "spectrum.hpp"
#include "bsp/esp-bsp.h"
#include "esp_codec_dev.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "mbedtls/platform_util.h"
#include <atomic>

namespace dial {
namespace {
QueueHandle_t levels = nullptr;
std::atomic_bool enabled{false};
void capture(void *) {
    esp_codec_dev_handle_t device = nullptr;
    Meter meter;
    int16_t pcm[Meter::samples]{};
    bool active = false, failed = false;
    Spectrum out;
    for (;;) {
        if (!enabled.load()) {
            if (active)
                esp_codec_dev_close(device);
            active = false;
            failed = false;
            meter.reset();
            out = {};
            xQueueOverwrite(levels, &out);
            vTaskDelay(pdMS_TO_TICKS(60));
            continue;
        }
        if (!active && !failed) {
            if (!device)
                device = bsp_audio_codec_microphone_init();
            esp_codec_dev_sample_info_t fmt{};
            fmt.sample_rate = 16000;
            fmt.channel = 1;
            fmt.bits_per_sample = 16;
            if (device && esp_codec_dev_open(device, &fmt) == ESP_CODEC_DEV_OK) {
                active = true;
                esp_codec_dev_set_in_gain(device, 21.0f);
            } else
                failed = true;
        }
        if (active) {
            int rc = esp_codec_dev_read(device, pcm, sizeof(pcm));
            if (rc == ESP_CODEC_DEV_OK && enabled.load())
                out = meter.analyze(pcm);
            else if (rc != ESP_CODEC_DEV_OK) {
                esp_codec_dev_close(device);
                active = false;
                failed = true;
            }
            mbedtls_platform_zeroize(pcm, sizeof(pcm));
        }
        if (failed) {
            out = {};
            out.error = true;
        }
        if (enabled.load())
            xQueueOverwrite(levels, &out);
        vTaskDelay(pdMS_TO_TICKS(failed ? 100 : 1));
    }
}
} // namespace
Spectrum localSpectrum(bool request) {
    static bool created = false;
    Spectrum s;
    if (!request) {
        enabled.store(false);
        return s;
    }
    if (!created) {
        if (!levels)
            levels = xQueueCreate(1, sizeof(Spectrum));
        if (!levels ||
            xTaskCreatePinnedToCore(capture, "dial-levels", 7168, nullptr, 3, nullptr, 1) != pdPASS) {
            s.error = true;
            return s;
        }
        created = true;
    }
    enabled.store(true);
    xQueuePeek(levels, &s, 0);
    return s;
}
} // namespace dial
