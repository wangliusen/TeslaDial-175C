#include "ui.hpp"
#include "vin_protocol.hpp"
#ifdef TEST_LVGL_QR
#include "phone_qr.hpp"
#endif
#include <cassert>
#include <fstream>
#include <iostream>
#include <vector>

using namespace dial;
static void protocol() {
    using namespace portal;
    constexpr char token[] = "0123456789abcdef0123456789abcdef";
    std::string prefix = std::string("token=") + token + "&vin=";
    char vin[18]{};
    assert(parseForm(prefix + "lrw+yGc-Ek0%20PCM%31%32%33%34%35", token, vin));
    assert(std::string(vin) == "LRWYGCEK0PCM12345");
    for (auto invalid : {"", "LRWYGCEK0PC1234567", "LRWYGCEK0PC12345I", "LRWYGCEK0PC12345O",
                         "LRWYGCEK0PC12345Q", "LRWYGCEK0PC123456%00", "LRWYGCEK0PC123456&vin=",
                         "LRWYGCEK0PC12345%", "LRWYGCEK0PC12345%9", "LRWYGCEK0PC12345%zz"})
        assert(!parseForm(prefix + invalid, token, vin));
    assert(!parseForm(prefix + "LRWYGCEK0PC123456", "0123456789abcdef0123456789abcdee", vin));
    assert(!parseForm("vin=LRWYGCEK0PC123456", token, vin));
    assert(std::string(vin) == "LRWYGCEK0PCM12345");
    // Simulate an IN query with an OPT trailer, compressed/malformed input and a short buffer.
    std::array<uint8_t, 64> q{17, 34, 1, 0, 0, 1, 0, 0,  0, 0, 0, 1, 3, 'f', 'o', 'o',
                              0,  0,  1, 0, 1, 0, 0, 41, 4, 0, 0, 0, 0, 0,   0,   0};
    auto packet = q;
    assert(answerDns(packet.data(), 32, packet.size()) == 37);
    assert(packet[0] == 17 && packet[1] == 34 && packet[2] == 129 && packet[7] == 1 && packet[11] == 0);
    assert(packet[33] == 192 && packet[34] == 168 && packet[35] == 4 && packet[36] == 1);
    assert(!answerDns(packet.data(), 37, packet.size()));
    for (size_t n = 0; n < 21; ++n) {
        packet = q;
        assert(!answerDns(packet.data(), n, packet.size()));
    }
    packet = q;
    assert(!answerDns(packet.data(), 21, 36));
    packet = q;
    packet[12] = 0xc0;
    assert(!answerDns(packet.data(), 32, packet.size()));
    packet = q;
    packet[18] = 28;
    assert(answerDns(packet.data(), 32, packet.size()) == 21 && !packet[7]);
}
int main(int argc, char **argv) {
    protocol();
    PhoneCode qr{};
#ifdef TEST_LVGL_QR
    assert(portal::encodeWifi("TeslaDial-AB12CD", "H3G64VNSAA85TE2W", qr));
    assert(qr.dark(0, 0) && !qr.dark(1, 1) && qr.dark(2, 2));
#else
    qr.set(0);
#endif
    Ui ui;
    Snapshot s;
    ui.enablePhone();
    int64_t t = 0;
    ui.begin(s, 75, t);
    std::vector<uint16_t> frame(diameter * diameter);
    auto draw = [&](const char *name = nullptr) {
        ui.update(s, t);
        ui.render(frame.data(), diameter);
        if (argc > 1 && name) {
            std::ofstream out(std::string(argv[1]) + "/" + name + ".ppm", std::ios::binary);
            out << "P6\n466 466\n255\n";
            for (auto c : frame) {
                out.put(char((c >> 11) * 255 / 31));
                out.put(char(((c >> 5) & 63) * 255 / 63));
                out.put(char((c & 31) * 255 / 31));
            }
            assert(out.good());
        }
    };
    auto tap = [&](int x, int y) {
        auto r = ui.touch(x, y, t += 120);
        draw();
        return r;
    };
    auto enter = [&]() {
        draw();
        assert(tap(233, 321).op == Op::None && ui.screen() == Screen::Phone);
        assert(ui.wantsPhone() && !ui.wantsImu() && ui.phoneStage() == PhoneStage::Start);
        ui.phoneReady(qr);
        draw("phone-qr");
    };
    const char *vin = "LRWYGCEK0PC123456";
    ui.offerVin(vin);
    assert(ui.vin().empty());
    enter();
    t += 120000;
    draw("phone-expired");
    assert(!ui.wantsPhone() && ui.phoneStage() == PhoneStage::Expired);
    ui.offerVin(vin);
    assert(ui.vin().empty());
    tap(233, 265);
    assert(ui.wantsPhone());
    ui.phoneFailed();
    draw("phone-failed");
    assert(!ui.wantsPhone());
    tap(294, 394);
    assert(ui.screen() == Screen::Vin && ui.wantsImu());
    tap(136, 387);
    enter();
    ui.phoneConnected(true);
    draw("phone-connected");
    ui.phoneConnected(false);
    assert(ui.phoneStage() == PhoneStage::Scan);
    tap(166, 394);
    assert(ui.screen() == Screen::Welcome && !ui.wantsPhone());
    ui.offerVin(vin);
    assert(ui.vin().empty());
    enter();
    ui.offerVin("LRWYGCEK0PC12345I");
    assert(ui.vin().empty());
    ui.offerVin(vin);
    ui.offerVin("LRWYGCEK0PC654321");
    // A stale tap before the confirmation page first renders cannot enroll.
    assert(ui.touch(233, 321, t).op == Op::None);
    assert(ui.screen() == Screen::Confirm && !ui.wantsPhone() && ui.vin() == vin);
    draw("phone-check");
    tap(233, 392);
    assert(ui.wantsPhone() && ui.vin().empty());
    ui.phoneReady(qr);
    t += 119500;
    ui.phoneReceived();
    t += 850;
    draw("phone-received");
    assert(ui.wantsPhone() && ui.phoneStage() == PhoneStage::Received);
    ui.offerVin("LRWYGCEK0PCM12345");
    draw();
    auto pair = tap(233, 321);
    assert(pair.op == Op::Pair && std::string(pair.vin) == "LRWYGCEK0PCM12345");
    std::strcpy(s.vin, pair.vin);
    s.stage = Stage::Gatt;
    s.ble = {BleStep::Service};
    draw();
    assert(canRetryHandshake(s, s.ble.step));
    s.retrying = true;
    assert(!canRetryHandshake(s, s.ble.step));
    draw("ble-retry");
    s.retrying = false;
    s.stage = Stage::Transport;
    s.ble = {BleStep::Connect, 0x023e};
    draw("ble-connect");
    assert(ui.screen() == Screen::Trouble && !ui.wantsPhone());
    assert(tap(233, 299).op == Op::None && ui.screen() == Screen::Confirm && ui.vin() == pair.vin);
    assert(!ui.wantsPhone());
    auto again = tap(233, 321);
    assert(again.op == Op::Pair && ui.vin() == again.vin);
    s.stage = Stage::Scanning;
    s.ble = {BleStep::Unavailable};
    draw();
    assert(!canRetryHandshake(s, s.ble.step));
    s.stage = Stage::Transport;
    draw("ble-busy");
    assert(tap(233, 299).op == Op::None && ui.screen() == Screen::Confirm);
    assert(tap(233, 392).op == Op::None && ui.wantsPhone());
    s.stage = Stage::Card;
    s.hasKey = true;
    assert(!canRetryHandshake(s, BleStep::Subscribe));
    draw();
    s.stage = Stage::Transport;
    s.ble = {BleStep::Link, 0x0208, true};
    draw("ble-link");
    assert(tap(233, 299).op == Op::Retry && !ui.wantsPhone());
    s = {};
    ui.begin(s, 75, t);
    enter();
    s.hasKey = s.known = true;
    s.stage = Stage::Live;
    s.drive.gear = 'D';
    std::strcpy(s.vin, vin);
    draw();
    ui.offerVin("LRWYGCEK0PC654321");
    assert(ui.screen() == Screen::Home && !ui.wantsPhone() && ui.vin() == vin);
    std::cout << "PASS VIN form, DNS, cancel, fallback, timeout, retry, enrollment gate and state change\n";
}
