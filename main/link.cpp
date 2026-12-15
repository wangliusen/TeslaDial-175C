#include "link.hpp"
#include "fields.hpp"
#include "drive_stream.hpp"
#include "parking_guard.hpp"
#include "store.hpp"
#include "radio.hpp"
#include "vehicle.h"
#include "vin_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "psa/crypto.h"
#include <memory>

namespace dial {
namespace {
using namespace TeslaBLE;
constexpr auto passive = WakePolicy::NO_WAKE_SKIP;
static_assert(Keys_Role_ROLE_VEHICLE_MONITOR == 5);
struct Publication {
    Snapshot view;
    DriveTiming change;
};
QueueHandle_t actions = nullptr, views = nullptr;
void (*notifyDisplay)() = nullptr;
portMUX_TYPE statsLock = portMUX_INITIALIZER_UNLOCKED;
struct Presentations {
    DisplayStats normal, direct;
};
Presentations stats;
Presentations takeStats() {
    portENTER_CRITICAL(&statsLock);
    auto result = stats;
    stats = {};
    portEXIT_CRITICAL(&statsLock);
    return result;
}
int64_t millisNow() {
    return esp_timer_get_time() / 1000;
}

class Controller {
    std::shared_ptr<Store> store_ = std::make_shared<Store>();
    std::shared_ptr<Radio> ble_ = std::make_shared<Radio>();
    std::unique_ptr<Vehicle> car_;
    std::vector<uint8_t> rx_;
    Snapshot state_, published_;
    BleStatus firstFailure_;
    DriveStream stream_;
    DriveTiming change_;
    BatteryStream battery_;
    unsigned energyReplies_ = 0, socReplies_ = 0, rangeReplies_ = 0, combined_ = 0, single_ = 0;
    int64_t reportAt_ = 0;
    unsigned samples_ = 0, gapMax_ = 0, delayMax_ = 0, delaySum_ = 0, expired_ = 0;
    bool enroll_ = false, scanStarted_ = false, rejected_ = false, keyRefused_ = false, paired_ = false;
    ParkingGuard guard_;
    bool gotData_ = false;
    int64_t now_ = 0, deadline_ = 0, reconnect_ = 0, scanAfter_ = 0;
    int retries_ = 0;
    unsigned idleFailures_ = 0;
    void stage(Stage s, int ms = 0) {
        if (state_.stage != s)
            ESP_LOGW("dial-link", "stage=%u", unsigned(s));
        state_.stage = s;
        deadline_ = ms ? now_ + ms : 0;
    }
    void clearReadings() {
        stream_ = {};
        change_ = {};
        takeStats();
        battery_ = {};
        gotData_ = false;
        energyReplies_ = socReplies_ = rangeReplies_ = combined_ = single_ = 0;
        samples_ = gapMax_ = delayMax_ = delaySum_ = expired_ = 0;
        reportAt_ = 0;
    }
    void close() {
        if (car_ && car_->is_connected())
            car_->set_connected(false);
        car_.reset();
        ble_->close();
        state_.ble = {};
        state_.retrying = false;
        firstFailure_ = {};
        clearReadings();
        guard_ = {};
        idleFailures_ = 0;
        enroll_ = scanStarted_ = rejected_ = keyRefused_ = paired_ = false;
        reconnect_ = 0;
    }
    void fail(Stage s, bool retryable = false) {
        close();
        if (s == Stage::NoKey && store_->hasKey() && !store_->mark(false))
            s = Stage::Storage;
        if (retryable && store_->known()) {
            int ms = std::min(60000, 3000 * (1 << std::min(5, retries_)));
            retries_ = std::min(6, retries_ + 1);
            s = Stage::Retry;
            reconnect_ = now_ + ms;
        }
        stage(s);
    }
    void scan(bool enroll, bool second = false) {
        close();
        if (!validVIN(store_->vin()) || (!enroll && !store_->hasKey())) {
            stage(Stage::NoKey);
            return;
        }
        enroll_ = enroll;
        state_.retrying = second;
        scanAfter_ = now_ + (second ? 1100 : 450);
        stage(Stage::Scanning, 18000);
    }
    void transport(BleStatus error) {
        const bool retry = canRetryHandshake(state_, error.step);
        ESP_LOGW("dial-ble", "stage=%u step=%u status=0x%04X closed=%d retry=%d", unsigned(state_.stage),
                 unsigned(error.step), unsigned(error.code), int(error.disconnected), int(retry));
        if (retry) {
            scan(enroll_, true);
            firstFailure_ = error;
            return;
        }
        fail(Stage::Transport, true);
        state_.ble = error;
    }
    void notFound() {
        // Don't hide a useful controller code when the car disappears
        // during the second scan.
        if (state_.retrying && firstFailure_.step != BleStep::None)
            transport(firstFailure_);
        else
            fail(Stage::NotFound, true);
    }
    void act(const Request &r) {
        if (r.op == Op::Light) {
            store_->setLight(r.light);
            return;
        }
        if (moving(state_))
            return;
        switch (r.op) {
        case Op::SavePrefs:
            store_->savePrefs(r.prefs);
            break;
        case Op::Pair:
            if (!store_->known() && !busy(state_.stage) && store_->select(r.vin))
                scan(true);
            break;
        case Op::Retry:
            if (store_->hasKey() && !busy(state_.stage))
                scan(false);
            break;
        case Op::Stop:
            close();
            stage(Stage::Stopped);
            break;
        case Op::Forget:
            close();
            retries_ = 0;
            if (!store_->clear())
                stage(Stage::Storage);
            else
                state_ = Snapshot{};
            break;
        default:
            break;
        }
    }
    void verify() {
        stage(Stage::Verifying, 38000);
        guard_ = {};
    }
    void setupVehicle() {
        state_.retrying = false;
        state_.ble = {};
        car_ = std::make_unique<Vehicle>(ble_, store_);
        car_->set_vin(store_->vin());
        if (store_->hasKey() && !car_->has_private_key()) {
            fail(Stage::Storage);
            return;
        }
        car_->set_key_not_paired_callback([this] { keyRefused_ = true; });
        car_->set_vehicle_status_callback([this](const VCSEC_VehicleStatus &status) {
            if (state_.stage != Stage::Card)
                guard_.observe(status, millisNow());
        });
        car_->set_correlated_charge_state_callback([this](const CarServer_ChargeState &a) {
            if (!guard_.allowed())
                return;
            const auto sample = batteryAndRange(a);
            now_ = millisNow();
            if (battery_.accept(sample, now_)) {
                ++energyReplies_;
                socReplies_ += sample.soc != missing;
                rangeReplies_ += sample.km != missing;
            }
        });
        car_->set_drive_state_callback([this](const CarServer_DriveState &a) {
            if (!guard_.allowed())
                return;
            const int64_t stamp = a.has_timestamp && a.timestamp.seconds > 0 &&
                                          a.timestamp.seconds < 4102444800LL && a.timestamp.nanos >= 0 &&
                                          a.timestamp.nanos < 1000000000
                                      ? a.timestamp.seconds * 1000LL + a.timestamp.nanos / 1000000
                                      : -1;
            const auto previous = stream_.received;
            const auto received = millisNow();
            if (!stream_.accept(speedAndGear(a), stamp, received))
                return;
            guard_.drive(stream_.value);
            // Reuse accepted drive samples. Never poll or wake a car for the clock.
            if (stamp >= 1577836800000LL && (!state_.vehicleUtc || stamp / 1000 >= state_.vehicleUtc + 600))
                state_.vehicleUtc = stamp / 1000;
            now_ = received;
            if (state_.stage == Stage::Live && stream_.sent >= 0) {
                if (stream_.changed == received)
                    change_ = {stream_.sent, received};
                const unsigned delay = unsigned(now_ - stream_.sent);
                delaySum_ += delay;
                delayMax_ = std::max(delayMax_, delay);
                if (previous >= 0)
                    gapMax_ = std::max(gapMax_, unsigned(now_ - previous));
                ++samples_;
            }
            gotData_ = true;
        });
        car_->set_poll_result_callback([this](const std::string &, const OperationResult &result) {
            if (state_.stage == Stage::Live && result.is_failure())
                ++expired_;
        });
        car_->set_connected(true);
        if (enroll_) {
            // Only a local confirmation can reach this call. Never silently retry
            // enrollment after reconnect, rejection or reset.
            enroll_ = false;
            stage(Stage::Card, 28000);
            car_->pair(Keys_Role_ROLE_VEHICLE_MONITOR, [this](OperationResult r) {
                if (r.is_success())
                    paired_ = true;
                else
                    rejected_ = true;
            });
        } else
            verify();
    }
    void incoming() {
        for (unsigned n = 0; n < 32; n++) {
            Event ev = ble_->poll(rx_);
            switch (ev) {
            case Event::None:
                return;
            case Event::Found:
                stage(Stage::Gatt, 18000);
                break;
            case Event::Ready:
                setupVehicle();
                break;
            case Event::Data:
                if (car_)
                    car_->on_rx_data(rx_);
                break;
            case Event::NotFound:
                notFound();
                return;
            case Event::Closed:
            case Event::Fault:
                if (busy(state_.stage) || state_.stage == Stage::Live || standby())
                    transport(ble_->status());
                return;
            }
        }
    }
    bool standby() const {
        return state_.stage == Stage::Sleeping || state_.stage == Stage::Standby;
    }
    void schedule() {
        if (!standby() && state_.stage != Stage::Live && state_.stage != Stage::Verifying)
            return;
        if (state_.stage == Stage::Live && now_ >= reportAt_) {
            ESP_LOGW("dial-rate", "10s samples=%u mean_ms=%u peak_ms=%u max_gap_ms=%u failed=%u energy=%u",
                     samples_, samples_ ? delaySum_ / samples_ : 0, delayMax_, gapMax_, expired_, energyReplies_);
            // Counts only. Never log the VIN, individual readings or raw frames.
            ESP_LOGW("dial-energy", "combined=%u single=%u soc_fields=%u range_fields=%u",
                     combined_, single_, socReplies_, rangeReplies_);
            const auto frames = takeStats();
            auto report = [](const char *tag, const DisplayStats &drawn) {
                if (!drawn.count)
                    return;
                ESP_LOGW(tag,
                         "changes=%u rx_dma_ms=%u rx_peak_ms=%u poll_dma_ms=%u peak_ms=%u le150=%u "
                         "render_us=%u render_peak_us=%u",
                         drawn.count, drawn.localSum / drawn.count, drawn.localMax,
                         drawn.totalSum / drawn.count, drawn.totalMax, drawn.within,
                         drawn.renderSum / drawn.count, drawn.renderMax);
            };
            report("dial-latency", frames.normal);
            report("dial-speed", frames.direct);
            energyReplies_ = socReplies_ = rangeReplies_ = combined_ = single_ = 0;
            samples_ = delaySum_ = delayMax_ = gapMax_ = expired_ = 0;
            reportAt_ = now_ + 10000;
        }
        if (ble_->writing() || car_->pending_command_count())
            return;
        // This gate precedes every CarServer path, including the charge-only retry.
        if (guard_.due(now_)) {
            guard_.begin();
            car_->vcsec_poll(passive, [this](OperationResult r) {
                guard_.finish(r.is_success(), millisNow());
                const bool valid = r.is_success() && guard_.reply != ParkingGuard::Mode::Check;
                idleFailures_ = guard_.quiet() && !valid ? idleFailures_ + 1 : 0;
                if (guard_.quiet() && car_->is_connected())
                    ESP_LOGW("dial-idle", "status_ok=%d asleep=%d", int(valid),
                             int(guard_.mode == ParkingGuard::Mode::Asleep));
            });
            return;
        }
        if (standby() || !guard_.allowed())
            return;
        ble_->tuneForDriving(guard_.driving, now_);
        // Logging and an occasional controller negotiation can consume time.
        now_ = millisNow();
        using namespace std::chrono;
        if (state_.stage == Stage::Live &&
            battery_.recover(now_, stream_.received, guard_.driving ? stream_.changed : -1)) {
            ++single_;
            car_->latest_charge_poll(milliseconds(ble_->payload() < 100 ? 850 : 550));
            return;
        }
        if (!stream_.due(now_, false))
            return;
        stream_.begin(now_);
        if (state_.stage == Stage::Verifying) {
            car_->drive_state_poll(passive);
            return;
        }
        const bool withCharge = battery_.include(now_, stream_.fresh(now_));
        combined_ += withCharge;
        car_->latest_drive_poll(milliseconds(ble_->payload() < 100 ? 1400 : 750), withCharge);
        // The queue and GATT writer were both empty above. Dispatch
        // this fresh read before going back to sleep.
        car_->loop();
    }
    void run() {
        if (reconnect_ && now_ >= reconnect_)
            scan(false);
        if (state_.stage == Stage::Scanning && !scanStarted_ && now_ >= scanAfter_ && ble_->synced()) {
            auto ad = get_vin_advertisement_name(store_->vin());
            if (ad.empty()) {
                transport({BleStep::Name});
                return;
            }
            if (!ble_->start(ad, state_.retrying && firstFailure_.step == BleStep::Mtu)) {
                transport(ble_->status());
                return;
            }
            scanStarted_ = true;
            deadline_ = now_ + 16500;
        }
        incoming();
        if (deadline_ && now_ >= deadline_) {
            if (state_.stage == Stage::Card)
                fail(Stage::Denied);
            else if (state_.stage == Stage::Verifying)
                fail(Stage::NoData, true);
            else if (!ble_->synced())
                fail(Stage::Radio);
            else if (state_.stage == Stage::Scanning && ble_->status().step != BleStep::Unavailable)
                notFound();
            else {
                ble_->timeout();
                transport(ble_->status());
            }
            return;
        }
        if (!car_)
            return;
        const bool txReady = !ble_->writing();
        if (txReady || state_.stage == Stage::Live)
            car_->loop(txReady);
        if (store_->fault) {
            fail(Stage::Storage);
            return;
        }
        if (ble_->status().step == BleStep::Write && ble_->status().code) {
            transport(ble_->status());
            return;
        }
        if (keyRefused_) {
            fail(Stage::NoKey);
            return;
        }
        if (rejected_) {
            fail(Stage::Denied);
            return;
        }
        if (!car_->is_connected()) {
            transport({BleStep::Session});
            return;
        }
        if (paired_) {
            paired_ = false;
            verify();
        }
        if (idleFailures_ >= 2) {
            // A stale GATT connection must not strand the clock after unlock.
            fail(Stage::NoData, true);
            return;
        }
        if (guard_.quiet()) {
            const Stage idle = guard_.mode == ParkingGuard::Mode::Asleep ? Stage::Sleeping : Stage::Standby;
            if (!standby()) {
                clearReadings();
                // A lock notification can arrive during a drive/charge query.
                // Drop that connection instead of allowing a queued retry.
                if (!guard_.pending && car_->pending_command_count()) {
                    close();
                    stage(idle);
                    reconnect_ = now_ + ParkingGuard::idleMs;
                    return;
                }
            }
            if (state_.stage != idle)
                stage(idle);
            retries_ = 0;
        } else if (standby() && guard_.allowed()) {
            // Resume with a new sample, never replay the parked values.
            stage(Stage::Verifying, 38000);
        }
        if (state_.stage == Stage::Verifying && gotData_ && guard_.allowed()) {
            if (!store_->mark(true)) {
                fail(Stage::Storage);
                return;
            }
            retries_ = 0;
            stage(Stage::Live);
            reportAt_ = now_ + 10000;
        }
        if (state_.stage == Stage::Live && now_ - stream_.received > 12000) {
            fail(Stage::NoData, true);
            return;
        }
    }
    void publish() {
        if (state_.stage == Stage::Scanning || state_.stage == Stage::Gatt)
            state_.ble = ble_->status();
        std::memcpy(state_.vin, store_->vin(), 18);
        state_.hasKey = store_->hasKey();
        state_.known = store_->known();
        state_.drive = state_.stage == Stage::Live ? stream_.visible(now_) : Drive{};
        state_.battery = state_.stage == Stage::Live ? battery_.visible(now_) : Energy{};
        state_.seconds = deadline_ > now_ ? int((deadline_ - now_ + 999) / 1000) : 0;
        if (!(published_ == state_)) {
            const bool changed =
                published_.drive.speed != state_.drive.speed || published_.drive.gear != state_.drive.gear;
            Publication latest{state_, change_};
            xQueueOverwrite(views, &latest);
            published_ = state_;
            if (changed && notifyDisplay)
                notifyDisplay();
        }
    }

