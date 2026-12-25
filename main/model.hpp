#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include "phone_lab.hpp"

namespace dial {
constexpr int diameter = 466;
constexpr int missing = -9999;
constexpr char keys[][13] = {"1234567890", "ABCDEFGHJKLM", "NPRSTUVWXYZ"};
inline bool validVIN(const char *s) {
    if (!s || std::strlen(s) != 17)
        return false;
    for (int i = 0; i < 17; ++i)
        if (!(std::strchr(keys[0], s[i]) || std::strchr(keys[1], s[i]) || std::strchr(keys[2], s[i])))
            return false;
    return true;
}

enum class Stage : uint8_t {
    Empty,
    Scanning,
    Gatt,
    Card,
    Verifying,
    Live,
    Sleeping,
    Retry,
    NotFound,
    Transport,
    NoKey,
    Denied,
    NoData,
    Storage,
    Radio,
    Stopped,
    Standby
};
// Never expose an address, advertisement or key on the diagnostic screen.
enum class BleStep : uint8_t {
    None,
    Name,
    Scan,
    Unavailable,
    Connect,
    Service,
    Characteristics,
    Descriptor,
    Subscribe,
    Mtu,
    Link,
    Write,
    Session,
    Inbox,
    Host
};
struct BleStatus {
    BleStep step = BleStep::None;
    uint16_t code = 0; // Raw NimBLE status (including the HCI/ATT namespace).
    bool disconnected = false;
    bool operator==(const BleStatus &) const = default;
};
struct Drive {
    int speed = missing, power = missing, odometer = missing;
    char gear = '-';
    int tripKm = missing, minutes = missing, arrival = missing;
    bool exactZero = false;
    bool operator==(const Drive &) const = default;
};
struct Energy {
    int soc = missing, km = missing, kw = missing, minutes = missing, limit = missing;
    bool charging = false;
    bool operator==(const Energy &) const = default;
};
struct Doors {
    // Driver front, passenger front, driver rear, passenger rear, frunk, trunk.
    uint8_t known = 0, open = 0;
    bool operator==(const Doors &) const = default;
};
struct Cabin {
    int inside = missing, outside = missing; // deci-degrees Celsius
    int heater = missing;                    // 0 off, 1 on, 2 no power
    bool preparing = false;
    bool operator==(const Cabin &) const = default;
};
struct TireFlags {
    uint8_t soft = 0, hard = 0;
    uint8_t mask() const { return soft | hard; }
    bool operator==(const TireFlags &) const = default;
};
enum class Footer : uint8_t { Energy, Pressure, Climate, Spectrum };
struct Preferences {
    uint8_t limit = 0, heat = 45;
    Footer footer = Footer::Energy;
    uint8_t clock = 1;
    bool valid() const {
        return (!limit || (limit >= 10 && limit <= 200 && limit % 5 == 0)) &&
               (!heat || (heat >= 35 && heat <= 55 && heat % 5 == 0)) && footer <= Footer::Climate &&
               clock <= 1;
    }
    bool operator==(const Preferences &) const = default;
};
struct Spectrum {
    std::array<uint8_t, 18> levels{};
    bool ready = false, error = false;
    bool operator==(const Spectrum &) const = default;
};
struct Snapshot {
    Stage stage = Stage::Empty;
    char vin[18] = {};
    bool hasKey = false, known = false;
    int seconds = 0;
    Drive drive;
    Energy battery;
    std::array<int, 4> tires = {missing, missing, missing, missing};
    TireFlags flags;
    Cabin cabin;
    Doors doors;
    int localMinute = missing;
    int64_t vehicleUtc = 0;
    bool slowing = false;
    BleStatus ble;
    bool retrying = false;
    PhoneView phone{};
    int predictedDigit = missing;
    int dialSpeed() const {
        return stage == Stage::Live && drive.gear == 'D' && drive.speed > 5 && drive.speed <= 65 &&
               predictedDigit >= 5 && predictedDigit <= 66 &&
               predictedDigit >= drive.speed - 2 && predictedDigit <= drive.speed + 2
            ? predictedDigit : drive.speed;
    }
    bool operator==(const Snapshot &) const = default;
};
struct Readings {
    Drive drive;
    Energy battery;
    std::array<int, 4> tires = {missing, missing, missing, missing};
    TireFlags flags;
    Cabin cabin;
    Doors doors;
    int64_t driven = -1, charged = -1, pressures = -1, climate = -1, closed = -1;
    int64_t syncedAt = -1, unixTime = 0, slowUntil = -1;
    void sync(int64_t utcSeconds, int64_t now) {
        if (utcSeconds < 1577836800 || utcSeconds >= 4102444800LL)
            return;
        if (syncedAt >= 0 && utcSeconds <= unixTime)
            return;
        syncedAt = now;
        unixTime = utcSeconds;
    }
    void acceptDrive(const Drive &next, int64_t now) {
        int64_t dt = now - driven;
        // This compares two speed samples, never asserts a brake or a HOLD state.
        if (next.gear != 'D' || next.speed <= 0 || drive.speed == missing || drive.gear != 'D' || dt > 1100 ||
            next.speed > drive.speed)
            slowUntil = -1;
        else if (driven >= 0 && dt >= 160 && drive.speed - next.speed >= 3 &&
                 (drive.speed - next.speed) * 1000 >= 9 * dt)
            slowUntil = now + 850;
        drive = next;
        driven = now;
    }
    void copyTo(Snapshot &s, int64_t now) const {
        const auto fresh = [&](int64_t stamp, int ms) {
            return s.stage == Stage::Live && stamp >= 0 && now >= stamp && now - stamp < ms;
        };
        s.drive = fresh(driven, 2000) ? drive : Drive{};
        s.slowing = fresh(driven, 2000) && now < slowUntil;
        s.battery = fresh(charged, 30000) ? battery : Energy{};
        s.tires = fresh(pressures, 90000) ? tires : Snapshot{}.tires;
        s.flags = fresh(pressures, 90000) ? flags : TireFlags{};
        s.doors = fresh(closed, 8500) ? doors : Doors{};
        s.cabin = fresh(climate, 30000) ? cabin : Cabin{};
        s.localMinute =
            fresh(syncedAt, 1800000) ? int(((unixTime + (now - syncedAt) / 1000) / 60 + 480) % 1440) : missing;
    }
};
inline bool exceeds(const Snapshot &s, const Preferences &p) {
    return s.stage == Stage::Live && p.limit && s.drive.speed > p.limit && s.drive.gear != 'P';
}
inline bool hot(const Snapshot &s, const Preferences &p) {
    return s.stage == Stage::Live && p.heat && s.drive.gear == 'P' && s.cabin.inside >= p.heat * 10;
}
enum class Op : uint8_t { None, Pair, Retry, Stop, Forget, Light, SavePrefs, Interval10, Interval75 };
struct Request {
    Op op = Op::None;
    char vin[18] = {};
    int light = 0;
    Preferences prefs{};
};
inline bool moving(const Snapshot &s) {
    return s.stage == Stage::Live &&
           (s.drive.speed > 0 || s.drive.gear == 'D' || s.drive.gear == 'R' || s.drive.gear == 'N');
}
inline bool busy(Stage s) {
    return s == Stage::Scanning || s == Stage::Gatt || s == Stage::Verifying || s == Stage::Card;
}
inline bool canRetryHandshake(const Snapshot &s, BleStep step) {
    // The first Card transition consumes local consent. A disconnect after
    // that point must never get back to enrollment via this recovery path.
    if (s.retrying || (s.stage != Stage::Scanning && s.stage != Stage::Gatt))
        return false;
    return step == BleStep::Scan || step == BleStep::Connect || step == BleStep::Service ||
           step == BleStep::Characteristics || step == BleStep::Descriptor || step == BleStep::Subscribe ||
           step == BleStep::Mtu;
}
} // namespace dial
