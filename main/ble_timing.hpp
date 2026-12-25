#pragma once
#include <cstdint>
#include <cstddef>

namespace dial {
// Passive observation on the controller thread only. Callback timestamps
// arrive with the normal GATT queue. No packet data is retained or exported.
struct BlePollTiming {
    unsigned seq=0;
    int64_t request=-1, firstWrite=-1, lastAck=-1, firstRx=-1, lastRx=-1;
    int txCount=0, txBytes=0, rxCount=0, rxBytes=0, expected=0, payload=0;
    // Largest legal attribute value, independent of ATT header size.
    static constexpr unsigned maxValue=512;
    static constexpr uint16_t txLimit(unsigned mtu) {
        return mtu<23 ? 20 : mtu>247 ? 244 : uint16_t(mtu-3);
    }
    static constexpr bool validRx(unsigned mtu,unsigned n) {
        return mtu>=23 && mtu<=517 && n>0 && n<=maxValue && n<=mtu-3;
    }
    int rxMtu=0, largest=0, receivedAs=0, capabilities=0;
    bool ambiguous=false;
    void begin(unsigned number,int64_t at) {
        *this={}; seq=number; request=at;
    }
    void submit(int64_t at,int bytes,int limit,bool first) {
        if (request<0 || ambiguous) return;
        if (at<request || bytes<=0 || bytes>limit || first!=(txCount==0) || lastAck>=0) {
            ambiguous=true; return;
        }
        if (first) { firstWrite=at; payload=limit; }
        ++txCount; txBytes+=bytes;
    }
    bool ack(int64_t at) {
        if (request<0 || ambiguous || !txCount || lastAck>=0 || at<firstWrite) return false;
        lastAck=at;
        return true;
    }
    // BLE frames have a two-byte big-endian length excluding the header.
    // Reset between complete messages, so an unrelated notification does
    // not become the first byte of a later, accepted DriveState. Reject
    // coalesced or malformed frames rather than guessing the first timestamp.
    void notify(int64_t at,const uint8_t *data,int n,
                int mtu=0,int mode=0,int caps=0) {
        if (request<0 || ambiguous || !txCount || at<firstWrite || n<=0) return;
        if (!data || (mtu && !validRx(mtu,n)) || lastRx>at) {
            ambiguous=true; return;
        }
        if (rxBytes>=2 && rxBytes==expected) {
            rxCount=rxBytes=expected=0;
        }
        if (!rxBytes) {
            firstRx=at; expected=int(data[0])<<8;
            rxMtu=mtu; largest=receivedAs=0; capabilities=caps;
        } else if (mtu!=rxMtu || capabilities!=caps) rxMtu=-1;
        receivedAs |= mode;
        if (n>largest) largest=n;
        if (rxBytes<2 && rxBytes+n>=2)
            expected+=int(data[1-rxBytes])+2;
        lastRx=at;
        ++rxCount; rxBytes+=n;
        if (rxBytes>=2 && (expected<=2 || rxBytes>expected)) ambiguous=true;
    }
    bool matches(unsigned number,int64_t started,int64_t last) const {
        return request>=0 && !ambiguous && seq==number && request==started &&
               txCount>0 && rxCount>0 && firstRx>=firstWrite && last==lastRx &&
               rxBytes>2 && rxBytes==expected;
    }
};
} // namespace dial