  public:
    bool init(Snapshot &boot, int &light, Preferences &prefs) {
        now_ = millisNow();
        if (!store_->init(light)) {
            boot.stage = Stage::Storage;
            return false;
        }
        prefs = store_->prefs();
        if (psa_crypto_init() != PSA_SUCCESS || !ble_->init()) {
            boot.stage = Stage::Radio;
            return false;
        }
        if (store_->hasKey())
            scan(false);
        publish();
        boot = state_;
        return true;
    }
    void loop() {
        for (;;) {
            now_ = millisNow();
            Request r;
            while (xQueueReceive(actions, &r, 0) == pdTRUE)
                act(r);
            run();
            // Make a completed read visible before preparing the next request.
            publish();
            if (car_)
                schedule();
            unsigned waitMs = car_ ? 4 : 35;
            if (car_ && state_.stage == Stage::Live && guard_.driving && stream_.next > now_ &&
                !ble_->writing() && !car_->pending_command_count())
                waitMs = unsigned(std::min<int64_t>(waitMs, stream_.next - now_));
            ble_->wait(waitMs);
        }
    }
};
} // namespace

void startLink(Snapshot &boot, int &light, Preferences &prefs, void (*wakeDisplay)()) {
    notifyDisplay = wakeDisplay;
    views = xQueueCreate(1, sizeof(Publication));
    actions = xQueueCreate(8, sizeof(Request));
    if (!views || !actions) {
        boot.stage = Stage::Radio;
        return;
    }
    auto c = new Controller;
    if (!c->init(boot, light, prefs))
        return;
    if (xTaskCreatePinnedToCore([](void *p) { static_cast<Controller *>(p)->loop(); }, "tesla-link", 36864, c,
                                5, nullptr, 0) != pdPASS) {
        boot.stage = Stage::Radio;
        boot.known = false;
        Publication latest{boot, {}};
        xQueueOverwrite(views, &latest);
    }
}
DriveTiming readLink(Snapshot &s) {
    Publication latest;
    if (!views || xQueueReceive(views, &latest, 0) != pdTRUE)
        return {};
    const bool changed = s.drive.speed != latest.view.drive.speed || s.drive.gear != latest.view.drive.gear;
    s = latest.view;
    return changed && s.stage == Stage::Live && s.drive.speed != missing ? latest.change : DriveTiming{};
}
void drivePresented(DriveTiming timing, int64_t completed, bool directSpeed) {
    portENTER_CRITICAL(&statsLock);
    (directSpeed ? stats.direct : stats.normal).add(timing, completed);
    portEXIT_CRITICAL(&statsLock);
}
bool requestLink(const Request &r) {
    return actions && xQueueSend(actions, &r, 0) == pdTRUE;
}
} // namespace dial
