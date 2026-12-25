#pragma once
#include <algorithm>
#include <cstdint>

namespace dial::power77 {
// The PMIC senses the input, the power path and the cell. None is a
// measurement of panel light output or the S3's regulated 3V3 rail.
constexpr uint16_t absent = UINT16_MAX;
constexpr uint8_t missingReg = UINT8_MAX;
struct Sample {
    uint8_t status = missingReg, state = missingReg;
    uint16_t bus = absent, sys = absent, bat = absent;
    bool fault = false;
    bool valid() const { return status != missingReg && state != missingReg; }
    bool input() const { return valid() && (status & 0x20); }
    bool battery() const { return valid() && (status & 8); }
    bool safeToSave() const {
        return !fault && sys != absent && sys >= 3500 &&
               ((input() && bus != absent && bus >= 4000) ||
                (battery() && bat != absent && bat >= 3500));
    }
};
struct Sensor {
    uint8_t on = missingReg, off = missingReg, irq = missingReg;
    // Set before probing a board known to have no physical cell.
    bool externalOnly = false;
    bool enabled = false, captured = false;
    uint32_t configured = 0;
    template<class Bus> bool start(Bus &dev, uint32_t ms) {
        configured = ms;
        enabled = false;
        uint8_t id, ctl, verify;
        if (!dev.read(0x03,id) || id != 0x4a) return false;
        if (!captured) {
            // REG20/21 are read-only flags. Preserve them separately from
            // esp_reset_reason. The power-key driver owns all IRQ acknowledgements.
            if (!dev.read(0x20,on)) on = missingReg;
            if (!dev.read(0x21,off)) off = missingReg;
            if (!dev.read(0x49,irq)) irq = missingReg;
            captured = true;
        }
        if (!dev.read(0x30,ctl) || (ctl & 0xc0)) return false;
        const uint8_t target = ctl | (externalOnly ? 0x0c : 0x0d);
        // Preserve TS, temperature and GPADC settings. Never touch the
        // PMIC charge parameters, key behavior, rail limits or IRQ enables.
        if (target != ctl && !dev.write(0x30,target)) return false;
        enabled = dev.read(0x30,verify) && verify == target;
        return enabled;
    }
    static uint16_t mv(const uint8_t *pair) {
        const unsigned v = ((pair[0] & 0x3fu) << 8) | pair[1];
        return (pair[0] & 0xc0) || !v || v > 8191 ? absent : uint16_t(v);
    }
    template<class Bus> Sample sample(Bus &dev, uint32_t ms) {
        Sample s;
        if (!enabled) {
            if (ms-configured >= 5000) start(dev,ms);
            s.fault = true;
            return s;
        }
        if (ms-configured < 300) return s;
        uint8_t state[2], volts[8];
        if (!dev.block(0,state,sizeof state) || state[0] == missingReg || state[1] == missingReg) {
            s.fault = true;
            return s;
        }
        s.status = state[0]; s.state = state[1];
        // High byte before low, in a single contiguous transfer. ADC codes
        // for a missing source are undefined, even when nonzero. VINDPM
        // (REG01[3]) alone does not invalidate the input measurement.
        if (!dev.block(0x34,volts,sizeof volts)) { s.fault = true; return s; }
        if (s.input()) s.bus = mv(volts+4);
        if (!externalOnly && s.battery()) s.bat = mv(volts);
        s.sys = mv(volts+6);
        s.fault = (s.input() && s.bus==absent) || (!externalOnly && s.battery() && s.bat==absent) || s.sys==absent;
        return s;
    }
};
inline Sensor sensor{};
using Read = Sample (*)(uint32_t);
inline Read readSample = nullptr; // installed before either task starts

// 64-byte record per boot. Keep working state outside the serialized image.
// Fields 6..8 are current/minimum pairs, 13..14 are saturating event pairs.
struct Row {
    uint32_t w[16]{};
    uint32_t digest() const {
        const auto p = reinterpret_cast<const uint8_t *>(w);
        uint32_t h = 2166136261u;
        for (unsigned i=0; i<60; ++i) h=(h^p[i])*16777619u;
        return h;
    }
    bool valid() const { return w[0]==7701 && w[1] && w[2] && w[15]==digest(); }
};
static_assert(sizeof(Row)==64);
struct Track {
    Row row{};
    bool busLow=false, sysLow=false, lost=false, driving=false;
    uint32_t healthySince=UINT32_MAX;
    void begin(unsigned id, unsigned boot, unsigned reset, const Sensor &chip) {
        *this = {};
        row = {{7701,id,boot,0,(reset & 255u) | (uint32_t(chip.on)<<8) |
                (uint32_t(chip.off)<<16) | (uint32_t(chip.irq)<<24),
                0x00ffffff,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX,0,0,0,0}};
        row.w[15]=row.digest();
    }
    static void increment(uint32_t &pair, unsigned offset) {
        if (((pair>>offset)&0xffffu)!=0xffffu) pair += 1u<<offset;
    }
    static bool voltage(uint32_t &pair,uint16_t value) {
        const bool lower=value < (pair>>16);
        pair=(lower ? uint32_t(value)<<16 : pair&0xffff0000u) | value;
        return lower;
    }
    bool observe(const Sample &s, uint32_t ms, bool road, bool host) {
        auto &w=row.w;
        bool edge = driving!=road;
        driving=road;
        w[3]=ms;
        if (host) w[5]|=1u<<29;
        if (road) w[5]|=1u<<28;
        if (s.fault) increment(w[13],16);
        if (s.valid()) {
            const auto before=uint8_t(w[5]>>8);
            const auto initial=uint8_t(w[5])==missingReg ? s.status : uint8_t(w[5]);
            w[5]=(w[5]&0xff000000u) | initial | (uint32_t(s.status)<<8) | (uint32_t(s.state)<<16);
            if (s.input()) w[5]|=1u<<24;
            if (s.battery() && s.bat!=absent) w[5]|=1u<<25;
            if (s.status & 1) w[5]|=1u<<26;
            if (s.status & 2) w[5]|=1u<<27;
            if (before!=missingReg && (before&0x20) && !s.input()) {
                increment(w[13],0);
                if (w[11]==UINT32_MAX) w[11]=ms;
                lost=true;
                edge=true;
            }
            if (lost && s.input() && s.bus!=absent) {
                lost=false;
                edge=true;
                w[5]|=1u<<31;
            }
        }
        if (voltage(w[6],s.bus)) w[9]=ms;
        if (voltage(w[7],s.sys)) w[10]=ms;
        voltage(w[8],s.bat);
        if (s.sys!=absent) {
            if (w[12]!=UINT32_MAX) ++w[12];
            w[5]|=1u<<30;
        }
        // Diagnostic hysteresis only. These never change the hardware thresholds.
        auto crossing=[&](uint16_t v,unsigned floor,bool &under,unsigned shift) {
            if (v==absent) return;
            if (!under && v<floor) {
                increment(w[14],shift);
                if (!shift && w[11]==UINT32_MAX) w[11]=ms;
                under=true; edge=true;
            } else if (under && v>=floor+100) {
                under=false; edge=true;
                w[5]|=1u<<31;
            }
        };
        crossing(s.bus,4500,busLow,0);
        crossing(s.sys,3400,sysLow,16);
        if (!s.safeToSave()) healthySince=UINT32_MAX;
        else if (healthySince==UINT32_MAX) healthySince=ms;
        w[15]=row.digest();
        return edge;
    }
};
} // namespace dial::power77
