#pragma once
#include "panel.hpp"
#include <cstddef>

namespace dial {
// Each new clip has its own bounded, independently decodable scanline frames.
// The public build embeds both the frame directory and the media data.
class Idle83 {
    struct Entry { uint32_t offset,size,crc; };
    inline static constexpr Entry frames[]={
#include "idle83.inc"
    };
    static_assert(sizeof(frames)/sizeof(Entry)==464);
    static constexpr Entry last=frames[463];
    static constexpr int offsets[]={0,0,240,464};
    const uint8_t *data=nullptr;
    struct Image {
        int index=-1;
        uint16_t *pixels=nullptr;
        panel::Damage occupied{};
    } cache[2];
    panel::Damage former{};
    int64_t started=0;
    int tick=-1;
    bool get(int i,Image& dst);
    static bool decode(int i,const uint8_t *p,const uint8_t *end,Image& dst);
  public:
    static constexpr uint32_t length=(last.offset+last.size+4095u)&~4095u;
    static_assert(length<0x800000);
    bool attach(const void *src,size_t len);
    bool ready()const{return data!=nullptr;}
    void start(int64_t us,uint16_t *a,uint16_t *b);
    void snapshot(int clip,uint16_t *dest){
        panel::Damage ignored{};
        paint(clip,started+(tick*1000000LL+30)/60,dest,ignored,true,true);
    }
    bool paint(int clip,int64_t us,uint16_t *dest,panel::Damage& dirty,bool full,bool refresh);
};
} // namespace dial
