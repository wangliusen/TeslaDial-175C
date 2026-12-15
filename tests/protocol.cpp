// Offline, in-memory transport. No connections to a real vehicle.
#include "vehicle.h"
#include "vin_utils.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "psa/crypto.h"
#include <cassert>
#include <iostream>
using namespace TeslaBLE;
using Bytes = std::vector<uint8_t>;
class Capture final : public BleAdapter {
  public:
    Bytes last;
    int writes = 0;
    bool write(const Bytes &d) override {
        ++writes;
        last = d;
        return true;
    }
};
class Ram final : public StorageAdapter {
  public:
    Bytes key;
    bool writable = true;
    bool save(const std::string &name, const Bytes &b) override {
        if (!writable || name != "private_key")
            return false;
        key = b;
        return true;
    }
    bool load(const std::string &name, Bytes &b) override {
        if (name != "private_key" || key.empty())
            return false;
        b = key;
        return true;
    }
    bool remove(const std::string &) override { return true; }
};
static Bytes pack(const pb_msgdesc_t *msg, const void *data) {
    Bytes buf(4096);
    auto out = pb_ostream_from_buffer(buf.data(), buf.size());
    assert(pb_encode(&out, msg, data));
    buf.resize(out.bytes_written);
    return buf;
}
static Bytes inspect(const Bytes &raw) {
    assert(raw.size() > 2 && size_t(raw[0] * 256 + raw[1]) == raw.size() - 2);
    auto in = pb_istream_from_buffer(raw.data() + 2, raw.size() - 2);
    VCSEC_ToVCSECMessage m{};
    assert(pb_decode(&in, VCSEC_ToVCSECMessage_fields, &m));
    assert(m.has_signedMessage &&
           m.signedMessage.signatureType == VCSEC_SignatureType_SIGNATURE_TYPE_PRESENT_KEY);
    auto &body = m.signedMessage.protobufMessageAsBytes;
    auto sub = pb_istream_from_buffer(body.bytes, body.size);
    VCSEC_UnsignedMessage u{};
    assert(pb_decode(&sub, VCSEC_UnsignedMessage_fields, &u));
    assert(u.which_sub_message == VCSEC_UnsignedMessage_WhitelistOperation_tag);
    auto &op = u.sub_message.WhitelistOperation;
    assert(op.which_sub_message == VCSEC_WhitelistOperation_addKeyToWhitelistAndAddPermissions_tag);
    auto &p = op.sub_message.addKeyToWhitelistAndAddPermissions;
    assert(p.keyRole == Keys_Role_ROLE_VEHICLE_MONITOR && p.keyRole == 5);
    assert(p.has_key && p.key.PublicKeyRaw.size == 65 && p.key.PublicKeyRaw.bytes[0] == 4);
    return Bytes(p.key.PublicKeyRaw.bytes, p.key.PublicKeyRaw.bytes + 65);
}
static void rejectPlaintext(Vehicle &car) {
    bool displayed = false;
    car.set_drive_state_callback([&](auto &) { displayed = true; });
    car.set_correlated_charge_state_callback([&](auto &) { displayed = true; });
    CarServer_Response message{};
    message.which_response_msg = CarServer_Response_vehicleData_tag;
    auto &data = message.response_msg.vehicleData;
    data.has_charge_state = true;
    data.charge_state.which_optional_battery_level = CarServer_ChargeState_battery_level_tag;
    data.charge_state.optional_battery_level.battery_level = 72;
    data.has_drive_state = true;
    data.drive_state.which_optional_speed = CarServer_DriveState_speed_tag;
    data.drive_state.optional_speed.speed = 40;
    Bytes encoded = pack(CarServer_Response_fields, &message);
    UniversalMessage_RoutableMessage envelope{};
    envelope.has_from_destination = true;
    envelope.from_destination.which_sub_destination = UniversalMessage_Destination_domain_tag;
    envelope.from_destination.sub_destination.domain = UniversalMessage_Domain_DOMAIN_INFOTAINMENT;
    envelope.which_payload = UniversalMessage_RoutableMessage_protobuf_message_as_bytes_tag;
    auto &payload = envelope.payload.protobuf_message_as_bytes;
    std::copy(encoded.begin(), encoded.end(), payload.bytes);
    payload.size = encoded.size();
    auto frame = pack(UniversalMessage_RoutableMessage_fields, &envelope);
    frame.insert(frame.begin(), {uint8_t(frame.size() >> 8), uint8_t(frame.size())});
    unsigned raw = 0, decoded = 0;
    car.set_raw_message_callback([&](const Bytes &received) {
        assert(received == frame);
        ++raw;
    });
    car.set_message_callback([&](const auto &) { ++decoded; });
    car.on_rx_data(Bytes(frame.begin(), frame.begin() + 3));
    car.loop(false);
    assert(!raw && !decoded);
    car.on_rx_data(Bytes(frame.begin() + 3, frame.end()));
    car.loop(false);
    assert(raw == 1 && decoded == 1 && !displayed);
    car.set_raw_message_callback(nullptr);
    auto two = frame;
    two.insert(two.end(), frame.begin(), frame.end());
    car.on_rx_data(two);
    car.loop(false);
    assert(raw == 1 && decoded == 3 && !displayed);
    car.set_message_callback(nullptr);
    car.set_drive_state_callback(nullptr);
    car.set_correlated_charge_state_callback(nullptr);
}
// Force the reply wait state without a radio or a real vehicle. An expired
// live sample must clear its own command, not retry it or cancel another.
static void driveWindow() {
    using namespace std::chrono;
    auto wire = std::make_shared<Capture>();
    Vehicle v(wire, std::make_shared<Ram>());
    v.set_vin("5YJS0000000000000");
    v.set_connected(true);
    int timeouts = 0;
    v.set_poll_result_callback([&](const auto &name, const OperationResult &r) {
        assert(name == "Drive State Poll" && r.is_failure());
        ++timeouts;
    });
    const auto speed = Client::drive_query(false);
    const auto combined = Client::drive_query(true);
    assert(pack(CarServer_GetVehicleData_fields, &speed) == Bytes({0x22, 0}));
    assert(pack(CarServer_GetVehicleData_fields, &combined) == Bytes({0x12, 0, 0x22, 0}));
    std::cout << "PASS  combined DriveState and ChargeState selectors, no other fields" << std::endl;
    v.latest_drive_poll(milliseconds(750), true);
    auto &q = v.get_command_queue_for_testing();
    assert(q.size() == 1);
    auto cmd = q.front();
    v.loop(false);
    assert(cmd->state == CommandState::IDLE && wire->writes == 0);
    assert(cmd->domain == UniversalMessage_Domain_DOMAIN_INFOTAINMENT &&
           cmd->wake_policy == WakePolicy::NO_WAKE_SKIP && cmd->drive_window == milliseconds(750));
    cmd->state = CommandState::WAITING_FOR_RESPONSE;
    cmd->last_tx_at = steady_clock::now() - seconds(2);
    v.loop(false);
    assert(cmd->drive_wait_since == steady_clock::time_point{} && q.size() == 1);
    v.loop(); // Long fragmented TX does not exhaust the reply budget.
    assert(q.size() == 1 && !cmd->retry_count && !timeouts);
    v.rx_buffer_for_testing() = {0x00, 0x65, 0x0c};
    cmd->drive_wait_since -= milliseconds(751);
    v.loop(false);
    assert(q.size() == 1 && !timeouts && wire->writes == 0);
    v.loop();
    assert(q.empty() && timeouts == 1 && wire->writes == 0 && v.rx_buffer_for_testing().empty());
    v.set_poll_result_callback([&](const auto &name, const OperationResult &r) {
        assert(name == "Charge State Poll" && r.is_failure());
        ++timeouts;
    });
    v.latest_charge_poll(milliseconds(550));
    assert(q.size() == 1);
    auto charge = q.front();
    assert(charge->domain == UniversalMessage_Domain_DOMAIN_INFOTAINMENT &&
           charge->wake_policy == WakePolicy::NO_WAKE_SKIP && charge->drive_window == milliseconds(550));
    charge->state = CommandState::WAITING_FOR_RESPONSE;
    charge->drive_wait_since = steady_clock::now() - milliseconds(551);
    v.loop();
    assert(q.empty() && timeouts == 2 && !charge->retry_count && wire->writes == 0);
    std::cout << "PASS charge-only recovery, no wake, timeout without retransmission\n";
    v.set_poll_result_callback(nullptr);
    v.drive_state_poll(WakePolicy::NO_WAKE_SKIP);
    v.vcsec_poll(WakePolicy::NO_WAKE_SKIP);
    assert(q.front()->drive_window.count() == 0 && q.back()->drive_window.count() == 0);
    v.set_connected(false);
    std::cout << "PASS  passive DriveState expiry without retransmission, setup timing unchanged\n";
}
int main() {
    assert(psa_crypto_init() == PSA_SUCCESS);
    driveWindow();
    // 2024-01-01T00:00Z. DriveState field 4, ChargeState field 44.
    const uint8_t driveBytes[] = {0x22, 6, 8, 0x80, 0x81, 0xc8, 0xac, 6, 0xb0, 6, 55};
    const uint8_t chargeBytes[] = {0xe2, 2, 6, 8, 0x80, 0x81, 0xc8, 0xac, 6};
    auto driveStream = pb_istream_from_buffer(driveBytes, sizeof(driveBytes));
    auto chargeStream = pb_istream_from_buffer(chargeBytes, sizeof(chargeBytes));
    CarServer_DriveState drive{};
    CarServer_ChargeState charge{};
    assert(pb_decode(&driveStream, CarServer_DriveState_fields, &drive));
    assert(pb_decode(&chargeStream, CarServer_ChargeState_fields, &charge));
    assert(drive.has_timestamp && drive.timestamp.seconds == 1704067200 && drive.optional_speed.speed == 55);
    assert(charge.has_timestamp && charge.timestamp.seconds == 1704067200);
    std::cout << "PASS  drive and charge timestamp wire samples" << std::endl;
    const char *vin = "5YJS0000000000000";
    assert(get_vin_advertisement_name(vin) == "S1a87a5a75f3df858C");
    auto mem = std::make_shared<Ram>();
    auto ble = std::make_shared<Capture>();
    Bytes first;
    for (int i = 0; i < 2; ++i) {
        Vehicle car(ble, mem);
        car.set_vin(vin);
        assert(car.has_private_key() == (i != 0));
        car.set_connected(true);
        rejectPlaintext(car);
        car.pair(Keys_Role_ROLE_VEHICLE_MONITOR);
        for (int n = 0; n < 10; n++)
            car.loop();
        assert(ble->writes == i + 1 && mem->key.size() > 0 && mem->key.size() <= 512);
        auto pub = inspect(ble->last);
        if (!i)
            first = pub;
        else
            assert(pub == first);
        car.set_connected(false);
    }
    mem->writable = false;
    Vehicle car(ble, mem);
    car.set_vin(vin);
    car.set_connected(true);
    bool failed = false;
    car.pair(Keys_Role_ROLE_VEHICLE_MONITOR, [&](OperationResult r) { failed = !r.is_success(); });
    for (int n = 0; n < 10; n++)
        car.loop();
    assert(failed && ble->writes == 2);
    std::cout
        << "PASS  Tesla example VIN, framed NFC pairing, monitor role 5, 65-byte P-256 public key, reload, fail-closed key save, untrusted response dropped\n";
}
