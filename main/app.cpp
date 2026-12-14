#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "panel.hpp"
#include "nvs.h"
#include "esp_lcd_touch_cst9217.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "side_keys.hpp"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "ui.hpp"
#include "link.hpp"
#include "pointer.hpp"
#include "face_device.hpp"
#include "vin_portal.hpp"
#include "inertial.hpp"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

namespace {
using namespace dial;
static_assert(BSP_LCD_H_RES == diameter && BSP_LCD_V_RES == diameter);
Ui ui;
Snapshot view;
Glass glass;
Pose shown;
bool projected = false, indexed = false;
uint16_t *buffers[3]{}, *source = nullptr, *visible = nullptr;
static_assert(diameter == panel::side);
constexpr int stride = diameter;
int applied = -1;
Backlight backlight;
bool panelSleeping = false;
nvs_handle_t clockStorage = 0;
void beginClock() {
    if (nvs_open("dialclock", NVS_READWRITE, &clockStorage) == ESP_OK) {
        uint8_t minutes = 0;
        if (nvs_get_u8(clockStorage, "off_min", &minutes) == ESP_OK)
            ui.clock.setTimeout(minutes);
        BrightnessPlan stored{};
        size_t len = sizeof stored;
        if (nvs_get_blob(clockStorage, "light_plan", &stored, &len) == ESP_OK && len == sizeof stored &&
            stored.valid())
            ui.plan = stored;
    }
}
int64_t nowMs() {
    return esp_timer_get_time() / 1000;
}

QueueHandle_t gestures = nullptr;
struct Frame {
    const uint16_t *pixels;
    Tap page;
    Pose hit;
    bool partial;
    panel::Damage damage;
};
QueueHandle_t frames = nullptr;
SemaphoreHandle_t idle = nullptr;
esp_lcd_panel_handle_t lcd = nullptr;
esp_lcd_touch_handle_t touch = nullptr;
uint32_t *dma[2]{};

// The CST9217 can still NACK the first write 50 ms after a warm reset.
// Hold the same pins/orientation as the BSP, but release reset ourselves
// and check for an ACK with a bounded timeout before the driver's first write.
void initTouch() {
    ESP_ERROR_CHECK(bsp_i2c_init());
    auto bus = bsp_i2c_get_handle();
    ESP_ERROR_CHECK(gpio_set_direction(BSP_LCD_TOUCH_RST, GPIO_MODE_OUTPUT));
    ESP_ERROR_CHECK(gpio_set_level(BSP_LCD_TOUCH_RST, 0));
    vTaskDelay(pdMS_TO_TICKS(10));
    ESP_ERROR_CHECK(gpio_set_level(BSP_LCD_TOUCH_RST, 1));
    vTaskDelay(pdMS_TO_TICKS(150));
    esp_err_t status = ESP_FAIL;
    for (int i = 0; i < 5; ++i) {
        status = i2c_master_probe(bus, ESP_LCD_TOUCH_IO_I2C_CST9217_ADDRESS, 20);
        if (status == ESP_OK)
            break;
        vTaskDelay(pdMS_TO_TICKS(20));
    }
    ESP_ERROR_CHECK(status);
    esp_lcd_panel_io_i2c_config_t config{};
    config.dev_addr = ESP_LCD_TOUCH_IO_I2C_CST9217_ADDRESS;
    config.control_phase_bytes = 1;
    config.lcd_cmd_bits = 8;
    config.flags.disable_control_phase = 1;
    config.scl_speed_hz = CONFIG_BSP_I2C_CLK_SPEED_HZ;
    config.transaction_timeout_ms = 25;
    esp_lcd_panel_io_handle_t io{};
    ESP_ERROR_CHECK(esp_lcd_new_panel_io_i2c(bus, &config, &io));
    esp_lcd_touch_config_t cfg{};
    cfg.x_max = cfg.y_max = diameter;
    cfg.rst_gpio_num = GPIO_NUM_NC;
    cfg.int_gpio_num = BSP_LCD_TOUCH_INT;
    cfg.flags.mirror_x = cfg.flags.mirror_y = 1;
    ESP_ERROR_CHECK(esp_lcd_touch_new_i2c_cst9217(io, &cfg, &touch));
    touch->config.rst_gpio_num = BSP_LCD_TOUCH_RST; // keep runtime recovery in the vendor driver
}
bool IRAM_ATTR transferDone(esp_lcd_panel_io_handle_t, esp_lcd_panel_io_event_data_t *, void *ctx) {
    BaseType_t wake = pdFALSE;
    vTaskNotifyGiveFromISR(static_cast<TaskHandle_t>(ctx), &wake);
    return wake == pdTRUE;
}

void sampleTouch(Pointer &input) {
    if (!input.active())
        return;
    esp_lcd_touch_point_data_t p{};
    uint8_t count = 0;
    auto status = esp_lcd_touch_read_data(touch);
    Tap tap{};
    const auto now = nowMs();
    if (status == ESP_OK)
        status = esp_lcd_touch_get_data(touch, &p, &count, 1);
    if (status == ESP_ERR_INVALID_RESPONSE) {
        if (!input.missingReport(now, tap))
            return;
    } else if (status != ESP_OK) {
        input.cancel();
        return;
    } else if (count) {
        input.press(p.x, p.y, now);
        // Leave room for lift/cancel. Never wait on the renderer from the LCD task.
        if (uxQueueSpacesAvailable(gestures) <= 1 || !input.preview(tap))
            return;
    } else if (!input.release(tap)) {
        return;
    }
    xQueueSend(gestures, &tap, 0);
}
struct PmuBus {
    i2c_master_dev_handle_t device = nullptr;
    bool open() {
        i2c_device_config_t config{};
        config.dev_addr_length = I2C_ADDR_BIT_LEN_7;
        config.device_address = 0x34;
        config.scl_speed_hz = 400000;
        return i2c_master_bus_add_device(bsp_i2c_get_handle(), &config, &device) == ESP_OK;
    }
    bool read(uint8_t reg, uint8_t &value) {
        return i2c_master_transmit_receive(device, &reg, 1, &value, 1, 10) == ESP_OK;
    }
    bool write(uint8_t reg, uint8_t value) {
        const uint8_t data[] = {reg, value};
        return i2c_master_transmit(device, data, sizeof data, 10) == ESP_OK;
    }
};
void present(void *) {
    Pointer input;
    BootButton boot;
    PowerButton power;
    PmuBus pmu;
    const bool hasPmu = pmu.open();
    if (hasPmu)
        power.poll(pmu, nowMs());
    ESP_LOGW("dial", "side keys: BOOT GPIO0, PWR AXP2101 %s", power.ready() ? "ready" : "unavailable");
    int64_t nextTouch = 0;
    auto poll = [&] {
        int64_t now = nowMs();
        if (now >= nextTouch) {
            const bool next = boot.sample(gpio_get_level(GPIO_NUM_0) == 0, now);
            const bool toggle = hasPmu && power.poll(pmu, now);
            if (toggle || next) {
                Tap key{};
                key.key = toggle ? SideKey::Power : SideKey::Next;
                input.cancel();
                xQueueSend(gestures, &key, 0); // Never block the DMA owner.
            }
            sampleTouch(input);
            nextTouch = now + 15;
        }
    };
    Frame job{};
    for (;;) {
        if (xQueueReceive(frames, &job, pdMS_TO_TICKS(15)) == pdTRUE) {
            // Fill one DMA strip while the other is on the wire. Never hand
            // the same buffer back to the CPU before its completion interrupt.
            int index = 0;
            bool pending = false;
            for (int y = 0; y < diameter; y += panel::rows) {
                auto transfer = [&](int x, int end) {
                    int h = std::min(panel::rows, diameter - y);
                    int w = panel::pack(dma[index], job.pixels, y, h, x, end);
                    if (pending)
                        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
                    ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(lcd, x, y, x + w, y + h, dma[index]));
                    index ^= 1;
                    pending = true;
                    poll();
                };
                if (job.partial)
                    job.damage.windows(y, transfer);
                else
                    transfer(panel::crop.x[y], diameter - panel::crop.x[y]);
            }
            if (pending)
                ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            input.show(job.page, job.hit);
            xSemaphoreGive(idle);
        }
        poll();
    }
}
Tap page() {
    return {{}, ui.screen(), ui.face(), ui.demo()};
}
void handle(const Tap &click) {
    if (click.key != SideKey::None) {
        const int before = ui.face();
        const bool demo = ui.demo();
        ui.sideKey(click.key, nowMs());
        saveFaceChoice(ui, before, demo);
        ESP_LOGW("dial", "key %s: screen=%s slot=%d", click.key == SideKey::Power ? "PWR" : "BOOT",
                 ui.asleep() ? "off" : "on", ui.face());
        return;
    }
    // A timed-out menu can still be the last transmitted page. Consume its
    // first touch solely to wake the panel, without dispatching a stale action.
    if (ui.asleep()) {
        if (click.slide == LightSlide::None && !click.swipe)
            ui.touch(0, 0, nowMs());
        return;
    }
    if (!click.matches(page()))
        return;
    if (click.slide != LightSlide::None) {
        auto action = ui.slideLight(click.lift, click.slide, nowMs());
        if (action.op == Op::Light)
            requestLink(action);
        return;
    }
    auto before = ui.mount();
    const int timeout = ui.clock.timeout;
    const auto beforePlan = ui.plan;
    auto action = ui.touch(click.point.x, click.point.y, nowMs(), click.swipe);
    saveFaceChoice(ui, click.face, click.demo);
    if (!click.demo && !ui.demo() && beforePlan != ui.plan)
        ui.planSaved(clockStorage && ui.plan.valid() &&
                     nvs_set_blob(clockStorage, "light_plan", &ui.plan, sizeof ui.plan) == ESP_OK &&
                     nvs_commit(clockStorage) == ESP_OK);
    if (!click.demo && !ui.demo() && timeout != ui.clock.timeout)
        ui.timeoutSaved(clockStorage && nvs_set_u8(clockStorage, "off_min", ui.clock.timeout) == ESP_OK &&
                        nvs_commit(clockStorage) == ESP_OK);
    if (!click.demo && !ui.demo() && before != ui.mount())
        ui.saveResult(saveMount(ui.mount()));
    if (action.op != Op::None)
        requestLink(action);
}

