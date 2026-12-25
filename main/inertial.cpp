#include "inertial.hpp"
#include "telemetry.hpp"
#include "bsp/esp-bsp.h"
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "nvs.h"
namespace dial {
namespace {
struct Mode {
    bool moving = false, active = true;
    Bias bias{};
};
QueueHandle_t readings = nullptr, options = nullptr;
nvs_handle_t prefs = 0;
bool stored = false;
constexpr char slot[] = "motion03";
class Qmi {
    i2c_master_dev_handle_t dev_ = nullptr;
    bool read(uint8_t reg, uint8_t *buf, size_t n) {
        return i2c_master_transmit_receive(dev_, &reg, 1, buf, n, 20) == ESP_OK;
    }
    bool write(uint8_t reg, uint8_t v) {
        uint8_t buf[] = {reg, v};
        return i2c_master_transmit(dev_, buf, sizeof(buf), 20) == ESP_OK;
    }

  public:
    bool open(i2c_master_bus_handle_t bus) {
        if (!bus)
            return false;
        for (uint8_t addr : {0x6a, 0x6b}) {
            if (i2c_master_probe(bus, addr, 20) != ESP_OK)
                continue;
            i2c_device_config_t cfg{};
            cfg.dev_addr_length = I2C_ADDR_BIT_LEN_7;
            cfg.device_address = addr;
            cfg.scl_speed_hz = 400000;
            if (i2c_master_bus_add_device(bus, &cfg, &dev_) != ESP_OK)
                continue;
            uint8_t id = 0;
            if (read(0, &id, 1) && id == 0x05) {
                // QMI8658A Rev A, table 22. Auto-increment, little endian,
                // +/-4g, +/-1024 dps, matched ODR 112.1 Hz, LPF mode 3.
                if (write(0x08, 0) && write(0x02, 0x40) && write(0x03, 0x16) && write(0x04, 0x66) &&
                    write(0x06, 0x77) && write(0x08, 0x03)) {
                    uint8_t config[3]{};
                    if (read(0x02, config, 3) && config[0] == 0x40 && config[1] == 0x16 && config[2] == 0x66)
                        return true;
                }
                write(0x08, 0);
            }
            i2c_master_bus_rm_device(dev_);
            dev_ = nullptr;
        }
        return false;
    }
    void close() {
        if (dev_) {
            write(0x08, 0);
            i2c_master_bus_rm_device(dev_);
            dev_ = nullptr;
        }
    }
    bool poll(ImuSample &s) {
        uint8_t status = 0, bytes[12]{};
        if (!read(0x2e, &status, 1) || (status & 3) != 3 || !read(0x35, bytes, sizeof(bytes)))
            return false;
        s = unpackQmi(bytes, esp_timer_get_time() / 1000);
        return true;
    }
};
// Keep the original display filter independent. Respect standby and
// run the digit observer in Live even when the logger is unplugged.
bool labActive() {
    const int stage=telemetry::stage.load();
    return (stage==int(Stage::Live) && telemetry::motionQueue) ||
           (stage!=int(Stage::Standby) && telemetry::queue && usb_serial_jtag_is_connected());
}
void collect(void *) {
    uint32_t imuSeq = 0;
    int64_t lastLog = -100000;
    // Borrow only the BSP bus. Never reset it or reconfigure touch, power or audio.
    auto bus = bsp_i2c_get_handle();
    Qmi imu;
    Mode mode;
    while (true) {
        xQueuePeek(options, &mode, 0);
        if (!(mode.active || labActive()) || !imu.open(bus)) {
            vTaskDelay(pdMS_TO_TICKS((mode.active || labActive()) ? 3000 : 100));
            continue;
        }
        vTaskDelay(pdMS_TO_TICKS(100));
        MotionFilter filter(mode.bias);
        auto tick = xTaskGetTickCount();
        int64_t last = esp_timer_get_time() / 1000;
        for (;;) {
            auto old = mode.bias;
            xQueuePeek(options, &mode, 0);
            if (!(mode.active || labActive()))
                break;
            if (old != mode.bias)
                filter = MotionFilter(mode.bias);
            ImuSample raw{};
            if (imu.poll(raw)) {
                last = raw.ms;
                const int64_t sampled = esp_timer_get_time();
                if (sampled-lastLog >= 16000 && labActive()) {
                    lastLog = sampled;
                    ++imuSeq;
                    if (telemetry::motionQueue && telemetry::stage.load()==int(Stage::Live)) {
                        const telemetry::MotionInput m{sampled,raw.accel.x,raw.accel.y,raw.accel.z,
                                                       raw.gyro.x,raw.gyro.y,raw.gyro.z};
                        xQueueSend(telemetry::motionQueue,&m,0);
                    }
                    // The IMU never consumes the slots reserved for BLE and DMA.
                    // QMI register values are exact powers-of-two scaled int16s.
                    if (telemetry::queue && uxQueueMessagesWaiting(telemetry::queue) < 8)
                        telemetry::post({'I',imuSeq,sampled,
                            int(raw.accel.x*8192),int(raw.accel.y*8192),int(raw.accel.z*8192),
                            int(raw.gyro.x*32),int(raw.gyro.y*32),int(raw.gyro.z*32)});
                }
                auto out = filter.step(raw, mode.moving);
                if (mode.active && out.ms >= 0)
                    xQueueOverwrite(readings, &out);
            }
            if (esp_timer_get_time() / 1000 - last > 500)
                break;
            if (xTaskDelayUntil(&tick, pdMS_TO_TICKS(9)) == pdFALSE)
                tick = xTaskGetTickCount();
        }
        imu.close();
        Reading none{};
        xQueueOverwrite(readings, &none);
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}
} // namespace
Mount startInertial() {
    Mount cfg;
    stored = nvs_open("dial175", NVS_READWRITE, &prefs) == ESP_OK;
    size_t n = sizeof(cfg);
    if (!stored || nvs_get_blob(prefs, slot, &cfg, &n) != ESP_OK || n != sizeof(cfg) || !cfg.valid())
        cfg = {};
    options = xQueueCreate(1, sizeof(Mode));
    readings = xQueueCreate(1, sizeof(Reading));
    if (options && readings) {
        Mode mode{false, bool(cfg.level || cfg.swing), cfg.bias};
        xQueueOverwrite(options, &mode);
        if (xTaskCreatePinnedToCore(collect, "dial-imu", 4096, nullptr, 5, nullptr, 1) == pdPASS)
            return cfg;
    }
    if (readings)
        vQueueDelete(readings);
    if (options)
        vQueueDelete(options);
    readings = options = nullptr;
    return cfg;
}
bool saveMount(const Mount &m) {
    return stored && m.valid() && nvs_set_blob(prefs, slot, &m, sizeof(m)) == ESP_OK &&
           nvs_commit(prefs) == ESP_OK;
}
Reading localMotion(bool driving, Bias bias, bool enabled) {
    Reading result;
    if (readings && options) {
        Mode mode{driving, enabled, bias};
        xQueueOverwrite(options, &mode);
        xQueuePeek(readings, &result, 0);
    }
    return result;
}
} // namespace dial
