#pragma once
#include <cstdint>

namespace dial::recovery71 {
// The trace samples GAP after 200 ms. Only shorten the first, non-local
// connection supervision timeout already observed on this exact link.
constexpr int retryMs = 220;
constexpr uint32_t supervisionLost = 0x0208;
inline bool confirmed(const uint32_t (&gap)[8]) {
    return gap[0] == supervisionLost && gap[1] == 1 && gap[2] <= 500000 &&
           gap[3] >= 6 && gap[3] <= 3200 && gap[4] == 0 && gap[5] > 0 &&
           gap[5] <= 3200 && gap[7] != UINT32_MAX;
}
// Scan units are 0.625 ms. Keep normal discovery, pairing and every
// fallback attempt on their original scan policy.
template<class Scan> void discovery(Scan &p, bool resume) {
    p.itvl = resume ? 0x30 : 0x60;
    p.window = resume ? 0x30 : 0x40;
    p.passive = 0;
    p.filter_duplicates = 0;
}
// After a confirmed supervision loss, do not repeatedly negotiate the
// same 10 ms connection for this trip. BLE units: 1.25 ms / 10 ms.
constexpr uint16_t fallbackUnits=10, fallbackTimeout=250;
struct Timing {
    uint16_t low, high, timeout;
    bool needsUpdate(uint16_t interval,uint16_t latency,uint16_t currentTimeout,
                     bool driving,bool wasFast) const {
        return interval>high || ((driving || wasFast) && interval<low) ||
               latency || currentTimeout<timeout;
    }
};
constexpr Timing timing(bool driving,bool shortInterval,bool fallback) {
    if (!driving) return {12,16,200};
    if (fallback) return {fallbackUnits,fallbackUnits,fallbackTimeout};
    return {uint16_t(shortInterval?6:8),8,fallbackTimeout};
}
// Only the first confirmed recovery uses this faster discovery interval.
// A failed handshake falls back to ordinary service discovery and verification.
template<class Params> void handshake(Params &p) {
    p.scan_itvl = p.scan_window = 0x10;
    p.itvl_min = p.itvl_max = fallbackUnits;
    p.supervision_timeout = fallbackTimeout;
    p.latency = 0;
}
} // namespace dial::recovery71
