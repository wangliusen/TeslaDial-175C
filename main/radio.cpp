#include "radio.hpp"
#include "gap67.hpp"
#include "recovery71.hpp"
#include "esp_bt.h"
#include "telemetry.hpp"
#include <algorithm>
#include <atomic>
#include <cstring>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "host/ble_hs.h"
#include "host/ble_gatt.h"
#include "host/ble_gap.h"
#include "host/ble_att.h"
#include "host/ble_uuid.h"
#include "os/os_mbuf.h"

namespace dial {
namespace {
portMUX_TYPE gapLock=portMUX_INITIALIZER_UNLOCKED;
Gap67 gapTrace;
constexpr ble_uuid128_t teslaUuid(uint8_t last) {
    return {{BLE_UUID_TYPE_128},
            {0x1e, 0xb9, 0xf8, 0xeb, 0x0c, 0x96, 0x88, 0x9b, 0xf0, 0x43, 0xd1, 0xb2, last, 0x02, 0x00, 0x00}};
}
constexpr auto svc = teslaUuid(0x11), tx = teslaUuid(0x12), rx = teslaUuid(0x13);
enum class Kind {
    Advert,
    ScanEnd,
    Connected,
    Interval,
    Length,
    Closed,
    Mtu,
    Service,
    ServicesEnd,
    Character,
    CharactersEnd,
    Cccd,
    DescriptorsEnd,
    Subscribed,
    Written,
    Fragment,
    Error
};
static_assert(CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU<=BLE_ATT_MTU_MAX);
static_assert(BlePollTiming::maxValue==BLE_ATT_ATTR_MAX_LEN);
struct Msg {
    Kind kind;
    void *tag;
    uint16_t a = 0, b = 0;
    uint8_t prop = 0, which = 0;
    ble_addr_t addr{};
    uint8_t bytes[BlePollTiming::maxValue]{};
    int64_t arrived = -1;
};
QueueHandle_t inbox = nullptr;
std::atomic_bool ready{false}, dropped{false};
std::atomic_int resetReason{0};
std::atomic<TaskHandle_t> owner{nullptr};
uint8_t ownAddress = 0;
void sendEvent(const Msg &m) {
    if (xQueueSend(inbox, &m, 0) != pdTRUE && m.kind != Kind::Advert) {
        ++diag69::inboxDrops;
        dropped = true;
    }
    if (auto listener = owner.load())
        xTaskNotifyGive(listener);
}
// Scan responses carry the name on some cars, but only the preceding
// advertisement says whether the peripheral accepts a connection. Track a
// small, short-lived window in the host callback, never on the UI thread.
int advertisingType(const ble_gap_disc_desc &ad, void *tag) {
    struct Report {
        ble_addr_t addr{};
        int type = -1;
        int64_t at = 0;
    };
    static Report recent[12];
    static void *scan = nullptr;
    static unsigned next = 0;
    if (scan != tag) {
        scan = tag;
        for (auto &r : recent)
            r = {};
    }
    const auto now = esp_timer_get_time();
    for (auto &r : recent) {
        if (r.type < 0 || ble_addr_cmp(&r.addr, &ad.addr))
            continue;
        if (ad.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP)
            return now - r.at < 1000000 ? r.type : -1;
        r = {ad.addr, ad.event_type, now};
        return r.type;
    }
    if (ad.event_type == BLE_HCI_ADV_RPT_EVTYPE_SCAN_RSP)
        return -1;
    recent[next++ % 12] = {ad.addr, ad.event_type, now};
    return ad.event_type;
}
int gap(ble_gap_event *e, void *tag) {
    Msg m{Kind::Error, tag};
    switch (e->type) {
    case BLE_GAP_EVENT_DISC: {
        const auto &ad = e->disc;
        const int type = advertisingType(ad, tag);
        if (type < 0)
            return 0;
        const auto *p = ad.data;
        for (unsigned i = 0; i < ad.length_data && p[i] && i + 1u + p[i] <= ad.length_data; i += 1u + p[i]) {
            if (p[i] == 19 && (p[i + 1] == 8 || p[i + 1] == 9) && p[i + 2] == 'S' && p[i + 19] == 'C') {
                m.kind = Kind::Advert;
                m.prop = type == BLE_HCI_ADV_RPT_EVTYPE_ADV_IND || type == BLE_HCI_ADV_RPT_EVTYPE_DIR_IND;
                m.addr = ad.addr;
                std::memcpy(m.bytes, p + i + 2, 18);
                sendEvent(m);
                break;
            }
        }
        return 0;
    }
    case BLE_GAP_EVENT_DISC_COMPLETE:
        m.kind = Kind::ScanEnd;
        m.a = e->disc_complete.reason;
        break;
    case BLE_GAP_EVENT_CONNECT:
        if (!e->connect.status) {
            m.kind = Kind::Connected;
            m.a = e->connect.conn_handle;
        } else
            m.a = e->connect.status;
        break;
    case BLE_GAP_EVENT_DISCONNECT: {
        const auto stamp=esp_timer_get_time();
        const auto &c=e->disconnect.conn;
        portENTER_CRITICAL(&gapLock);
        gapTrace.capture(reinterpret_cast<uintptr_t>(tag),stamp,e->disconnect.reason,
                         c.conn_itvl,c.conn_latency,c.supervision_timeout);
        portEXIT_CRITICAL(&gapLock);
        m.kind = Kind::Closed;
        m.a = e->disconnect.reason;
        break;
    }
    case BLE_GAP_EVENT_CONN_UPDATE:
        m.kind = Kind::Interval;
        m.a = e->conn_update.status;
        break;
    case BLE_GAP_EVENT_DATA_LEN_CHG:
        m.kind = Kind::Length;
        m.a = e->data_len_chg.max_tx_octets;
        m.b = e->data_len_chg.max_rx_octets;
        break;
    case BLE_GAP_EVENT_NOTIFY_RX: {
        auto &n = e->notify_rx;
        unsigned length = OS_MBUF_PKTLEN(n.om);
        if (length > 0 && length <= sizeof(m.bytes) && !os_mbuf_copydata(n.om, 0, length, m.bytes)) {
            m.kind = Kind::Fragment;
            m.arrived = esp_timer_get_time();
            m.a = n.attr_handle;
            m.b = uint16_t(length);
            m.prop = n.indication ? 2 : 1; // observed, not inferred from CCCD
        } else
            m.a = BLE_HS_EBADDATA;
    } break;
    default:
        return 0;
    }
    sendEvent(m);
    return 0;
}
int mtuCb(uint16_t, const ble_gatt_error *err, uint16_t mtu, void *tag) {
    sendEvent({Kind::Mtu, tag, uint16_t(err->status), mtu});
    return 0;
}
int serviceCb(uint16_t, const ble_gatt_error *err, const ble_gatt_svc *s, void *tag) {
    if (!err->status && s) {
        if (!ble_uuid_cmp(&s->uuid.u, &svc.u))
            sendEvent({Kind::Service, tag, s->start_handle, s->end_handle});
    } else
        sendEvent({err->status == BLE_HS_EDONE ? Kind::ServicesEnd : Kind::Error, tag, uint16_t(err->status)});
    return 0;
}
int charCb(uint16_t, const ble_gatt_error *err, const ble_gatt_chr *c, void *tag) {
    if (!err->status && c) {
        Msg m{Kind::Character, tag, c->val_handle, c->def_handle, c->properties};
        if (!ble_uuid_cmp(&c->uuid.u, &tx.u))
            m.which = 1;
        if (!ble_uuid_cmp(&c->uuid.u, &rx.u))
            m.which = 2;
        sendEvent(m);
    } else
        sendEvent(
            {err->status == BLE_HS_EDONE ? Kind::CharactersEnd : Kind::Error, tag, uint16_t(err->status)});
    return 0;
}
int dscCb(uint16_t, const ble_gatt_error *err, uint16_t, const ble_gatt_dsc *d, void *tag) {
    if (!err->status && d) {
        if (d->uuid.u.type == BLE_UUID_TYPE_16 && d->uuid.u16.value == 0x2902)
            sendEvent({Kind::Cccd, tag, d->handle});
    } else
        sendEvent(
            {err->status == BLE_HS_EDONE ? Kind::DescriptorsEnd : Kind::Error, tag, uint16_t(err->status)});
    return 0;
}
int subCb(uint16_t, const ble_gatt_error *err, ble_gatt_attr *, void *tag) {
    sendEvent({err->status ? Kind::Error : Kind::Subscribed, tag, uint16_t(err->status)});
    return 0;
}
int writeCb(uint16_t, const ble_gatt_error *err, ble_gatt_attr *, void *tag) {
    const int64_t when = esp_timer_get_time();
    Msg event{err->status ? Kind::Error : Kind::Written, tag, uint16_t(err->status)};
    event.arrived = when;
    sendEvent(event);
    return 0;
}
void host(void *) {
    nimble_port_run();
    nimble_port_freertos_deinit();
}
void syncHost() {
    ready = ble_hs_id_infer_auto(0, &ownAddress) == 0;
}
void resetHost(int reason) {
    ready = false;
    resetReason = reason ? reason : BLE_HS_ECONTROLLER;
}
} // namespace

unsigned Radio::inboxDepth() const { return inbox ? uxQueueMessagesWaiting(inbox) : 0; }
bool Radio::init() {
    inbox = xQueueCreate(32, sizeof(Msg));
    if (!inbox || nimble_port_init() != ESP_OK)
        return false;
    ble_hs_cfg.reset_cb = resetHost;
    ble_hs_cfg.sync_cb = syncHost;
    nimble_port_freertos_init(host);
    return true;
}
bool Radio::synced() const {
    return ready.load();
}
void Radio::wait(unsigned ms) {
    // NimBLE callbacks run on the host task. Wake on each fragment/ACK
    // instead of sleeping through the next connection event.
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(ms));
}
bool Radio::start(const std::string &name, bool skipMtu, bool resume) {
    owner = xTaskGetCurrentTaskHandle();
    status_ = {BleStep::Scan};
    skipMtu_ = skipMtu;
    if (!synced() || name.size() != 18 || phase_ != Phase::Idle) {
        status_.code = !synced() ? BLE_HS_ENOTSYNCED : BLE_HS_EINVAL;
        return false;
    }
    portENTER_CRITICAL(&gapLock);
    gapTrace.begin(generation_);
    portEXIT_CRITICAL(&gapLock);
    target_ = name;
    resume_ = resume;
    ble_gap_disc_params p{};
    recovery71::discovery(p,resume_);
    if (int rc = ble_gap_disc(ownAddress, 15000, &p, gap, tag())) {
        status_.code = rc;
        return false;
    }
    phase_ = Phase::Scan;
    return true;
}
void Radio::describeGap(uintptr_t tag,int64_t failed,uint32_t *out) const {
    portENTER_CRITICAL(&gapLock);
    const auto snapshot=gapTrace;
    portEXIT_CRITICAL(&gapLock);
    snapshot.describe(tag,failed,esp_timer_get_time(),out);
}
void Radio::close() {
    powerDriving_=restorePower_=resume_=fallback_=false;
    startInterval_=0;
    lastFragmentUs=-1;
    pollClock = {};
    const auto closingTag=generation_++;
    if (synced()) {
        if (phase_ == Phase::Scan)
            ble_gap_disc_cancel();
        if (phase_ == Phase::Connecting)
            ble_gap_conn_cancel();
        if (connection_ != 0xffff) {
            const auto stamp=esp_timer_get_time();
            const int rc=ble_gap_terminate(connection_, BLE_ERR_REM_USER_CONN_TERM);
            portENTER_CRITICAL(&gapLock);
            gapTrace.closing(closingTag,stamp,rc);
            portEXIT_CRITICAL(&gapLock);
        }
    }
    phase_ = Phase::Idle;
    connection_ = 0xffff;
    low_ = high_ = writeAt_ = readAt_ = readEnd_ = cccd_ = 0;
    subscription_ = rxCaps_ = 0;
    tuning_ = {};
    status_ = {};
    payload_ = 20;
    packet_.clear();
    sent_ = 0;
}
Event Radio::fault(int code, bool disconnected) {
    status_.code = code;
    status_.disconnected = disconnected;
    return disconnected ? Event::Closed : Event::Fault;
}
void Radio::timeout() {
    if (status_.step != BleStep::Unavailable)
        fault(BLE_HS_ETIMEOUT);
}
Event Radio::activate(uint16_t mtu) {
    // A link can disappear while the subscription callback is still queued.
    if (int rc = ble_gap_conn_find(connection_, nullptr))
        return fault(rc, true);
    phase_ = Phase::Active;
    status_ = {BleStep::Link};
    payload_ = BlePollTiming::txLimit(mtu);
    return Event::Ready;
}
// A single local TX step on an authenticated driving connection. Do not
// modify default power, scanning, advertising, initiation or the peer.
void Radio::drivingPower(bool driving) {
    if (phase_!=Phase::Active || powerDriving_==driving) return;
    powerDriving_=driving;
    const bool restore=restorePower_;
    restorePower_=false;
    if ((!driving && !restore) || ble_gap_conn_find(connection_,nullptr)) return;
    constexpr auto type=ESP_BLE_ENHANCED_PWR_TYPE_CONN;
    const auto before=esp_ble_tx_power_get_enhanced(type,connection_);
    if (driving ? before!=ESP_PWR_LVL_P9 : before!=ESP_PWR_LVL_P12) return;
    const auto desired=driving ? ESP_PWR_LVL_P12 : ESP_PWR_LVL_P9;
    const auto result=esp_ble_tx_power_set_enhanced(type,connection_,desired);
    const auto after=esp_ble_tx_power_get_enhanced(type,connection_);
    restorePower_=driving && (result==ESP_OK || after==desired);
    ESP_LOGW("dial-rate","drive=%d tx_index=%d desired=%d result=%d readback=%d",
             int(driving),int(before),int(desired),int(result),int(after));
}
void Radio::tuneForDriving(bool driving, int64_t now) {
    if (phase_ != Phase::Active)
        return;
    const bool wasFast = tuning_.fast;
    auto step = tuning_.take(driving, now, payload_);
    if (step == LinkTuning::None)
        return;
    // ATT MTU and controller data length are independent. Request enough
    // link-layer room for a 247-byte ATT packet plus its L2CAP header.
    if (step == LinkTuning::Extend) {
        int rc = ble_gap_set_data_len(connection_, 251, 2120);
        ESP_LOGW("dial-rate", "data_len_request=%d", rc);
        return;
    }
    // Use the normal profile for verification and parking. Any rejection
    // leaves the existing connection and its negotiated parameters intact.
    ble_gap_conn_desc conn{};
    if (ble_gap_conn_find(connection_, &conn))
        return;
    int result = 0;
    const auto desired=recovery71::timing(driving,allowShort_,fallback_);
    if (desired.needsUpdate(conn.conn_itvl,conn.conn_latency,conn.supervision_timeout,driving,wasFast)) {
        ble_gap_upd_params p{};
        p.itvl_min = desired.low;
        p.itvl_max = desired.high;
        p.latency = 0;
        p.supervision_timeout = std::max<uint16_t>(desired.timeout, conn.supervision_timeout);
        result = ble_gap_update_params(connection_, &p);
    }
    ESP_LOGW("dial-rate", "payload=%u interval_us=%u latency=%u target_us=%u update=%d", unsigned(payload_),
             unsigned(conn.conn_itvl) * 1250, unsigned(conn.conn_latency), unsigned(desired.high) * 1250, result);
}
uint16_t Radio::currentInterval() const {
    ble_gap_conn_desc conn{};
    if (phase_!=Phase::Active || ble_gap_conn_find(connection_,&conn) || conn.conn_latency)
        return 0;
    return conn.conn_itvl;
}
void Radio::tryShortInterval(IntervalTrial &trial,int64_t now,bool live,bool fresh,char gear) {
    if (fallback_ || !allowShort_ || phase_!=Phase::Active || !tuning_.fast || now<tuning_.next || writing() ||
        !trial.keeper.eligible(now,live,fresh,gear,startInterval_)) return;
    ble_gap_conn_desc conn{};
    if (ble_gap_conn_find(connection_,&conn) || conn.conn_latency ||
        !trial.keeper.eligible(now,live,fresh,gear,conn.conn_itvl)) return;
    ble_gap_upd_params p{};
    p.itvl_min=p.itvl_max=IntervalTrial::target;
    p.latency=0;
    p.supervision_timeout=std::max<uint16_t>(recovery71::fallbackTimeout,conn.supervision_timeout);
    const int rc=ble_gap_update_params(connection_,&p);
    trial.keeper.record(now,rc==0);
    tuning_.next=now+1200;
    ESP_LOGW("dial-rate","trial_interval_us=7500 submit=%d",rc);
}
bool Radio::fragment() {
    status_ = {BleStep::Write};
    if (sent_ >= packet_.size()) {
        fault(BLE_HS_EINVAL);
        return false;
    }
    size_t n = std::min<size_t>(payload_, packet_.size() - sent_);
    const auto submittedUs=esp_timer_get_time();
    if (int rc = ble_gattc_write_flat(connection_, writeAt_, packet_.data() + sent_, n, writeCb, tag())) {
        fault(rc);
        return false;
    }
    pollClock.submit(submittedUs,int(n),int(payload_),sent_==0);
    diag69::trace.submitted(submittedUs);
    sent_ += n;
    txStarted_ = esp_timer_get_time();
    return true;
}
bool Radio::write(const std::vector<uint8_t> &data) {
    if (phase_ != Phase::Active || !packet_.empty() || data.empty())
        return false;
    packet_ = data;
    sent_ = 0;
    if (fragment())
        return true;
    packet_.clear();
    return false;
}
Event Radio::poll(std::vector<uint8_t> &data) {
    if (!inbox)
        return Event::None;
    if (int reason = resetReason.exchange(0)) {
        status_ = {BleStep::Host};
        return fault(reason);
    }
    if (dropped.exchange(false)) {
        status_ = {BleStep::Inbox};
        return fault(BLE_HS_ENOMEM_EVT);
    }
    if (status_.step == BleStep::Write && status_.code)
        return Event::Fault;
    Msg m{};
    while (xQueueReceive(inbox, &m, 0) == pdTRUE) {
        if (tag() != m.tag || phase_ == Phase::Idle) {
            if (m.kind == Kind::Connected && m.a != connection_ && synced())
                ble_gap_terminate(m.a, BLE_ERR_REM_USER_CONN_TERM);
            continue;
        }
        int rc = 0;
        switch (m.kind) {
        case Kind::Advert: {
            if (phase_ != Phase::Scan || std::memcmp(m.bytes, target_.data(), 18))
                continue;
            if (!m.prop) {
                status_ = {BleStep::Unavailable};
                continue;
            }
            status_ = {BleStep::Scan};
            rc = ble_gap_disc_cancel();
            if (rc && rc != BLE_HS_EALREADY)
                return fault(rc);
            status_ = {BleStep::Connect};
            phase_ = Phase::Connecting;
            ble_gap_conn_params params{};
            if (resume_) {
                recovery71::handshake(params);
                params.min_ce_len=BLE_GAP_INITIAL_CONN_MIN_CE_LEN;
                params.max_ce_len=BLE_GAP_INITIAL_CONN_MAX_CE_LEN;
            }
            // The existing handshake retry uses standard parameters again.
            if ((rc = ble_gap_connect(ownAddress, &m.addr, 9000, resume_ ? &params : nullptr, gap, tag())))
                return fault(rc);
            return Event::Found;
        }
        case Kind::ScanEnd:
            if (phase_ == Phase::Scan) {
                if (m.a || status_.step == BleStep::Unavailable)
                    return fault(m.a);
                return Event::NotFound;
            }
            break;
        case Kind::Connected:
            diag69::trace.mark(11,esp_timer_get_time());
            connection_ = m.a;
            phase_ = Phase::Discover;
            status_ = {BleStep::Service};
            // Use the discovery path that yields the complete handle range.
            // serviceCb accepts only the exact Tesla service UUID.
            rc = ble_gattc_disc_all_svcs(connection_, serviceCb, tag());
            break;
        case Kind::Interval: {
            if (!m.a) startInterval_=0; // a parameter change during a request has no single interval
            ble_gap_conn_desc conn{};
            if (!ble_gap_conn_find(connection_, &conn))
                ESP_LOGW("dial-rate", "interval_us=%u latency=%u result=%u timeout_ms=%u", unsigned(conn.conn_itvl) * 1250,
                         unsigned(conn.conn_latency), unsigned(m.a), unsigned(conn.supervision_timeout)*10);
            break;
        }
        case Kind::Length:
            ESP_LOGW("dial-rate", "tx_octets=%u rx_octets=%u", unsigned(m.a), unsigned(m.b));
            break;
        case Kind::Service:
            low_ = m.a;
            high_ = m.b;
            break;
        case Kind::ServicesEnd:
            if (!low_ || high_ < low_)
                return fault(BLE_HS_ENOENT);
            status_ = {BleStep::Characteristics};
            diag69::trace.mark(12,esp_timer_get_time());
            rc = ble_gattc_disc_all_chrs(connection_, low_, high_, charCb, tag());
            break;
        case Kind::Character:
            if (readAt_ && m.b > readAt_)
                readEnd_ = std::min<int>(readEnd_, m.b - 1);
            if (m.which == 1 && (m.prop & BLE_GATT_CHR_F_WRITE))
                writeAt_ = m.a;
            if (m.which == 2) {
                readAt_ = m.a;
                rxCaps_=((m.prop & BLE_GATT_CHR_F_NOTIFY)?1:0) |
                        ((m.prop & BLE_GATT_CHR_F_INDICATE)?2:0);
                readEnd_ = high_;
                subscription_ = (m.prop & BLE_GATT_CHR_F_INDICATE) ? 2
                                : (m.prop & BLE_GATT_CHR_F_NOTIFY) ? 1
                                                                   : 0;
            }
            break;
        case Kind::CharactersEnd:
            if (!writeAt_ || !readAt_ || !subscription_ || readEnd_ <= readAt_)
                return fault(BLE_HS_ENOENT);
            status_ = {BleStep::Descriptor};
            rc = ble_gattc_disc_all_dscs(connection_, readAt_, readEnd_, dscCb, tag());
            break;
        case Kind::Cccd:
            cccd_ = m.a;
            break;
        case Kind::DescriptorsEnd: {
            if (!cccd_)
                return fault(BLE_HS_ENOENT);
            status_ = {BleStep::Subscribe};
            const uint8_t value[] = {subscription_, 0};
            rc = ble_gattc_write_flat(connection_, cccd_, value, 2, subCb, tag());
        } break;
        case Kind::Subscribed:
            diag69::trace.mark(13,esp_timer_get_time());
            // Subscribe first. A larger MTU is optional, never a prerequisite
            // for connecting. A discovery retry alone is no reason to
            // permanently limit encrypted requests to 20-byte writes.
            if (skipMtu_)
                return activate(ble_att_mtu(connection_));
            status_ = {BleStep::Mtu};
            rc = ble_gattc_exchange_mtu(connection_, mtuCb, tag());
            if (!rc)
                break;
            if (rc == BLE_HS_ENOTCONN || rc == BLE_HS_ETIMEOUT)
                return fault(rc);
            return activate(ble_att_mtu(connection_));
        case Kind::Mtu:
            if (m.a == BLE_HS_ENOTCONN || m.a == BLE_HS_ETIMEOUT)
                return fault(m.a);
            return activate(m.a ? ble_att_mtu(connection_) : m.b);
        case Kind::Written:
            diag69::trace.acked(esp_timer_get_time());
            if (sent_ < packet_.size()) {
                if (!fragment())
                    return Event::Fault;
            } else {
                if (pollClock.ack(m.arrived))
                    telemetry::post({'B',pollClock.seq,pollClock.request,pollClock.firstWrite,
                                     pollClock.lastAck,pollClock.txBytes,pollClock.txCount,pollClock.payload,0});
                packet_.clear();
                status_ = {BleStep::Link};
            }
            break;
        case Kind::Fragment:
            if (m.a == readAt_ && phase_ == Phase::Active) {
                const unsigned negotiated=ble_att_mtu(connection_);
                if (!negotiated) return fault(BLE_HS_ENOTCONN);
                if (!BlePollTiming::validRx(negotiated,m.b)) return fault(BLE_HS_EBADDATA);
                lastFragmentUs = m.arrived;
                diag69::trace.received(esp_timer_get_time());
                pollClock.notify(m.arrived,m.bytes,m.b,negotiated,m.prop,rxCaps_);
                data.assign(m.bytes, m.bytes + m.b);
                return Event::Data;
            }
            break;
        case Kind::Closed:
            connection_ = 0xffff;
            return fault(m.a, true);
        case Kind::Error:
            return fault(m.a);
        }
        if (rc)
            return fault(rc);
    }
    // Consume pending acknowledgements / close events first. A local
    // watchdog must not preempt the 2.5 s supervision event on recovery.
    const int64_t maxWriteUs=(powerDriving_ || fallback_ || resume_) ? 3100000 : 2500000;
    if (writing() && esp_timer_get_time()-txStarted_>maxWriteUs)
        return fault(BLE_HS_ETIMEOUT);
    return Event::None;
}
} // namespace dial
