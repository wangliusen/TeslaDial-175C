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
bool turning = false;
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
SemaphoreHandle_t refresh = nullptr;
void wakeDisplay() {
    xSemaphoreGive(refresh); // Multiple samples coalesce. The latest view is in the link queue.
}
void postGesture(const Tap &tap) {
    if (xQueueSend(gestures, &tap, 0) == pdTRUE)
        wakeDisplay();
}
struct Frame {
    const uint16_t *pixels;
    Tap page;
    Pose hit;
    bool partial;
    panel::Damage damage;
    DriveTiming timing;
    speed::Delta digits{};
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
    postGesture(tap);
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
            const bool toggle = hasPmu && power.poll(pmu, now);
            if (toggle)
                boot = {};
            const auto action = toggle                ? SideKey::Power
                                : input.page().onDial ? boot.click(gpio_get_level(GPIO_NUM_0) == 0, now)
                                                      : SideKey::None;
            if (action != SideKey::None) {
                Tap key = input.page();
                key.key = action;
                input.cancel();
                postGesture(key);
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
            auto submit = [&](int x, int top, int w, int h) {
                if (pending)
                    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
                ESP_ERROR_CHECK(esp_lcd_panel_draw_bitmap(lcd, x, top, x + w, top + h, dma[index]));
                index ^= 1;
                pending = true;
                poll();
            };
            if (!job.digits.empty()) {
                // The unit and all unchanged pixels stay in panel memory.
                // Time glyph lookup and DMA preparation, excluding QSPI waits.
                auto begin = esp_timer_get_time();
                job.digits.windows(job.hit.level, job.page.hud, [&](const speed::Window &s) {
                    s.paint(reinterpret_cast<uint16_t *>(dma[index]));
                    job.timing.renderUs += unsigned(esp_timer_get_time() - begin);
                    submit(s.x, s.y, s.w, s.h);
                    begin = esp_timer_get_time();
                });
                job.timing.renderUs += unsigned(esp_timer_get_time() - begin);
            } else {
                for (int y = 0; y < diameter; y += panel::rows) {
                    auto transfer = [&](int x, int end) {
                        int h = std::min(panel::rows, diameter - y);
                        const int top = panel::panelY(y, h, job.page.hud);
                        int w = panel::pack(dma[index], job.pixels, y, h, x, end, job.page.hud);
                        submit(x, top, w, h);
                    };
                    if (job.partial)
                        job.damage.windows(y, transfer);
                    else
                        transfer(panel::crop.x[y], diameter - panel::crop.x[y]);
                }
            }
            if (pending)
                ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            if (pending && job.timing.received >= 0)
                drivePresented(job.timing, nowMs(), !job.digits.empty());
            // Don't deliver a delayed single click on a new page or face.
            if (!input.page().matches(job.page))
                boot = {};
            input.show(job.page, job.hit);
            xSemaphoreGive(idle);
        }
        poll();
    }
}
Tap page() {
    return {{}, ui.screen(), ui.face(), ui.demo(), ui.hud(), ui.onDial()};
}
void handle(const Tap &click) {
    if (click.key != SideKey::None) {
        if (click.key != SideKey::Power && !click.matches(page()))
            return;
        const int before = ui.face();
        const bool demo = ui.demo();
        ui.sideKey(click.key, nowMs());
        saveFaceChoice(ui, before, demo);
        const char *name = click.key == SideKey::Power ? "PWR" : click.key == SideKey::Hud ? "BOOT x2" : "BOOT";
        ESP_LOGW("dial", "key %s: screen=%s slot=%d hud=%d", name, ui.asleep() ? "off" : "on", ui.face(),
                 ui.hud());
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
    if (click.held) {
        ui.customize(nowMs());
        return;
    }
    if (click.slide != LightSlide::None) {
        auto action = ui.slideLight(click.lift, click.slide, nowMs());
        if (action.op == Op::Light)
            requestLink(action);
        return;
    }
    auto before = ui.mount();
    const bool gravity = ui.matrixGravity();
    const int timeout = ui.clock.timeout;
    const auto beforePlan = ui.plan;
    auto action = ui.touch(click.point.x, click.point.y, nowMs(), click.swipe);
    saveFaceChoice(ui, click.face, click.demo);
    if (!click.demo && gravity != ui.matrixGravity())
        saveMatrixGravity(ui);
    if (ui.savingColor())
        saveFaceColor(ui);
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
    auto timing = readLink(view);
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
        turning = false;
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
    // A mode transition has no reusable physical LCD pixels. Treat it
    // like a new surface, including in the retained Halo and Retro paths.
    static bool shownHud = false;
    const bool newSurface = wake || shownHud != ui.hud();
    if (newSurface) {
        ui.invalidatePlate();
        turning = false;
    }
    bool dirty = ui.dirty() || newSurface;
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
    if (newSurface)
        retained = false;
    // Jade and Matrix update the same logical image in place, even at zero degrees.
    // Never hand this image to DMA: only publish copies in the two other buffers.
    const bool matrix = ui.face() == matrixFace && digitsOnly && ui.screen() == Screen::Home;
    const bool jade = ui.face() == jadeFace && ui.onDial();
    const bool tiled = matrix || jade;
    const bool keepSource = motion && (tiled || (digitsOnly && wanted.level && ui.screen() == Screen::Home));
    static Ui::Readout current{};
    static int64_t settleAt = 0;
    static int field = 0;
    static Pose digitPose{};
    const auto now = nowMs();
    const bool canScan = motion && !fixedFace(ui.face()) && ui.face() < builtins &&
                         ui.screen() == Screen::Home && !ui.showingClock() &&
                         (ui.demo() || view.stage == Stage::Live);
    const bool tiltChanged = wanted.tiltX != shown.tiltX || wanted.tiltY != shown.tiltY;
    const bool halo = canScan && ui.face() == haloFace;
    const bool plane =
        halo || ui.face() == jadeFace || ui.face() == retroFace || (ui.face() == matrixFace && !digitsOnly);
    const bool changed = wanted.level != shown.level || (plane && tiltChanged);
    if (canScan && changed) settleAt = now + 85;
    const bool scan = canScan && (changed || (turning && now < settleAt));
    const bool retro = canScan && ui.face() == retroFace;
    const bool settling = turning && !scan;
    if (settling && !retro && !halo) {
        // Discard the two different rim angles and restore the normal
        // full-quality renderer before permitting further partial updates.
        ui.invalidatePlate();
        retained = false;
        dirty = true;
    }
    // Halo retains one logical face across acceleration, leveling and their
    // transitions. The LCD task sees only the two separate output surfaces.
    static bool haloRetained = false;
    bool haloSpeed = false;
    const bool firstHalo = halo && (!haloRetained || newSurface);
    haloRetained = halo;
    const bool entering = scan && !turning;
    turning = scan;
    bool whole = false;
    static bool retroRetained = false;
    const bool firstRetro = retro && (!retroRetained || newSurface);
    retroRetained = retro;
    // Measure only changed live readings. Stop before waiting for LCD DMA.
    const auto drawStart = timing.received >= 0 ? esp_timer_get_time() : 0;
    speed::Delta digits{};
    const bool direct = dirty && !newSurface && wanted == shown && ui.takeSpeedDelta(digits);
    if (direct) {
        dirty = !digits.empty();
    } else if (halo) {
        const auto key = ui.readout();
        const bool replace = firstHalo || entering || settling || key != current;
        const int delta = std::abs(wanted.level - shown.level);
        whole = firstHalo || key.gear != current.gear || key.demo != current.demo || key.soc != current.soc ||
                key.km != current.km || key.range != current.range || key.badge != current.badge ||
                key.palette != current.palette || (key.speed < 0) != (current.speed < 0) ||
                std::min(delta, 3600 - delta) > 120 || std::abs(wanted.tiltX - shown.tiltX) > 60 ||
                std::abs(wanted.tiltY - shown.tiltY) > 60;
        haloSpeed = scan && !entering && !whole && key.speed != current.speed && key.badge < 0;
        current = key;
        if (firstHalo || entering) {
            ui.invalidatePlate();
            retained = false;
        }
        if (replace) {
            // Never reuse a front buffer for the first logical motion frame.
            // After settling, restore the native lighting and scale emphasis.
            if (!scan || firstHalo || entering)
                source = spare();
            const auto frame = !scan ? HaloFrame::Native : haloSpeed ? HaloFrame::Speed : HaloFrame::Start;
            projected = ui.render(source, stride, scan ? Pose{} : wanted, true, frame);
            indexed = false;
        }
        dirty = replace || scan;
    } else if (retro) {
        // One complete logical image owned only by the renderer, two spare
        // surfaces for DMA. A new IMU sample never rebuilds the dial itself.
        if (firstRetro) {
            source = spare();
            ui.invalidatePlate();
            retained = false;
            dirty = true;
        }
        if (dirty) {
            projected = ui.render(source, stride, {}, true);
            indexed = false;
        }
        whole = firstRetro || settling || entering || (dirty && !ui.partialFrame());
        dirty |= whole || changed;
    } else if (scan) {
        auto key = ui.readout();
        whole = entering || newSurface || key != current;
        current = key;
        if (entering) {
            source = spare();
            ui.invalidatePlate();
            retained = false;
        }
        // The unrotated face stays separate from both LCD surfaces. Keep
        // live digit motion and every change of the displayed vehicle data.
        // Avoid rebuilding a whole Summer plate for subpixel changes while
        // rotating. Always measure from the last drawn pose, not the last tick.
        const int threshold = ui.face() == summerFace ? 8 : 1;
        const bool redrawDigits = digitsOnly && (std::abs(wanted.tiltX - digitPose.tiltX) >= threshold ||
                                                 std::abs(wanted.tiltY - digitPose.tiltY) >= threshold);
        dirty = whole || redrawDigits;
        if (dirty) {
            digitPose = digitsOnly ? wanted : Pose{};
            digitPose.level = 0;
            projected = ui.render(source, stride, digitPose, true);
            indexed = false;
        }
    } else if (dirty) {
        if (newSurface || retained != keepSource)
            ui.invalidatePlate();
        if (!retained || !keepSource)
            source = spare();
        retained = keepSource;
        projected = ui.render(source, stride, wanted, !tiled || motion);
        indexed = false;
    }
    int brightness = backlight.tick(ui.brightness(), !wake && ui.fadeLight(), nowMs());
    if (!dirty && (halo || wanted == shown) && applied == brightness)
        return;
    auto output = source;
    Pose hit = projected || digitsOnly ? Pose{wanted.level} : wanted;
    if (scan && !digitsOnly) {
        hit = wanted;
        hit.haloPlane = projected && halo;
    }
    auto damage = ui.damage();
    const bool flatRetro = ui.face() == retroFace && !wanted.level && !wanted.tilted() &&
                           !shown.level && !shown.tilted();
    bool partial = ui.partialFrame() && (projected || flatRetro);
    if (!scan && tiled && motion && ui.partialFrame() && shown.level == wanted.level && damage.empty()) {
        // Equal quantized offsets need neither a new panel transaction nor a
        // new touch transform. Still allow a brightness transition to finish.
        shown = wanted;
        if (applied == brightness) return;
        dirty = false;
    }
    if (!halo && scan && (dirty || wanted != shown)) {
        int delta = std::abs(wanted.level - shown.level);
        if (std::min(delta, 3600 - delta) > 7 || std::abs(wanted.tiltX - shown.tiltX) > 20 ||
            std::abs(wanted.tiltY - shown.tiltY) > 20)
            whole = true;
    }
    if (direct) {
        // Two readings suffice. Never sample a stale framebuffer to draw a digit.
        output = visible;
    } else if (halo && scan) {
        output = spare(source);
        damage = glass.haloScan(source, output, stride, hit, current.speed, whole, haloSpeed);
        partial = true;
    } else if (retro) {
        if (dirty || wanted != shown) {
            if (!scan && !whole && damage.empty() && wanted == shown) {
                if (applied == brightness)
                    return;
                dirty = false;
            } else {
                output = spare(source);
                field = whole ? 0 : (field + 1) % 3;
                damage = glass.instruments(source, output, stride, hit, damage, ui.instruments(), whole, scan,
                                           field);
                partial = true;
            }
        }
    } else if (scan) {
        if (dirty || wanted != shown) {
            output = spare(source);
            field = whole ? 0 : field == 1 ? 2 : 1;
            damage = glass.scan(source, output, stride, hit, field);
            partial = true;
        }
    } else if (tiled && motion && !wanted.level) {
        output = spare(source);
        partial = ui.partialFrame() && !shown.level;
        if (partial) {
            damage.copyTo(source, output, stride);
        } else {
            std::memcpy(output, source, diameter * stride * sizeof(uint16_t));
        }
    } else if (!projected && keepSource && ui.partialFrame() && shown.level == wanted.level) {
        output = spare(source);
        if (matrix)
            glass.rotateWindows(source, output, stride, hit, damage);
        else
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
    if (drawStart)
        timing.renderUs = unsigned(esp_timer_get_time() - drawStart);
    xSemaphoreTake(idle, portMAX_DELAY);
    if (applied != brightness && bsp_display_brightness_set(brightness) == ESP_OK)
        applied = brightness;
    if (dirty || wanted != shown) {
        visible = output;
        shown = wanted;
        shownHud = ui.hud();
        Frame job{output, page(), hit, partial, damage, ui.onDial() && !ui.demo() ? timing : DriveTiming{},
                  digits};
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
    refresh = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(frames && idle && gestures && refresh ? ESP_OK : ESP_ERR_NO_MEM);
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
    startLink(view, light, prefs, wakeDisplay);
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
    ESP_LOGW("dial", "v0.8.24 scheduled brightness=%d levels=%d/%d/%d/%d", ui.plan.automatic,
             ui.plan.percent[0], ui.plan.percent[1], ui.plan.percent[2], ui.plan.percent[3]);
    ESP_LOGW("dial", "HUD: BOOT x2, window=%d ms, active=%d", BootButton::doubleClickMs, ui.hud());
    ESP_LOGW("dial", "UI ready, VIN setup available, face slot=%d, engine=%s", ui.face(),
             shelf().at(ui.face()).motion() ? "v2" : "classic");
    // Start the next frame while QSPI is transferring the previous frame.
    // Both input and changed live readings wake the renderer early.
    Tap click{};
    bool touched = false;
    int64_t next = 0;
    unsigned carry = 0;
    auto waitForInput = [&](TickType_t ticks) {
        // Drain all queued touches even when binary wake signals coalesce.
        if (xSemaphoreTake(refresh, uxQueueMessagesWaiting(gestures) ? 0 : ticks) == pdTRUE)
            next = 0;
        touched = xQueueReceive(gestures, &click, 0) == pdTRUE;
    };
    for (;;) {
        auto start = esp_timer_get_time();
        repaint(touched ? &click : nullptr);
        if (ui.asleep()) {
            next = 0;
            waitForInput(pdMS_TO_TICKS(125));
            continue;
        }
        const bool dialActive = !ui.showingClock() && ui.screen() == Screen::Home;
#ifdef HALO_SCANLINE
        const bool fast = dialActive && (ui.face() == haloFace || ui.face() == retroFace || ui.digitsOnly() || shelf().at(ui.face()).motion());
#else
        const bool fast = dialActive && (ui.face() == retroFace || ui.digitsOnly() || shelf().at(ui.face()).motion());
#endif
        if (!next || touched || start - next > (turning ? 12000 : 50000))
            next = start;
        const unsigned hz = turning ? 60 : !fast ? 30 : ui.face() != matrixFace && ui.digitsOnly() ? 66 : 60;
        carry += 1000000 % hz;
        next += 1000000 / hz + carry / hz;
        carry %= hz;
        const auto wait = std::max<int64_t>(turning || (fast && carry) ? 0 : 1, (next - esp_timer_get_time() + 500) / 1000);
        waitForInput(pdMS_TO_TICKS(wait));
    }
}
