#include "link.hpp"
#include "fields.hpp"
#include "drive_stream.hpp"
#include "parking_guard.hpp"
#include "store.hpp"
#include "radio.hpp"
#include "recovery71.hpp"
#include "vehicle.h"
#include "vin_utils.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_attr.h"
#include "esp_system.h"
#include "esp_heap_caps.h"
#include "psa/crypto.h"
#include <memory>
#include "telemetry.hpp"
#include "quantized_predictor.hpp"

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
    PhoneTrip phone_;
    road66::State road_;
    road66::Record pendingFault_{};
    int64_t failedUs_=0;
    uintptr_t failedTag_=0;
    // Keep the 200 ms GAP capture even on the 220 ms recovery path.
    void flushFault(bool force=false) {
        if (!pendingFault_.id || (!force && esp_timer_get_time()-failedUs_<200000)) return;
        ble_->describeGap(failedTag_,failedUs_,pendingFault_.data+12);
        pendingFault_.hash=pendingFault_.digest();
        road66::post(pendingFault_);
        pendingFault_={};
    }
    QuantizedPredictor predictor_;  // only the controller accesses the observer
    void feedMotion(int64_t until) {
        auto q=telemetry::motionQueue;
        if (!q) return;
        telemetry::MotionInput m{};
        for (int i=0; i<12 && xQueuePeek(q,&m,0)==pdTRUE && m.sampled<=until; ++i) {
            if (xQueueReceive(q,&m,0)!=pdTRUE) break;
            predictor_.motion(m.sampled,{m.ax,m.ay,m.az},{m.gx,m.gy,m.gz});
        }
    }
    unsigned queryNo_ = 0;
    int64_t sentUs_ = -1;
    int64_t traceStart_ = -1;
    int traceKind_ = 0; // 0 speed, 1 reserved, 2 standalone battery, 3 verifying
    void tracePoll(int code, int detail = 0) {
        if (traceStart_ < 0) return;
        telemetry::post({'T',queryNo_,traceStart_,esp_timer_get_time(),0,code,detail,
                         int(stream_.value.gear),traceKind_});
    }
    DriveTiming change_;
    BatteryStream battery_;
    energy86::Log energy_;
    void finishEnergy(energy86::Result outcome) {
        if (energy_.finish(millisNow(),outcome)) road66::postEnergy(energy_.row);
    }
    unsigned energyReplies_ = 0, socReplies_ = 0, rangeReplies_ = 0, single_ = 0;
    int64_t reportAt_ = 0;
    unsigned samples_ = 0, gapMax_ = 0, delayMax_ = 0, delaySum_ = 0, expired_ = 0;
    bool enroll_ = false, scanStarted_ = false, rejected_ = false, keyRefused_ = false, paired_ = false;
    ParkingGuard guard_;
    bool gotData_ = false;
    int64_t now_ = 0, deadline_ = 0, reconnect_ = 0, scanAfter_ = 0;
    bool fastRoadRetry_ = false;
    bool resume71_ = false;
    bool fallback85_ = false;  // per trip, never writes the user's preference
    int retries_ = 0;
    unsigned idleFailures_ = 0;
    int64_t logged72_[9]{};
    void reason72(ParkingGuard::Change change,int64_t now) {
        using C=ParkingGuard::Change;
        if (change==C::None) return;
        const auto type=sleep72::Type(unsigned(change));
        static_assert(unsigned(C::Suspect)==sleep72::Suspect && unsigned(C::Restored)==sleep72::Restored);
        if (change==C::Suspect) gotData_=false;
        // Do not fill the ring with repeated identical notifications.
        auto &last=logged72_[unsigned(type)];
        if (last && now-last < (type==sleep72::Incomplete?30000:2000)) return;
        last=now;
        const auto &g=guard_;
        const bool checking=g.checking || change==C::Confirmed || change==C::Cancelled || change==C::Uncertain;
        const bool asleep=g.sleep==VCSEC_VehicleSleepStatus_E_VEHICLE_SLEEP_STATUS_ASLEEP;
        const bool locked=g.lock==VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_LOCKED ||
             (g.lock==VCSEC_VehicleLockState_E_VEHICLELOCKSTATE_INTERNAL_LOCKED &&
              g.presence==VCSEC_UserPresence_E_VEHICLE_USER_PRESENCE_NOT_PRESENT);
        const uint32_t flags=unsigned(g.protectedDrive || change==C::Confirmed) |
            (unsigned(g.pending || change==C::Confirmed || change==C::Cancelled || change==C::Uncertain)<<1) |
            (unsigned(g.reconnecting)<<2) | (unsigned(g.parked)<<3) |
            (unsigned(g.checking || g.quiet())<<4) | (unsigned(asleep)<<5) | (unsigned(locked)<<6);
        sleep72::note({unsigned(state_.stage),uint32_t(uint8_t(g.last.gear)),uint32_t(g.last.speed),
              road_.active?road_.trip:0u,g.sleep,g.lock,g.presence,flags,
              road66::elapsed(now,g.lastMove),checking?g.checks:0u},uint32_t(now),type);
    }
    void stage(Stage s, int ms = 0) {
        if (state_.stage != s)
            ESP_LOGW("dial-link", "stage=%u", unsigned(s));
        if (s==Stage::Verifying) diag69::trace.mark(15,esp_timer_get_time());
        state_.stage = s;
        deadline_ = ms ? now_ + ms : 0;
    }
    void clearReadings(bool keepEnergy=false) {
        finishEnergy(energy86::Interrupted);
        energy_.liveSince=-1;
        traceStart_ = -1;
        phone_.invalidate();
        phone_.trial().keeper.interrupted();
        stream_ = {};
        predictor_.reset();
        sentUs_ = -1;
        change_ = {};
        takeStats();
        if (keepEnergy) battery_.interrupted();
        else battery_ = {};
        gotData_ = false;
        energyReplies_ = socReplies_ = rangeReplies_ = single_ = 0;
        samples_ = gapMax_ = delayMax_ = delaySum_ = expired_ = 0;
        reportAt_ = 0;
    }
    void close(bool keepEnergy=false) {
        finishEnergy(energy86::Interrupted);
        if (car_ && car_->is_connected())
            car_->set_connected(false);
        car_.reset();
        ble_->close();
        state_.ble = {};
        state_.retrying = false;
        firstFailure_ = {};
        clearReadings(keepEnergy);
        guard_.resetLink();
        idleFailures_ = 0;
        enroll_ = scanStarted_ = rejected_ = keyRefused_ = paired_ = false;
        reconnect_ = 0;
        fastRoadRetry_ = false;
        resume71_ = false;
    }
    void fail(Stage s, bool retryable = false, BleStatus error = {}) {
        const bool roadFailure=retryable && store_->known() && state_.stage==Stage::Live &&
            guard_.driving && stream_.value.gear=='D' && road_.active &&
            (s==Stage::Transport || (s==Stage::NoData && !guard_.checking));
        int delay=roadFailure ? road_.retry(now_,retries_) :
            std::min(60000,3000*(1<<std::min(5,retries_)));
        const bool eligible=roadFailure && s==Stage::Transport && delay==road66::fastRetryMs;
        bool resume=false;
        if (roadFailure) {
            flushFault(true);
            failedUs_=esp_timer_get_time();
            failedTag_=ble_->diagnosticTag();
            if (s==Stage::Transport) {
                uint32_t gap[8]{};
                ble_->describeGap(failedTag_,failedUs_,gap);
                const bool timeout=recovery71::confirmed(gap);
                if (timeout) fallback85_=true;
                resume=eligible && timeout;
                if (resume) delay=recovery71::retryMs;
            }
            pendingFault_=road_.lost(failedUs_,s,error,ble_->pollClock,ble_->lastFragmentUs,delay);
            if (pendingFault_.id) {
                diag69::trace.freeze(failedUs_,pendingFault_.id,pendingFault_.trip,
                    heap_caps_get_free_size(MALLOC_CAP_INTERNAL|MALLOC_CAP_8BIT),
                    uxTaskGetStackHighWaterMark(nullptr));
                diag69::postRecord(diag69::trace.snapshot(0,failedUs_));
            }
        }
        close(retryable && store_->known());
        if (!retryable) fallback85_=false;
        if (s == Stage::NoKey && store_->hasKey() && !store_->mark(false))
            s = Stage::Storage;
        if (retryable && store_->known()) {
            const int ms=delay;
            fastRoadRetry_=eligible;
            resume71_=resume;
            retries_ = std::min(6, retries_ + 1);
            s = Stage::Retry;
            // now_ was sampled before incoming(). Anchor to the actual fault.
            reconnect_ = (fastRoadRetry_ ? (failedUs_+999)/1000 : now_) + ms;
        }
        stage(s);
    }
    void scan(bool enroll, bool second = false, int guardMs = road66::scanGuardMs) {
        flushFault(true);
        // Preserve unexpired energy only on automatic retries for the same binding.
        close(!enroll && store_->known() && (second || state_.stage==Stage::Retry));
        if (!validVIN(store_->vin()) || (!enroll && !store_->hasKey())) {
            stage(Stage::NoKey);
            return;
        }
        enroll_ = enroll;
        state_.retrying = second;
        scanAfter_ = now_ + (second ? 1100 : guardMs);
        stage(Stage::Scanning, 18000);
    }
    void transport(BleStatus error) {
        diag69::trace.error(unsigned(error.step),error.code);
        const bool retry = canRetryHandshake(state_, error.step);
        ESP_LOGW("dial-ble", "stage=%u step=%u status=0x%04X closed=%d retry=%d", unsigned(state_.stage),
                 unsigned(error.step), unsigned(error.code), int(error.disconnected), int(retry));
        if (retry) {
            scan(enroll_, true);
            firstFailure_ = error;
            return;
        }
        fail(Stage::Transport, true, error);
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
    void cancelTrace() {
        if (diag69::trace.pending())
            diag69::postRecord(diag69::trace.snapshot(3,esp_timer_get_time()));
    }
    void act(const Request &r) {
        if (r.op==Op::Interval10 || r.op==Op::Interval75) {
            // Recheck the latest accepted drive, including the 1.5 s expiry.
            road66::choose(road_,state_.stage,store_->known(),stream_.visible(now_),r.op==Op::Interval75);
            return;
        }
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
            if (store_->hasKey() && !busy(state_.stage)) {
                cancelTrace();
                scan(false);
            }
            break;
        case Op::Stop:
            fallback85_=false;
            guard_={};
            cancelTrace();
            close();
            stage(Stage::Stopped);
            break;
        case Op::Forget:
            fallback85_=false;
            guard_={};
            cancelTrace();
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
        guard_.resetLink();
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
        car_->set_message_callback([this](const auto &) { guard_.beginMessage(); });
        car_->set_vehicle_status_callback([this](const VCSEC_VehicleStatus &status) {
            if (state_.stage != Stage::Card) {
                const auto stamp=millisNow();
                reason72(guard_.observe(status,stamp),stamp);
            }
        });
        car_->set_correlated_charge_state_callback([this](const CarServer_ChargeState &a) {
            if (!guard_.allowed())
                return;
            const auto sample = batteryAndRange(a);
            now_ = millisNow();
            const unsigned fields=unsigned(sample.soc!=missing)+2*unsigned(sample.km!=missing);
            tracePoll(2, int(fields));
            if (energy_.started>=0) energy_.fields|=fields;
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
            const auto previousCarTime = stream_.lastCarTime;
            const auto received = millisNow();
            auto incomingDrive = speedAndGear(a);
            if (incomingDrive.gear == 'P' && incomingDrive.speed == 0)
                incomingDrive.exactZero = driveOf(a).exactZero;
            if (!stream_.accept(incomingDrive, stamp, received)) {
                tracePoll(3, incomingDrive.speed == missing && incomingDrive.gear == '-' ? 1 : 2);
                return;
            }
            phone_.accept(incomingDrive.gear,incomingDrive.speed,incomingDrive.exactZero);
            const auto &d=stream_.value;
            const int units=state_.stage==Stage::Live && sentUs_>=0 ? ble_->stableInterval() : 0;
            if (!road_.active && d.gear=='D' && d.speed>=0) predictor_.stats={};
            road_.sample(received,d.gear,d.speed,units);
            if (d.speed>=0 && d.speed<=280) {
                const auto accepted=esp_timer_get_time();
                diag69::trace.accepted(accepted,units);
                if (diag69::trace.pending())
                    diag69::postRecord(diag69::trace.snapshot(1,accepted));
            }
            if (d.gear=='P' && d.exactZero && d.speed==0 && road_.active) {
                fallback85_=false;
                auto row=road_.finish(received,d.gear,d.speed,true,phone_.view('P',0,0,true));
                if (row.id) {
                    const auto &v=predictor_.stats;
                    const uint32_t counts[]={v.gentle,v.slowKept,v.repeatKept,v.repeatBack,
                                             v.slowBack,v.partialBack,v.reversed,v.expired};
                    std::copy_n(counts,8,row.data+12);
                    row.hash=row.digest();
                    road66::post(row);
                }
            }
            reason72(guard_.drive(stream_.value,received),received);
            // No accepted drive update can inherit a timer from another request.
            if (state_.stage != Stage::Live || stream_.sent < 0)
                predictor_.reset();
            // Reuse accepted drive samples. Never poll or wake a car for the clock.
            if (stamp >= 1577836800000LL && (!state_.vehicleUtc || stamp / 1000 >= state_.vehicleUtc + 600))
                state_.vehicleUtc = stamp / 1000;
            now_ = received;
            if (state_.stage == Stage::Live && stream_.sent >= 0) {
                const auto parsedUs = esp_timer_get_time();
                change_ = {stream_.sent, received,0,queryNo_};
                const double kmh = a.which_optional_speed_float ?
                    double(a.optional_speed_float.speed_float)*1.609344 : -1;
                const bool fp = std::isfinite(kmh) && kmh>=0 && kmh<=500;
                const int shown=stream_.value.speed;
                const int raw=fp ? int(kmh*1000+.5) : (shown>=0?shown*1000:-1);
                if (sentUs_>=0 && ble_->lastFragmentUs >= sentUs_) {
                    feedMotion(parsedUs);
                    const int interval=units;
                    const int flags=(interval<<4)+int(fp)+4*int(predictor_.calibrated())+
                                    8*int(predictor_.ready(parsedUs));
                    telemetry::post({'R',queryNo_,sentUs_,ble_->lastFragmentUs,parsedUs,raw,shown,
                                     int(stream_.value.gear),flags});
                    const auto &clock=ble_->pollClock;
                    phone_.observe(clock,queryNo_,sentUs_,ble_->lastFragmentUs,
                                   stream_.value.gear,shown,false,interval);
                    if (clock.matches(queryNo_,sentUs_,ble_->lastFragmentUs)) {
                        telemetry::post({'B',queryNo_,sentUs_,clock.firstRx,clock.lastRx,
                                         clock.rxBytes,clock.rxCount,clock.payload,1});
                        // T/17 is joined with B/1 by query, start and receive times.
                        telemetry::post({'T',queryNo_,sentUs_,clock.firstRx,clock.lastRx,17,
                                         clock.rxMtu,clock.largest,clock.receivedAs|(clock.capabilities<<2)});
                    }
                    // Relative car clock intervals only. This is diagnostic and
                    // deliberately NOT used as a measurement of signal age.
                    if (stamp>0 && previousCarTime>0 && stamp>=previousCarTime &&
                        stamp-previousCarTime<60000)
                        telemetry::post({'T',queryNo_,sentUs_,parsedUs,0,9,int(stamp-previousCarTime),
                                         int(stream_.value.gear),0});
                    predictor_.receive(queryNo_, sentUs_, parsedUs, shown,
                                       int(stream_.value.gear), fp);
                    sentUs_=-1;
                } else {
                    predictor_.reset();
                    tracePoll(4);
                }
                const unsigned delay = unsigned(now_ - stream_.sent);
                delaySum_ += delay;
                delayMax_ = std::max(delayMax_, delay);
                if (previous >= 0)
                    gapMax_ = std::max(gapMax_, unsigned(now_ - previous));
                ++samples_;
            }
            gotData_ = true;
        });
        car_->set_poll_result_callback([this](const std::string &name, const OperationResult &result) {
            if (name == "Drive State Poll" || name == "Charge State Poll") {
                const bool expired = result.error() && result.error()->message().find("timeout") != std::string::npos;
                if (name=="Charge State Poll") {
                    const bool tooLarge=result.error() &&
                        result.error()->message().find("Bluetooth MTU")!=std::string::npos;
                    finishEnergy(result.is_success() ? energy86::Empty : result.is_skipped() ? energy86::Skipped :
                                 expired ? energy86::Timeout : tooLarge ? energy86::TooLarge : energy86::Failed);
                }
                tracePoll(result.is_success() ? 5 : result.is_skipped() ? 8 : expired ? 6 : 7);
            }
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
                diag69::trace.mark(10,esp_timer_get_time());
                stage(Stage::Gatt, 18000);
                break;
            case Event::Ready:
                diag69::trace.newLink();
                diag69::trace.mark(14,esp_timer_get_time());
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
            ESP_LOGW("dial-energy", "single=%u soc_fields=%u range_fields=%u",
                     single_, socReplies_, rangeReplies_);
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
            energyReplies_ = socReplies_ = rangeReplies_ = single_ = 0;
            samples_ = delaySum_ = delayMax_ = gapMax_ = expired_ = 0;
            reportAt_ = now_ + 10000;
        }
        if (state_.stage==Stage::Live && energy_.noSlot(now_)) road66::postEnergy(energy_.row);
        if (ble_->writing() || car_->pending_command_count())
            return;
        // This gate precedes every CarServer path, including the charge-only retry.
        if (guard_.due(now_)) {
            guard_.begin();
            car_->vcsec_poll(passive, [this](OperationResult r) {
                const auto stamp=millisNow();
                reason72(guard_.finish(r.is_success(),stamp),stamp);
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
        ble_->targetInterval(road_.useShort,fallback85_ && road_.active);
        ble_->tuneForDriving(guard_.driving, now_);
        ble_->tryShortInterval(phone_.trial(),now_,state_.stage==Stage::Live && guard_.driving,
                               stream_.fresh(now_),stream_.value.gear);
        // Logging and an occasional controller negotiation can consume time.
        now_ = millisNow();
        using namespace std::chrono;
        const int chargeMs=state_.stage==Stage::Live && !guard_.needFresh ?
            battery_.start(now_,stream_,guard_.driving,ble_->payload()<100) : 0;
        if (chargeMs) {
            ++single_;
            traceKind_=2;
            traceStart_=esp_timer_get_time();
            tracePoll(1);
            energy_.begin(now_,guard_.driving);
            car_->latest_charge_poll(milliseconds(chargeMs));
            car_->loop();
            return;
        }
        if (!stream_.due(now_, false))
            return;
        stream_.begin(now_);
        ++queryNo_;
        sentUs_ = esp_timer_get_time();
        ble_->beginTiming(queryNo_,sentUs_);
        traceStart_ = sentUs_;
        traceKind_ = 3;
        if (state_.stage == Stage::Verifying) {
            car_->drive_state_poll(passive);
            return;
        }
        traceKind_=0;
        telemetry::post({'Q',queryNo_,sentUs_,0,0,-1,stream_.value.speed,int(stream_.value.gear),0});
        predictor_.request(queryNo_,sentUs_,true);
        car_->latest_drive_poll(milliseconds(ble_->payload()<100 ? 1400 : 750),false);
        // The queue and GATT writer were both empty above. Dispatch
        // this fresh read before going back to sleep.
        car_->loop();
    }
    void run() {
        if (reconnect_ && now_ >= reconnect_) {
            int guardMs=road66::scanGuardMs;
            bool resume=false;
            if (fastRoadRetry_) {
                // Recheck the failed generation before scan() clears it.
                // Independent of the 200 ms journal snapshot and its quota.
                uint32_t gap[8]{};
                ble_->describeGap(failedTag_,failedUs_,gap);
                resume=resume71_ && recovery71::confirmed(gap) &&
                       gap[7]>=recovery71::retryMs && gap[7]<5000;
                guardMs=resume ? 0 : road66::retryScanGuard(gap);
            }
            scan(false,false,guardMs);
            // scan() always clears the previous link and any old boost.
            resume71_=resume && state_.stage==Stage::Scanning;
        }
        if (state_.stage == Stage::Scanning && !scanStarted_ && now_ >= scanAfter_ && ble_->synced()) {
            auto ad = get_vin_advertisement_name(store_->vin());
            if (ad.empty()) {
                transport({BleStep::Name});
                return;
            }
            diag69::trace.scan(esp_timer_get_time());
            const bool quick=resume71_ && !enroll_ && !state_.retrying &&
                             now_-scanAfter_<5000 && store_->known();
            if (!ble_->start(ad, state_.retrying && firstFailure_.step == BleStep::Mtu, quick)) {
                transport(ble_->status());
                return;
            }
            scanStarted_ = true;
            deadline_ = now_ + 16500;
        }
        incoming();
        ble_->drivingPower(state_.stage==Stage::Live && guard_.driving);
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
                fallback85_=false;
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
            energy_.liveSince=now_;
            reportAt_ = now_ + 10000;
        }
        if (state_.stage == Stage::Live && now_ - stream_.received > 12000) {
            fail(Stage::NoData, true);
            return;
        }
    }
    void publish() {
        screen70::trip.store(road_.active ? road_.trip : 0);
        telemetry::stage.store(int(state_.stage));
        telemetry::preferred.store(road_.selectedShort ? 6 : 8);
        telemetry::radioTag.store(ble_->diagnosticTag());
        telemetry::link.store(state_.stage==Stage::Live ? ble_->activeHandle() : -1);
        if (state_.stage == Stage::Scanning || state_.stage == Stage::Gatt)
            state_.ble = ble_->status();
        std::memcpy(state_.vin, store_->vin(), 18);
        state_.hasKey = store_->hasKey();
        state_.known = store_->known();
        state_.drive = state_.stage == Stage::Live && !guard_.needFresh ? road66::display(stream_.visible(now_),now_,stream_.received) : Drive{};
        state_.predictedDigit = missing;
        if (state_.stage == Stage::Live && state_.drive.speed >= 0) {
            const int64_t until=esp_timer_get_time();
            feedMotion(until);
            const int digit = predictor_.tick(until);
            if (state_.drive.gear=='D' && predictor_.expiredLead()) {
                // No raw fallback flash in the last 200 ms before staleness.
                state_.drive.speed=missing;
                state_.drive.exactZero=false;
            } else if (state_.drive.gear=='D' && digit >= 0 && digit != state_.drive.speed)
                state_.predictedDigit = digit;
        } else {
            predictor_.reset();
        }
        state_.phone = {};
        if (road_.canChoose(state_.stage, state_.known, state_.drive)) {
            state_.phone.manual = true;
            state_.phone.selectedShort = road_.selectedShort;
            state_.phone.saveError = road_.saveError;
        }
        state_.battery = state_.stage==Stage::Live && !guard_.needFresh ?
                         battery_.visible(now_) : Energy{};
        state_.seconds = deadline_ > now_ ? int((deadline_ - now_ + 999) / 1000) : 0;
        if (!(published_ == state_)) {
            const bool changed =
                published_.dialSpeed() != state_.dialSpeed() || published_.drive.gear != state_.drive.gear ||
                published_.phone != state_.phone || published_.battery != state_.battery;
            Publication latest{state_, change_};
            latest.change.rawDigit = state_.drive.speed;
            latest.change.digit = state_.dialSpeed();
            latest.change.gear = int(state_.drive.gear);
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
        road66::restore(road_);
        uint32_t token=esp_random();
        if (!token) token=1;
        const auto reset=uint32_t(esp_reset_reason());
        energy_.row.boot=token;
        diag69::trace.init(token,reset);
        diag69::initStore(token,reset);
        screen70::init(token,reset);
        sleep72::init(token,reset);
        static RTC_NOINIT_ATTR uint32_t powerCheckpoint[16];
        power77::init(token,reset,powerCheckpoint);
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
            const auto entered=esp_timer_get_time();
            diag69::trace.enter(entered,ble_->inboxDepth(),
                telemetry::motionQueue?uxQueueMessagesWaiting(telemetry::motionQueue):0,
                telemetry::takeMeter(ble_->diagnosticTag()));
            if (diag69::trace.overdue(entered))
                diag69::postRecord(diag69::trace.snapshot(2,entered));
            now_ = millisNow();
            flushFault();
            Request r;
            while (xQueueReceive(actions, &r, 0) == pdTRUE)
                act(r);
            run();
            // Make a completed read visible before preparing the next request.
            publish();
            if (car_)
                schedule();
            unsigned waitMs = car_ ? 4 : 35;
            if (resume71_ && reconnect_>0)
                waitMs=unsigned(std::clamp<int64_t>(reconnect_-millisNow(),1,waitMs));
            if (car_ && state_.stage == Stage::Live && guard_.driving && stream_.next > now_ &&
                !ble_->writing() && !car_->pending_command_count())
                waitMs = unsigned(std::min<int64_t>(waitMs, stream_.next - now_));
            // Drain fresh IMU samples on the regular 4 ms controller loop.
            // This never bypasses the radio scheduler or requests more data.
            if (predictor_.sampling()) waitMs = std::min(waitMs,4u);
            diag69::trace.leave(esp_timer_get_time());
            ble_->wait(waitMs);
        }
    }
};
} // namespace

void startLink(Snapshot &boot, int &light, Preferences &prefs, void (*wakeDisplay)()) {
    telemetry::init();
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
    const bool changed = s.dialSpeed() != latest.view.dialSpeed() || s.drive.gear != latest.view.drive.gear;
    s = latest.view;
    return changed && s.stage == Stage::Live && s.drive.speed != missing ? latest.change : DriveTiming{};
}
void drivePresented(DriveTiming timing, int64_t completed, bool directSpeed) {
    if (timing.sample && timing.drawUs>0)
        telemetry::post({'F',timing.sample,timing.drawUs,esp_timer_get_time(),timing.renderUs,
                         1000*timing.rawDigit,timing.digit,timing.gear,
                         int(directSpeed) | (int(timing.digit != timing.rawDigit)<<1)});
    portENTER_CRITICAL(&statsLock);
    (directSpeed ? stats.direct : stats.normal).add(timing, completed);
    portEXIT_CRITICAL(&statsLock);
}
bool requestLink(const Request &r) {
    return actions && xQueueSend(actions, &r, 0) == pdTRUE;
}
} // namespace dial