// Keep the published surface immutable until its last DMA strip has finished.
// A third buffer is only needed for a separate transform (menus and Jade).
uint16_t *spare(const uint16_t *avoid = nullptr) {
    for (auto *buf : buffers)
        if (buf && buf != visible && buf != avoid)
            return buf;
    return nullptr;
}
void repaint(const Tap *click) {
    readLink(view);
    ui.update(view, nowMs());
    if (click)
        handle(*click);
    pollPhone(ui);
    const bool motion = buffers[2] != nullptr;
    auto reading = localMotion(moving(view), ui.mount().bias, motion && ui.wantsImu());
    ui.motion(reading, motion);
    // Panel commands must follow the final DMA completion. Keep the BLE and
    // touch tasks alive, but stop drawing and sampling motion in standby.
    if (ui.asleep()) {
        if (!panelSleeping) {
            xSemaphoreTake(idle, portMAX_DELAY);
            bsp_display_brightness_set(0);
            esp_lcd_panel_disp_on_off(lcd, false);
            auto result = esp_lcd_panel_disp_sleep(lcd, true);
            ESP_LOGW("dial", "standby panel sleep: %s", esp_err_to_name(result));
            applied = -1;
            panelSleeping = true;
            xSemaphoreGive(idle);
        }
        return;
    }
    const bool wake = panelSleeping;
    if (wake) {
        xSemaphoreTake(idle, portMAX_DELAY);
        auto result = esp_lcd_panel_disp_sleep(lcd, false);
        if (result == ESP_OK)
            result = esp_lcd_panel_disp_on_off(lcd, true);
        panelSleeping = result != ESP_OK;
        ESP_LOGW("dial", "standby panel wake: %s", esp_err_to_name(result));
        xSemaphoreGive(idle);
        if (panelSleeping)
            return;
    }
    bool dirty = ui.dirty() || wake;
    auto wanted = ui.pose();
    // Keep the QR steady at the last readable angle. No IMU-driven frames
    // while scanning. Touch, status changes and the countdown still work.
    if (ui.screen() == Screen::Phone)
        wanted = Pose{shown.level};
    // The digit layer already consumed lateral and longitudinal G. The
    // outer transform may still need to rotate for installation alignment.
    const bool digitsOnly = ui.digitsOnly();
    dirty |= (projected || digitsOnly) && wanted != shown;
    // A rotated partial frame samples neighbors beyond each changed tile.
    // Keep a complete logical frame separate from the two DMA surfaces.
    static bool retained = false;
    const bool rotateDigits = motion && digitsOnly && wanted.level && ui.screen() == Screen::Home;
    if (dirty) {
        if (wake || retained != rotateDigits)
            ui.invalidatePlate();
        if (!retained || !rotateDigits)
            source = spare();
        retained = rotateDigits;
        projected = ui.render(source, stride, wanted, true);
        indexed = false;
    }
    int brightness = backlight.tick(ui.brightness(), !wake && ui.fadeLight(), nowMs());
    if (!dirty && wanted == shown && applied == brightness)
        return;
    auto output = source;
    Pose hit = projected || digitsOnly ? Pose{wanted.level} : wanted;
    auto damage = ui.damage();
    bool partial = ui.partialFrame() && projected;
    if (!projected && rotateDigits && ui.partialFrame() && shown.level == wanted.level) {
        output = spare(source);
        damage = glass.rotateDamage(source, output, stride, hit, damage);
        partial = true;
    } else if (!projected && (hit.tilted() || hit.level)) {
        if (!indexed) {
            glass.index(source, stride);
            indexed = true;
        }
        output = spare(source);
        glass.draw(source, output, stride, hit);
    }
    xSemaphoreTake(idle, portMAX_DELAY);
    if (applied != brightness && bsp_display_brightness_set(brightness) == ESP_OK)
        applied = brightness;
    if (dirty || wanted != shown) {
        visible = output;
        shown = wanted;
        Frame job{output, page(), hit, partial, damage};
        xQueueSend(frames, &job, portMAX_DELAY);
    } else {
        xSemaphoreGive(idle);
    }
}
} // namespace
extern "C" void app_main() {
    constexpr int bytes = diameter * panel::rows * sizeof(uint16_t);
    esp_lcd_panel_io_handle_t io{};
    bsp_display_config_t screen{bytes};
    ESP_ERROR_CHECK(bsp_display_new(&screen, &lcd, &io));
    initTouch();
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT));
    ESP_ERROR_CHECK(gpio_set_pull_mode(GPIO_NUM_0, GPIO_PULLUP_ONLY));
    ESP_ERROR_CHECK(bsp_display_brightness_init());
    for (auto &d : dma) {
        d = static_cast<uint32_t *>(heap_caps_aligned_alloc(64, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
        ESP_ERROR_CHECK(d ? ESP_OK : ESP_ERR_NO_MEM);
    }
    frames = xQueueCreate(1, sizeof(Frame));
    idle = xSemaphoreCreateBinary();
    gestures = xQueueCreate(4, sizeof(Tap));
    ESP_ERROR_CHECK(frames && idle && gestures ? ESP_OK : ESP_ERR_NO_MEM);
    TaskHandle_t display = nullptr;
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(present, "dial-lcd", 5120, nullptr, 6, &display, 1) == pdPASS
                        ? ESP_OK
                        : ESP_ERR_NO_MEM);
    esp_lcd_panel_io_callbacks_t callbacks{};
    callbacks.on_color_trans_done = transferDone;
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(io, &callbacks, display));
    xSemaphoreGive(idle);
    int light = 75;
    Preferences prefs;
    startLink(view, light, prefs);
    Mount mount = startInertial();
    auto buffer = []() {
        return static_cast<uint16_t *>(heap_caps_aligned_calloc(64, diameter * stride, sizeof(uint16_t),
                                                                MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    };
    for (auto &b : buffers)
        b = buffer();
    ESP_ERROR_CHECK(buffers[0] && buffers[1] ? ESP_OK : ESP_ERR_NO_MEM);
    visible = buffers[0];
    ui.begin(view, light, nowMs(), prefs, mount);
    ui.selectFace(summerFace); // Only the fallback. Restore a saved selection below.
    startFaces(ui);
    beginClock();
    ui.enablePhone();
#ifdef HALO_SCANLINE
    ESP_LOGW("dial", "Halo renderer: scanline");
#endif
    ESP_LOGW("dial", "v0.8.12 scheduled brightness=%d levels=%d/%d/%d/%d", ui.plan.automatic, ui.plan.percent[0],
             ui.plan.percent[1], ui.plan.percent[2], ui.plan.percent[3]);
    ESP_LOGW("dial", "UI ready, VIN setup available, face slot=%d, engine=%s", ui.face(),
             shelf().at(ui.face()).motion() ? "v2" : "classic");
    // Start the next frame while QSPI is transferring the previous frame.
    // A pending tap wakes the loop early. No queue of stale frames.
    Tap click{};
    bool touched = false;
    int64_t next = 0;
    unsigned carry = 0;
    for (;;) {
        auto start = esp_timer_get_time();
        repaint(touched ? &click : nullptr);
        if (ui.asleep()) {
            next = 0;
            touched = xQueueReceive(gestures, &click, pdMS_TO_TICKS(125)) == pdTRUE;
            continue;
        }
        const bool dialActive = !ui.showingClock() && ui.screen() == Screen::Home;
#ifdef HALO_SCANLINE
        const bool fast = dialActive && (ui.face() == haloFace || shelf().at(ui.face()).motion());
#else
        const bool fast = dialActive && shelf().at(ui.face()).motion();
#endif
        if (!next || touched || start - next > 50000)
            next = start;
        const unsigned hz = fast && ui.digitsOnly() ? 66 : fast ? 60 : 30;
        carry += 1000000 % hz;
        next += 1000000 / hz + carry / hz;
        carry %= hz;
        const auto wait = std::max<int64_t>(fast && carry ? 0 : 1, (next - esp_timer_get_time() + 500) / 1000);
        touched = xQueueReceive(gestures, &click, pdMS_TO_TICKS(wait)) == pdTRUE;
    }
}
