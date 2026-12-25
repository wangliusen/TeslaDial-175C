#pragma once
#include "adapters.h"
#include "link_timing.hpp"
#include "ble_timing.hpp"
#include "interval_trial.hpp"
#include "model.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace dial {
// The NimBLE host sends events to a single owner. Only the owner calls Vehicle.
enum class Event { None, Found, Ready, Data, Closed, NotFound, Fault };
class Radio final : public TeslaBLE::BleAdapter {
  public:
    unsigned inboxDepth() const;
    BlePollTiming pollClock{};
    uintptr_t diagnosticTag() const { return generation_; }
    void describeGap(uintptr_t tag,int64_t failed,uint32_t *out) const;
    int64_t lastFragmentUs = -1;
    int activeHandle() const {return phase_==Phase::Active ? int(connection_) : -1;}
    void targetInterval(bool shortInterval,bool fallback) {
        if (shortInterval!=allowShort_ || fallback!=fallback_) tuning_.initialized=false;
        allowShort_=shortInterval;
        fallback_=fallback;
    }
    uint16_t currentInterval() const;
    void beginTiming(unsigned seq, int64_t at) {
        pollClock.begin(seq,at);
        startInterval_=currentInterval();
    }
    int stableInterval() const {
        return IntervalTrial::stable(startInterval_,currentInterval());
    }
    void tryShortInterval(IntervalTrial &trial,int64_t now,bool live,bool fresh,char gear);
    bool init();
    bool synced() const;
    bool start(const std::string &advertisedName, bool skipMtu = false, bool resume = false);
    void drivingPower(bool driving);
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
    uint8_t subscription_ = 0, rxCaps_ = 0;
    BleStatus status_{};
    bool allowShort_=false, fallback_=false;
    bool skipMtu_ = false;
    bool resume_ = false, powerDriving_ = false, restorePower_ = false;
    uint16_t payload_ = 20;
    std::string target_;
    std::vector<uint8_t> packet_;
    size_t sent_ = 0;
    int64_t txStarted_ = 0;
    uint16_t startInterval_=0;
    LinkTuning tuning_{};
    bool fragment();
    Event fault(int code, bool disconnected = false);
    Event activate(uint16_t mtu);
    void *tag() const { return reinterpret_cast<void *>(generation_); }
};
} // namespace dial
