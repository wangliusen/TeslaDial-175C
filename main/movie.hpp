#pragma once
#include "panel.hpp"
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace dial {
// 30 Hz sources, 60 Hz presentation. Delta records are (y,x,count,palette indices).
// Only whole source frames advance the reference. Half frames never accumulate error.
struct Movie {
    static constexpr int side=233, pitch=panel::pitch, area=pitch*pitch, count=285;
    static_assert(side*2==panel::side);
    struct Memory {
        uint32_t last[area], picture[area];
        uint16_t target[466*466],from[466*466];
    };
    Memory *ram=nullptr;
    const uint8_t *file=nullptr,*offsets=nullptr,*stream=nullptr;
    uint32_t palette[256]{};
    int whole=-1, tick=-1;
    int64_t start=0;
    static uint32_t word(const uint8_t* src){
        uint32_t n;
        std::memcpy(&n,src,4);
        return n;
    }
    void begin(int64_t now){
        std::memcpy(palette,file,sizeof palette);
        offsets=file+sizeof palette;
        stream=offsets+4*(count+2);
        start=now;
        whole=tick=-1;
        std::memset(ram->last,0,sizeof ram->last);
        std::memset(ram->picture,0,sizeof ram->picture);
    }
    static uint32_t average(uint32_t a,uint32_t b){
        return ((a+b+panel::lanes(1,1,1))>>1)&panel::lanes(255,255,255);
    }
    void apply(int index,bool half,panel::Damage& damage){
        const int frame=index==0?0:1+(index-1)%count;
        const auto *p=stream+word(offsets+4*frame);
        const auto *end=stream+word(offsets+4*(frame+1));
        while(p<end){
            const int y=p[0],x=p[1],len=p[2];
            p+=3;
            int i=y*pitch+x;
            if(half){
                for(int k=0;k<len;k++,i++)ram->picture[i]=average(ram->last[i],palette[*p++]);
            }else{
                for(int k=0;k<len;k++,i++)ram->picture[i]=ram->last[i]=palette[*p++];
            }
            // Bilinear expansion also changes the preceding half sample.
            damage.mark(2*y,2*x-1,2*(x+len));
            if(y && (2*y)%panel::rows==0)damage.mark(2*y-1,2*x-1,2*(x+len));
        }
    }
    void advance(int64_t now,panel::Damage& damage){
        int target=int((std::max<int64_t>(0,now-start)*60+500000)/1000000);
        // An interrupted wait screen can restart instead of decoding a backlog.
        if(target-tick>12) {
            begin(now);target=0;
            for(auto &m:damage.bits)m=0x3fffffff;
        }
        if(target==tick)return;
        while(whole<target/2)apply(++whole,false,damage);
        if(target&1)apply(whole+1,true,damage);
        tick=target;
    }
    // Only expand strips which are about to be sent. Buffers need not be coherent
    // outside these windows; leaving the player always invalidates the entire frame.
    void expand(uint16_t *buf,const panel::Damage &d,bool full)const{
        d.rectangles(full,false,[&](int x,int y,int w,int h){
            for(int j=y;j<y+h;j+=2){
                auto *a=buf+j*466;
                const auto *src=ram->picture+j/2*pitch;
                for(int i=x;i<x+w;i+=2){
                    const auto q=panel::sampleMovieQuad(src+i/2);
                    a[i]=q.tl; a[i+1]=q.tr; a[i+466]=q.bl; a[i+467]=q.br;
                }
            }
        });
    }
    static unsigned opacity(int64_t elapsed,int64_t duration){
        float t=std::clamp(float(elapsed)/float(duration),0.f,1.f);
        return unsigned(32.f*(1.f-t*t*(3.f-2.f*t))+.5f);
    }
    static inline uint16_t mix(uint16_t under,uint16_t over,unsigned weight,uint32_t rounding=0x02008010u){
        constexpr uint32_t mask=0x07e0f81f;
        uint32_t a=(under|(uint32_t(under)<<16))&mask,b=(over|(uint32_t(over)<<16))&mask;
        uint32_t c=(a+(((b-a)*weight+rounding)>>5))&mask;
        return uint16_t(c|(c>>16));
    }
    // Capture once per scene change. A redirected fade starts at the actual
    // displayed mixture, never a stale endpoint or the outgoing live feed.
    void capture(const uint16_t *prior,bool flip){
        if(!flip)std::memcpy(ram->from,prior,sizeof ram->from);
        else for(int y=0;y<466;y++)std::memcpy(ram->from+466*y,prior+466*(465-y),932);
    }
    void dissolve(uint16_t *out,unsigned w)const{
        for(int y=0;y<466;y++){
            const int l=panel::crop.x[y];
            const auto *a=ram->from+y*466;
            auto *b=out+y*466;
            for(int x=l;x<466-l;x++)if(a[x]!=b[x])b[x]=mix(b[x],a[x],w);
        }
    }
};
} // namespace dial
