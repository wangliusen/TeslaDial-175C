#pragma once
#include "adapters.h"
#include "link_timing.hpp"
#include "model.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace dial {
// The NimBLE host sends events to a single owner. Only the owner calls Vehicle.
enum class Event { None, Found, Ready, Data, Closed, NotFound, Fault };
class Radio final : public TeslaBLE::BleAdapter {
  public:
    bool init();
    bool synced() const;
    bool start(const std::string &advertisedName, bool skipMtu = false);
    void tuneForDriving(bool driving, int64_t now);
    void wait(unsigned ms);
    uint16_t payload() const { return payload_; }
    BleStatus status() const { return status_; }
    void timeout();
    void close();
    Event poll(std::vector<uint8_t> &data);
    bool write(const std::vector<uint8_t> &data) override;
    bool writing() const { return !packet_.empty(); }

  private:
    enum class Phase { Idle, Scan, Connecting, Discover, Active } phase_ = Phase::Idle;
    uintptr_t generation_ = 1;
    uint16_t connection_ = 0xffff, low_ = 0, high_ = 0, writeAt_ = 0, readAt_ = 0, readEnd_ = 0, cccd_ = 0;
    uint8_t subscription_ = 0;
    BleStatus status_{};
    bool skipMtu_ = false;
    uint16_t payload_ = 20;
    std::string target_;
    std::vector<uint8_t> packet_;
    size_t sent_ = 0;
    int64_t txStarted_ = 0;
    LinkTuning tuning_{};
    bool fragment();
    Event fault(int code, bool disconnected = false);
    Event activate(uint16_t mtu);
    void *tag() const { return reinterpret_cast<void *>(generation_); }
};
} // namespace dial
