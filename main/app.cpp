#include "bsp/esp-bsp.h"
#include "bsp/display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "panel.hpp"
#include "halo_sync.hpp"
#include "power77_adc.hpp"
#include "veml7700.hpp"
#include "driver/usb_serial_jtag.h"
#include "screen70.hpp"
#include "sleep72.hpp"
#include "panel70.hpp"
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
#include "frame_clock.hpp"
#include "telemetry.hpp"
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
int64_t appEntered=0;
Snapshot view;
uint16_t *buffers[2]{};
const uint16_t *visible=nullptr;
extern const uint8_t bank[] asm("_binary_idle83_bin_start");
extern const uint8_t bankEnd[] asm("_binary_idle83_bin_end");
extern const uint8_t movies[] asm("_binary_movies_bin_start");
int applied=-1;
int64_t saveAfter=0;
std::atomic<unsigned> finished{0},wireTime{0},worstTransfer{0};
int64_t nowMs() {
    return esp_timer_get_time() / 1000;
}

QueueHandle_t gestures = nullptr, displayed = nullptr;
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
    bool partial, compact;
    panel::Damage damage;
    DriveTiming timing;
    screen70::Context context{};
};
QueueHandle_t frames = nullptr;
SemaphoreHandle_t idle = nullptr;
esp_lcd_panel_handle_t lcd = nullptr;
esp_lcd_panel_io_handle_t panelIo=nullptr;
std::atomic<uint32_t> badKey{0};
std::atomic_bool redraw{false};
screen70::PanelPolicy policy;
screen70::Context screenState() {
    return {unsigned(view.stage),uint32_t(uint8_t(view.drive.gear)),uint32_t(view.drive.speed),
            unsigned(ui.brightness()),unsigned(ui.drivingScreen()),screen70::trip.load()};
}
void screenEvent(screen70::Type type,uint32_t a=0,uint32_t b=0) {
    screen70::note(screenState(),uint32_t(nowMs()),type,a,b);
}
// Same 1.75C QSPI command as the board brightness function. Return the
// transaction status instead of treating a failed transfer as applied.
esp_err_t setLight(int value) {
    const uint8_t param=uint8_t(std::clamp(value,0,100)*255/100);
    return esp_lcd_panel_io_tx_param(panelIo,(0x02<<24)|(0x51<<8),&param,1);
}
bool command(unsigned id,esp_err_t result) {
    if (result==ESP_OK) return true;
    const auto now=nowMs();
    static int64_t nextError=0;
    if (!policy.fault || now>=nextError) {
        screenEvent(screen70::CommandError,id,uint32_t(result));
        nextError=now+30000;
    }
    policy.failed(now);
    return false;
}
uint32_t keyInfo(const PowerButton &p) {
    return unsigned(p.raw)|(unsigned(p.again)<<8)|(unsigned(p.chip)<<16)|(unsigned(p.event)<<24);
}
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
    bool block(uint8_t start,uint8_t *out,size_t size) {
        return i2c_master_transmit_receive(device,&start,1,out,size,3)==ESP_OK;
    }
    bool read(uint8_t reg, uint8_t &value) {
        return i2c_master_transmit_receive(device, &reg, 1, &value, 1, 10) == ESP_OK;
    }
    bool write(uint8_t reg, uint8_t value) {
        const uint8_t data[] = {reg, value};
        return i2c_master_transmit(device, data, sizeof data, 10) == ESP_OK;
    }
};
// Task-safe synchronous I2C transactions on the same permanent device.
// Only the input task consumes keys. Only the log task samples voltages.
PmuBus pmu;
bool hasPmu=false;
void monitorPower() {
    hasPmu=pmu.open();
    if (!hasPmu) return;
    auto &chip=power77::sensor;
    chip.externalOnly=true; // No cell installed. Never treat an open BAT pad as a backup.
    chip.start(pmu,uint32_t(nowMs()));
    power77::readSample=[](uint32_t ms) { return power77::sensor.sample(pmu,ms); };
    ESP_LOGW("dial","UI ready, Power77 PMU ADC=%u on=%02x off=%02x irq=%02x",
             unsigned(chip.enabled),unsigned(chip.on),unsigned(chip.off),unsigned(chip.irq));
}
// One permanent device on the BSP's existing I2C master. Only dial-log
// accesses it. Each transaction is bounded and integration is asynchronous.
struct LightBus {
    i2c_master_dev_handle_t dev=nullptr;
    bool open(){
        i2c_device_config_t cfg{};
        cfg.dev_addr_length=I2C_ADDR_BIT_LEN_7;
        cfg.device_address=ambient::Veml7700::address;
        cfg.scl_speed_hz=100000;
        return i2c_master_bus_add_device(bsp_i2c_get_handle(),&cfg,&dev)==ESP_OK;
    }
    bool probe(){
        return i2c_master_probe(bsp_i2c_get_handle(),ambient::Veml7700::address,5)==ESP_OK;
    }
    bool read(uint8_t reg,uint16_t& word){
        uint8_t bytes[2];
        if(i2c_master_transmit_receive(dev,&reg,1,bytes,2,5)!=ESP_OK)return false;
        word=uint16_t(bytes[0]|(bytes[1]<<8));
        return true;
    }
    bool write(uint8_t reg,uint16_t word){
        const uint8_t bytes[]={reg,uint8_t(word),uint8_t(word>>8)};
        return i2c_master_transmit(dev,bytes,sizeof bytes,5)==ESP_OK;
    }
};
LightBus lightBus;
ambient::Veml7700 sensor;
std::atomic<int> pendingLux{-1};
std::atomic<unsigned> sensorErrors{0};
void serviceLight(int64_t ms){
    if(ms<sensor.due)return;
    const int value=sensor.poll(lightBus,ms);
    if(value>=0)pendingLux.store(value);
    sensorErrors.store(sensor.errors);
}
// The CST9217 read path sleeps 2 ms between its TX and RX commands.
// Only this task owns gesture state. It observes completed LCD pages via
// a single-element mailbox, never by inspecting a buffer still in flight.
void readControls(void *) {
    Pointer input;
    BootButton boot;
    PowerButton power;
    int64_t nextKeyError=0;
    auto observeKey=[&](int64_t now) {
        if (power.event>=2 && now>=nextKeyError) {
            badKey.store(keyInfo(power));
            nextKeyError=now+30000;
            wakeDisplay();
        }
    };
    if (hasPmu) {
        power.poll(pmu, nowMs());
        observeKey(nowMs());
    }
    ESP_LOGW("dial", "side keys: BOOT GPIO0, PWR AXP2101 %s", power.ready() ? "ready" : "unavailable");
    TickType_t next = xTaskGetTickCount();
    for (;;) {
        Tap page{};
        if (xQueueReceive(displayed, &page, 0)==pdTRUE) {
            if (!input.page().matches(page)) boot = {};
            input.show(page);
        }
        const auto now = nowMs();
        const bool toggle = hasPmu && power.poll(pmu, now);
        observeKey(now);
        if (toggle) boot = {};
        const auto action = toggle ? SideKey::Power :
            input.page().onDial ? boot.click(gpio_get_level(GPIO_NUM_0) == 0, now) : SideKey::None;
        if (action == SideKey::Hud || action == SideKey::Power) {
            Tap key = input.page();
            key.key = action;
            if (toggle) key.powerInfo=keyInfo(power);
            input.cancel();
            postGesture(key);
        }
        sampleTouch(input);
        if (xTaskDelayUntil(&next,pdMS_TO_TICKS(8))==pdFALSE)
            next=xTaskGetTickCount();
    }
}
void present(void *) {
    Frame job{};
    unsigned measured = 0;

    int64_t nextDrawError=0;
    // tx_param(-1,nullptr,0) drains queued SPI transactions without issuing
    // a command in this IDF. Never reuse a buffer solely because time elapsed.
    auto drain=[](){
        while (esp_lcd_panel_io_tx_param(panelIo,-1,nullptr,0)!=ESP_OK)
            vTaskDelay(pdMS_TO_TICKS(100));
        ulTaskNotifyTake(pdTRUE,0);
    };
    for (;;) {
        if (xQueueReceive(frames, &job, portMAX_DELAY) == pdTRUE) {
            // Fill one DMA strip while the other is on the wire. Never hand
            // the same buffer back to the CPU before its completion interrupt.
            // Measure two normal full screen transfers even when waiting for the car.
            // The payload is unchanged. Never synchronize partial or out-of-order windows.
            const auto transferStart=esp_timer_get_time();
            const bool sync = !job.partial && measured<2;
            int index = 0;
            bool pending = false, failed=false;
            auto waitDma=[&]() {
                if (ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(500))) return;
                const auto start=nowMs();
                const bool log=start>=nextDrawError;
                if (log) screen70::note(job.context,start,screen70::LateDma,500);
                drain();
                if (log) {
                    screen70::note(job.context,nowMs(),screen70::DmaRecovered,uint32_t(nowMs()-start));
                    nextDrawError=nowMs()+30000;
                }
                // Abandon this frame rather than waiting 500 ms per remaining strip.
                pending=false;
                failed=true;
                redraw.store(true);
            };
            auto submit = [&](int x, int top, int w, int h) {
                if (failed) return;
                if (pending) waitDma();
                if (failed) return;
                if (sync && !pending) halo_sync::begin();
                const auto rc=esp_lcd_panel_draw_bitmap(lcd,x,top,x+w,top+h,dma[index]);
                if (rc!=ESP_OK) {
                    if (nowMs()>=nextDrawError) {
                        screen70::note(job.context,nowMs(),screen70::DrawFailed,uint32_t(rc));
                        nextDrawError=nowMs()+30000;
                    }
                    drain();
                    pending=false; failed=true;
                    redraw.store(true);
                    return;
                }
                index ^= 1;
                pending = true;
            };
            const bool hud = job.page.hud;
            job.damage.rectangles(!job.partial,hud,[&](int x,int y,int w,int h) {
                if (failed) return;
                if (job.compact)
                    panel::packMovie(dma[index], job.pixels, x, y, w, h, hud);
                else
                    panel::pack(dma[index], job.pixels, y, h, x, x+w, hud);
                submit(x,panel::panelY(y,h,hud),w,h);
            });
            if (pending) {
                waitDma();
                if (!failed) {
                    const auto done=nowMs();
                    screen70::lastFrame.store(uint32_t(done));
                    static bool first=true;
                    if(first){
                        first=false;
                        ESP_LOGW("dial","UI ready, first DMA done, app_to_frame_ms=%u standby=%d",unsigned(done-appEntered),job.page.standby);
                    }
                }
            }
            if (sync) {
                halo_sync::end(pending && !failed);
                if (measured < 2) {
                    halo_sync::report();

                }
                if (!failed && measured < 2) ++measured;
            }
            if (failed) {
                vTaskDelay(pdMS_TO_TICKS(60));
                xSemaphoreGive(idle);
                wakeDisplay();
                continue;
            }
            if (pending && job.timing.received >= 0)
                drivePresented(job.timing, nowMs(), job.partial);
            xQueueOverwrite(displayed,&job.page);
            if(pending){
                unsigned transfer=unsigned(esp_timer_get_time()-transferStart);
                ++finished;
                wireTime+=transfer;
                if(transfer>worstTransfer.load())worstTransfer.store(transfer);
            }
            xSemaphoreGive(idle);
        }
    }
}
nvs_handle_t uiStorage=0;
void saveLayout(int64_t now){
    static bool layoutDirty=false,animationDirty=false,lightDirty=false;
    if(ui.save||ui.saveAnimation||ui.saveLight){
        lightDirty|=ui.saveLight;ui.saveLight=false;
        layoutDirty|=ui.save;animationDirty|=ui.saveAnimation;
        saveAfter=now+900;ui.save=ui.saveAnimation=false;
    }
    if(!saveAfter||now<saveAfter||!uiStorage)return;
    saveAfter=0;
    const auto &value=ui.saved();
    if((layoutDirty&&nvs_set_blob(uiStorage,"layout88",&value,sizeof(value))!=ESP_OK)||
       (lightDirty&&nvs_set_u16(uiStorage,"als89",ui.lightPreference())!=ESP_OK)||
       (animationDirty&&nvs_set_u8(uiStorage,"idle82",ui.storedAnimation())!=ESP_OK)||
       nvs_commit(uiStorage)!=ESP_OK)ESP_LOGW("dial","layout save failed");
    else layoutDirty=animationDirty=lightDirty=false;
}
unsigned drawn=0,drawMicros=0,slowFrames=0;
void repaint(){
    DriveTiming timing=readLink(view);
    const int64_t ms=nowMs();
    ui.update(view,esp_timer_get_time(),pendingLux.exchange(-1));
    Tap tap{};
    for(int i=0;i<12&&xQueueReceive(gestures,&tap,0)==pdTRUE;i++){
        const Request op=ui.handle(tap);
        if(op.op!=Op::None&&!requestLink(op))ui.queueFailed();
        if(tap.key==SideKey::Power&&ui.drivingScreen())policy.requested=true;
    }
    if(auto info=badKey.exchange(0)){
        screenEvent(screen70::SignalError,info);
        if(ui.drivingScreen())policy.requested=true;
    }
    pollPhone(ui);
    saveLayout(ms);
    auto action=policy.tick(ms,ui.drivingScreen(),true,false);
    const bool refreshPanel=action==screen70::PanelPolicy::Action::Refresh;
    const bool adjust=action!=screen70::PanelPolicy::Action::None||(!policy.fault&&applied!=ui.brightness());
    uint16_t *dest=visible==buffers[0]?buffers[1]:buffers[0];
    panel::Damage dirty{};
    bool full=false;
    const int64_t start=esp_timer_get_time();
    const bool draw=ui.render(dest,visible,start,redraw.exchange(false)||refreshPanel,dirty,full);
    if(!draw&&!adjust)return;
    if(draw){
        timing.drawUs=start;
        timing.renderUs=unsigned(esp_timer_get_time()-start);
        ++drawn;drawMicros+=timing.renderUs;
        if(timing.renderUs>16667)++slowFrames;
    }
    // Draw concurrently with DMA. Only swap after the last strip has returned.
    xSemaphoreTake(idle,portMAX_DELAY);
    if(adjust){
        bool ok=!refreshPanel||command(6,esp_lcd_panel_disp_on_off(lcd,true));
        if(command(7,setLight(ui.brightness())))applied=ui.brightness();else ok=false;
        if(ok&&refreshPanel&&policy.fault){policy.fault=false;screenEvent(screen70::CommandRecovered);}
    }
    if(draw){
        visible=dest;
        Frame job{dest,ui.page(),!full,ui.compactFrame(),dirty,ui.isLiveDial()?timing:DriveTiming{},screenState()};
        xQueueSend(frames,&job,portMAX_DELAY);
    }else xSemaphoreGive(idle);
}
void reportRate(int64_t now,bool scheduled){
    static int64_t from=now;
    static unsigned loops=0;
    if(scheduled)++loops;
    const int64_t dt=now-from;
    if(dt<2000000)return;
    const unsigned completed=finished.exchange(0),transfer=wireTime.exchange(0),peak=worstTransfer.exchange(0);
    if(usb_serial_jtag_is_connected()){
        const auto te=halo_sync::detail::read().te.period(now);
        telemetry::postRate({
            unsigned(loops*10000000ULL/dt),unsigned(completed*10000000ULL/dt),
            drawn?drawMicros/drawn:0,completed?transfer/completed:0,peak,slowFrames,te,
            unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),ui.idleClip(),ui.mediaReady()?3:1,
            ui.ambientLux10(),ui.ambientBase(),int(ui.layout.light),applied,sensorErrors.load()});
    }
    loops=drawn=drawMicros=slowFrames=0;from=now;
}
} // namespace
extern "C" void app_main() {
    constexpr int bytes = diameter * panel::rows * sizeof(uint16_t);
    // CO5300 reset and CST9217 reset have separate pins on this board.
    // Preserve every BSP delay. Run the other initialization while the LCD sleeps.
    static_assert(BSP_LCD_RST!=BSP_LCD_TOUCH_RST);
    appEntered=nowMs();
    const auto ready=xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(ready?ESP_OK:ESP_ERR_NO_MEM);
    auto initPanel=[](void *arg){
        bsp_display_config_t config{diameter*panel::rows*sizeof(uint16_t)};
        ESP_ERROR_CHECK(bsp_display_new(&config,&lcd,&panelIo));
        xSemaphoreGive(static_cast<SemaphoreHandle_t>(arg));
        vTaskDelete(nullptr);
    };
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(initPanel,"dial-init",5120,ready,4,nullptr,0)==pdPASS
                    ?ESP_OK:ESP_ERR_NO_MEM);
    initTouch();
    monitorPower();
    if(lightBus.open())telemetry::serviceLight=serviceLight;
    else ESP_LOGW("dial","ALS unavailable, manual brightness");
    ESP_ERROR_CHECK(gpio_set_direction(GPIO_NUM_0, GPIO_MODE_INPUT));
    ESP_ERROR_CHECK(gpio_set_pull_mode(GPIO_NUM_0, GPIO_PULLUP_ONLY));
    for (auto &d : dma) {
        d = static_cast<uint32_t *>(heap_caps_aligned_alloc(64, bytes, MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
        ESP_ERROR_CHECK(d ? ESP_OK : ESP_ERR_NO_MEM);
    }
    frames = xQueueCreate(1, sizeof(Frame));
    idle = xSemaphoreCreateBinary();
    gestures = xQueueCreate(12, sizeof(Tap));
    displayed = xQueueCreate(1, sizeof(Tap));
    refresh = xSemaphoreCreateBinary();
    ESP_ERROR_CHECK(frames && idle && gestures && displayed && refresh ? ESP_OK : ESP_ERR_NO_MEM);
    int light = 75;
    Preferences prefs;
    startLink(view, light, prefs, wakeDisplay);
    Mount mount=startInertial();
    auto allocate=[](size_t n){
        auto *m=heap_caps_aligned_calloc(64,1,n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
        ESP_ERROR_CHECK(m?ESP_OK:ESP_ERR_NO_MEM);
        return m;
    };
    constexpr unsigned bytesPerFrame=466*466*2;
    for(auto &b:buffers)b=static_cast<uint16_t*>(allocate(bytesPerFrame));
    auto *plate=static_cast<uint16_t*>(allocate(bytesPerFrame));
    auto *movieRam=static_cast<Movie::Memory*>(allocate(sizeof(Movie::Memory)));
    visible=buffers[0];
    uint8_t selected=0;
    if(nvs_open("dial80",NVS_READWRITE,&uiStorage)==ESP_OK){
        Layout layout;
        size_t size=sizeof layout;
        if(nvs_get_blob(uiStorage,"layout88",&layout,&size)==ESP_OK&&size==sizeof(layout)&&layout.valid()){
            ui.layout=layout;
        }else{
            Layout87 old;
            size=sizeof(old);
            if(nvs_get_blob(uiStorage,"layout",&old,&size)==ESP_OK&&size==sizeof(old))
                ui.layout.import87(old);
        }
        uint16_t anchor=0;
        if(nvs_get_u16(uiStorage,"als89",&anchor)==ESP_OK)ui.restoreLight(anchor);
        uint8_t prior=0;
        if(nvs_get_u8(uiStorage,"idle82",&prior)==ESP_OK)selected=Ui::fromStored(prior);
    }
    // The public build carries all three loops within the app partition.
    if(!ui.mount(bank,uintptr_t(bankEnd)-uintptr_t(bank),selected))
        ESP_LOGW("dial","idle media unavailable, using first loop");
    const auto prepared=nowMs();
    xSemaphoreTake(ready,portMAX_DELAY);
    vSemaphoreDelete(ready);
    halo_sync::start();
    // On 1.75C BSP init just writes 100%. Let the first repaint program the
    // measured or saved brightness before the first DMA instead.
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(readControls, "dial-input", 3584, nullptr, 4, nullptr, 1) == pdPASS
                        ? ESP_OK
                        : ESP_ERR_NO_MEM);
    TaskHandle_t display = nullptr;
    ESP_ERROR_CHECK(xTaskCreatePinnedToCore(present, "dial-lcd", 5120, nullptr, 6, &display, 1) == pdPASS
                        ? ESP_OK
                        : ESP_ERR_NO_MEM);
    esp_lcd_panel_io_callbacks_t callbacks{};
    callbacks.on_color_trans_done = transferDone;
    ESP_ERROR_CHECK(esp_lcd_panel_io_register_event_callbacks(panelIo, &callbacks, display));
    xSemaphoreGive(idle);
    ESP_LOGW("dial","UI ready, preparation_ms=%u panel_wait_ms=%u",
             unsigned(prepared-appEntered),unsigned(nowMs()-prepared));
    ui.begin(view,esp_timer_get_time(),movies,movieRam,plate);
    ESP_LOGW("dial","UI ready, lab8.9-public 60Hz, QSPI, 3 faces, idle=%d, clips=%d, PSRAM free=%u",ui.selectedAnimation(),ui.mediaReady()?3:1,
             unsigned(heap_caps_get_free_size(MALLOC_CAP_SPIRAM)));
    // Exact rational deadline. Link samples and touches may preempt the next tick.
    FrameClock clock{esp_timer_get_time()};
    for(;;){
        const bool scheduled=clock.consume(esp_timer_get_time());
        localMotion(moving(view),mount.bias,false);
        repaint();
        reportRate(esp_timer_get_time(),scheduled);
        xSemaphoreTake(refresh,pdMS_TO_TICKS(clock.waitMs(esp_timer_get_time())));
    }
}
