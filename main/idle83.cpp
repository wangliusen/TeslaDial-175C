#include "idle83.hpp"
#include <algorithm>
#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
#endif
namespace dial {
namespace {
uint32_t crc32(const uint8_t* p,size_t n){
#ifdef ESP_PLATFORM
    return esp_rom_crc32_le(0,p,n);
#else
    uint32_t crc=~0u;
    while(n--){
        crc^=*p++;
        for(int k=0;k<8;k++)crc=(crc>>1)^(crc&1?0xedb88320u:0);
    }
    return ~crc;
#endif
}
constexpr uint16_t grey(unsigned n){
    return panel::to565<0>(panel::lanes(n*33,n*33,n*33));
}
}
bool Idle83::attach(const void *src,size_t len){
    data=nullptr;
    if(!src||len!=length||std::memcmp(src,"TDAMOLED83",10))return false;
    auto *base=static_cast<const uint8_t*>(src);
    // Verify before the first standby frame. No flash I/O for checks while animating.
    for(const auto &f:frames){
        if(f.offset>=len||!f.size||f.size>len-f.offset||crc32(base+f.offset,f.size)!=f.crc)return false;
    }
    data=base;
    return true;
}
void Idle83::start(int64_t us,uint16_t *a,uint16_t *b){
    started=us;
    tick=-1;
    former={};
    cache[0]={-1,a,{}};
    cache[1]={-1,b,{}};
}
bool Idle83::decode(int i,const uint8_t *p,const uint8_t *end,Image& dst){
    auto *out=dst.pixels;
    auto &area=dst.occupied;
    if(i<240){
        uint16_t palette[32];
        if(end-p<64)return false;
        std::memcpy(palette,p,64);p+=64;
        int pos=0;
        while(p<end){
            if(end-p<2)return false;
            const unsigned cmd=p[0]|(p[1]<<8);
            p+=2;pos+=cmd&511;
            const int n=(cmd>>9)&63;
            if(pos+n>466*466||end-p<(n+1)/2)return false;
            if(!n)continue;
            int x=pos%466;
            if(x+n>466)return false;
            area.mark(pos/466,x,x+n);
            const auto *pal=palette+16*(cmd>>15);
            for(int j=0;j<n;j++)out[pos+j]=pal[(p[j/2]>>(4*(j&1)))&15];
            pos+=n;p+=(n+1)/2;
        }
    }else{
        while(p<end){
            uint32_t v;
            if(end-p<4)return false;
            std::memcpy(&v,p,4);p+=4;
            int pos=v&0x3ffff,n=(v>>18)&255,x=pos%466;
            if(!n||pos+n>466*466||x+n>466)return false;
            area.mark(pos/466,x,x+n);
            std::fill_n(out+pos,n,grey(7));
            out[pos]=grey((v>>26)&7);
            out[pos+n-1]=grey(v>>29);
        }
    }
    return true;
}
bool Idle83::get(int i,Image& dst){
    if(dst.index==i)return true;
    if(dst.index==-1)std::memset(dst.pixels,0,466*466*2);
    else dst.occupied.rectangles(false,false,[&](int x,int y,int w,int h){
        for(int j=y;j<y+h;++j)std::memset(dst.pixels+j*466+x,0,w*2);
    });
    dst.occupied={};
    const auto &f=frames[i];
    if(!decode(i,data+f.offset,data+f.offset+f.size,dst)){
        data=nullptr;
        return false;
    }
    dst.index=i;
    return true;
}
bool Idle83::paint(int clip,int64_t us,uint16_t *dest,panel::Damage& dirty,bool full,bool refresh){
    const int rate=clip==2?1:2;
    const int first=offsets[clip],count=offsets[clip+1]-first;
    int step=int(((us-started)*60+500000)/1000000%(count*rate));
    if(!full&&!refresh&&step==tick)return false;
    tick=step;
    int index=first+tick/rate;
    bool half=tick%rate;
    int next=first+(tick/rate+1)%count;
    int slot=cache[1].index==index||(cache[0].index!=index&&cache[0].index==next);
    Image &a=cache[slot],&b=cache[slot^1];
    if(!get(index,a)||(half&&!get(next,b)))return false;
    for(int k=0;k<panel::strips;k++){
        uint32_t now=a.occupied.bits[k]|(half?b.occupied.bits[k]:0u);
        dirty.bits[k]|=former.bits[k]|now;
        former.bits[k]=now;
    }
    // Preserve the previous visible mask until the new frame has cleared it.
    // Native spans and panel windows are both even and word-aligned.
    dirty.rectangles(full,false,[&](int x,int y,int w,int h){
        typedef uint32_t Pair __attribute__((may_alias));
        for(int j=y;j<y+h;j++){
            int off=j*466+x;
            if(!half){std::memcpy(dest+off,a.pixels+off,w*2);continue;}
            auto *d=reinterpret_cast<Pair*>(dest+off);
            const auto *u=reinterpret_cast<const Pair*>(a.pixels+off);
            const auto *v=reinterpret_cast<const Pair*>(b.pixels+off);
            for(int k=0;k<w/2;k++)d[k]=(u[k]&v[k])+(((u[k]^v[k])&0xf7def7deu)>>1);
        }
    });
    return true;
}
} // namespace dial
