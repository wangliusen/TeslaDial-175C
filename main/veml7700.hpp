#pragma once
#include <cstdint>

namespace dial::ambient {
// VEML7700-TR on the shared BSP bus. 100 ms integration, 1/8 gain in
// daylight and x1 in dim light. Vishay application note 84323, table 2.
// Brightness reaches 100% before the high-lux nonlinearity matters.
struct Veml7700 {
    static constexpr uint8_t address=0x10;
    static constexpr uint16_t daylight=0x1000, dim=0;
    static constexpr int decilux(uint16_t raw, uint16_t cfg){
        return (int(raw)*(cfg==daylight?5376:672)+500)/1000;
    }
    enum class State { Probe, Settle, Read };
    State state=State::Probe;
    int64_t due=0;
    uint16_t config=daylight;
    unsigned errors=0, failures=0, lowCount=0;
    void retry(int64_t ms){
        ++errors;
        state=State::Probe;
        lowCount=failures=0;
        due=ms+5000;
    }
    template<class Bus> void configure(Bus& bus,int64_t ms,uint16_t value){
        if(!bus.write(0,value|1)||!bus.write(0,value)){retry(ms);return;}
        config=value;
        state=State::Settle;
        due=ms+270;
        lowCount=failures=0;
    }
    // Called on the low-priority service task. No sleep, spin, bus reset
    // or flash write. -1 means no new sample (zero is valid darkness).
    template<class Bus> int poll(Bus& bus,int64_t ms) {
        if(ms<due)return -1;
        if(state==State::Probe){
            uint16_t id=0,psm=0;
            if(!bus.probe()||!bus.read(7,id)||id!=0xc481||!bus.read(3,psm)||
               ((psm&1)&&!bus.write(3,psm&~1))){
                retry(ms);
                return -1;
            }
            configure(bus,ms,daylight);
            return -1;
        }
        due=ms+200;
        uint16_t check=0,raw=0;
        // Reject shutdown/default register values after a sensor brownout.
        if(!bus.read(0,check)||check!=config||!bus.read(4,raw)){
            if(++failures>=3)retry(ms);
            else ++errors;
            return -1;
        }
        state=State::Read;
        failures=0;
        const int lx10=decilux(raw,config);
        if(config==daylight){
            lowCount=lx10<1800?lowCount+1:0;
            if(lowCount>=3)configure(bus,ms,dim);
        }else if(lx10>16000)configure(bus,ms,daylight);
        return lx10;
    }
};
} // namespace dial::ambient
