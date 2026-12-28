#pragma once
#include "ui.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>

namespace dial::matrix {
// Fixed, head-on version of the lab7.5 / lab7.7 matrix face.
// Nine columns, fifteen rows. Bit 8 is the leftmost LED. Rounded shoulders,
// double stems and a foot on 1 keep the digits distinct at a glance.
constexpr uint16_t glyph[][15] = {
    {124,254,455,387,387,387,387,387,387,387,387,387,455,254,124}, // 0
    { 24, 56,120,248,216, 24, 24, 24, 24, 24, 24, 24, 24,255,255},
    {124,254,455,387,  3,  7, 30, 60,120,224,448,384,384,511,511},
    {254,511,  7,  3,  3,  7,126,124, 14,  7,  3,  3,  7,511,254},
    { 12, 28, 60, 60,108,108,204,396,396,511,511, 12, 12, 12, 12},
    {511,511,384,384,384,384,508,510,  7,  3,  3,  3,391,254,124},
    {124,254,455,387,384,384,508,510,391,387,387,387,455,254,124},
    {511,511,  3,  7,  6, 14, 12, 28, 24, 56, 48, 48, 48, 48, 48},
    {124,254,455,387,387,455,254,254,455,387,387,387,455,254,124},
    {124,254,455,387,387,387,455,255,127,  3,  3,387,455,254,124},
    {  0,  0,  0,  0,  0,  0,254,254,  0,  0,  0,  0,  0,  0,  0},
    {508,510,391,387,387,387,391,510,508,384,384,384,384,384,384} // P
};
// All elements are on black. Use coverage at the edge of each LED and tick.
inline uint16_t shade(uint16_t color, int alpha) {
    if (alpha >= 256) return color;
    const uint32_t lanes = (color | (uint32_t(color) << 16)) & 0x07e0f81fu;
    const uint32_t value = ((lanes * uint32_t((alpha+4) >> 3)) >> 5) & 0x07e0f81fu;
    return uint16_t(value | (value >> 16));
}

struct Grid {
    int count,step,dy,x,y,w,h;
    int code[3]{};
    explicit Grid(const Reading80 &r,int cx=233,int cy=220,bool sample=false) {
        int v=r.speed;
        bool parked=r.gear=='P',valid=v>=0&&v<=999;
        count=parked?1:!valid?2:v>=100?3:v>=10?2:1;
        for(int i=count-1;i>=0;i--,v/=10)code[i]=parked?11:valid?v%10:10;
        int pitch=sample?(count==3?4:5):(count==3?9:12);
        step=(pitch*r.size+50)/100;
        dy=count==3&&!sample?(10*r.size+50)/100:step;
        w=(10*count-1)*step; h=14*dy+step;
        x=cx-w/2;y=cy-h/2;
    }
    int left(int i)const{return x+10*i*step;}
    bool sameBox(const Grid &b)const{return count==b.count&&step==b.step&&dy==b.dy;}
};

// A dot's full square tile includes the black corners. Updating a bit never
// requires clearing the rest of a numeral. Cache coverage by integer pitch.
struct Tiles {
    uint16_t pixels[4][12][12]{};
    int pitch=0;
    void prepare(int step){
        if(pitch==step)return;
        const uint16_t colors[]={rgb(0x071513),rgb(0xf7ffff),rgb(0x66c7ac),grey};
        for(int y=0;y<step;y++)for(int x=0;x<step;x++){
            const int u=2*x+1-step,v=2*y+1-step;
            float coverage=.405f*step+.5f-.5f*std::sqrt(float(u*u+v*v));
            int a=int(std::clamp(coverage,0.f,1.f)*256);
            for(int k=0;k<4;k++)pixels[k][y][x]=shade(colors[k],a);
        }
        pitch=step;
    }
};
inline void mark(panel::Damage &d,int x,int y,int w,int h){
    for(int t=y;t<y+h;t+=panel::rows)d.mark(t,x,x+w);
    d.mark(y+h-1,x,x+w);
}
// When the digit count changes, compose each line once in internal RAM.
// Only the exposed margins of the old grid need black pixels. Writing whole
// lines avoids re-reading PSRAM for hundreds of tiny tiles on 99 <-> 100.
inline void rebuild(Paint &p,const Grid &box,const Grid *old,const Tiles &tiles){
    const int x0=old?std::min(box.x,old->x):box.x;
    const int x1=old?std::max(box.x+box.w,old->x+old->w):box.x+box.w;
    const int top=old?std::min(box.y,old->y):box.y;
    const int end=old?std::max(box.y+box.h,old->y+old->h):box.y+box.h;
    uint16_t line[262]{};
    for(int y=top;y<end;y++){
        auto *dst=p.frameBuffer()+p.rowStride()*y+x0;
        const int row=y-box.y;
        if(row<0||row>=box.h||row%box.dy>=box.step){
            std::memset(dst,0,(x1-x0)*2);
            continue;
        }
        int j=row%box.dy;
        for(int i=0;i<box.count;i++){
            int id=box.code[i],on=id==10?3:i+1==box.count?1:2;
            unsigned bits=glyph[id][row/box.dy];
            auto *out=line+(box.left(i)-x0);
            for(int bit=8;bit>=0;bit--,out+=box.step){
                const auto &src=tiles.pixels[(bits>>bit)&1?on:0][j];
                std::memcpy(out,src,box.step*2);
            }
        }
        std::memcpy(dst,line,(x1-x0)*2);
    }
}
inline void digits(Paint *p,panel::Damage *d,const Grid &box,const Grid *old){
    static Tiles tiles; // Only the renderer draws. DMA reads completed pixels.
    if(p)tiles.prepare(box.step);
    if(!old||!box.sameBox(*old)){
        if(p)rebuild(*p,box,old,tiles);
        if(d){
            if(old)mark(*d,old->x,old->y,old->w,old->h);
            mark(*d,box.x,box.y,box.w,box.h);
        }
        return;
    }
    const int step=box.step;
    for(int i=0;i<box.count;i++){
        const int id=box.code[i];
        if(old->code[i]==id)continue;
        const int on=id==10?3:i+1==box.count?1:2;
        for(int row=0;row<15;row++){
            const unsigned bits=glyph[id][row],prev=glyph[old->code[i]][row];
            unsigned changed=id==10||old->code[i]==10 ? bits|prev : bits^prev;
            const int y=box.y+row*box.dy;
            if(!changed)continue;
            if(d){
                while(changed){
                    const int bit=__builtin_ctz(changed);changed&=changed-1;
                    mark(*d,box.left(i)+(8-bit)*step,y,step,step);
                }
                continue;
            }
            // Walk horizontally so adjacent LEDs share a PSRAM cache line.
            auto *line=p->frameBuffer()+y*p->rowStride()+box.left(i);
            for(int j=0;j<step;j++,line+=p->rowStride()){
                for(unsigned m=changed;m;m&=m-1){
                    const int bit=__builtin_ctz(m);
                    auto *out=line+(8-bit)*step;
                    const auto &src=tiles.pixels[(bits>>bit)&1?on:0][j];
                    if(step==12)std::memcpy(out,src,24);
                    else if(step==9)std::memcpy(out,src,18);
                    else std::memcpy(out,src,step*2);
                }
            }
        }
    }
}

inline int scaleLevel(const Reading80 &r){
    return r.gear=='P'||r.speed<0||r.speed>999?-1:std::min(72,r.speed*3/10);
}
inline void scale(Paint *p,panel::Damage *d,const Reading80 &r,const Reading80 *old){
    const int level=scaleLevel(r),last=old?scaleLevel(*old):-1;
    const bool sameColor=old&&rgb(old->ink)==rgb(r.ink);
    if(old&&sameColor&&level==last)return;
    for(int i=0;i<=72;i++){
        int k=i%12;
        if(k==1||k==11)continue;
        bool lit=level>=i;
        if(old&&(!k||(lit==(last>=i)&&(!lit||sameColor))))continue;
        const float angle=(i*3.5f-126.f)*.01745329252f;
        const float dx=std::sin(angle),dy=-std::cos(angle);
        const float cx=232.5f+dx*211,cy=232.5f+dy*211;
        if(!k){
            if(p)p->label(int(cx+.5f),int(cy+.5f),std::to_string(i/12*40),18,snow);
            continue;
        }
        if(d){mark(*d,int(cx)-10,int(cy)-10,22,22);continue;}
        const uint16_t ink=lit?rgb(r.ink):rgb(0x28796d);
        for(int y=int(cy)-10;y<=int(cy)+11;y++){
            auto out=p->frameBuffer()+y*p->rowStride();
            for(int x=int(cx)-10;x<=int(cx)+11;x++){
                const float a=x-cx,b=y-cy;
                const float along=std::max(0.f,std::fabs(a*dx+b*dy)-5.f),side=a*dy-b*dx;
                const float r2=along*along+side*side;
                if(r2<20.25f)out[x]=shade(ink,int((20.25f-r2)*32));
            }
        }
    }
}
inline void energy(Paint &p,const Reading80 &r,int x,int y,int size){
    const bool ok=r.energy>=0&&r.energy<=(r.percent?100:3000);
    const auto label=(ok?std::to_string(r.energy):"--")+(r.percent?"%":" km");
    p.label(x,y,label,size,!ok?grey:r.lowEnergy?amber:snow);
}
inline void update(Paint *p,panel::Damage *d,const Reading80 &r,const Reading80 *old){
    if(!old&&p)std::memset(p->frameBuffer(),0,466*466*2);
    scale(p,d,r,old);
    if(!old||r.speed!=old->speed||r.gear!=old->gear||r.size!=old->size){
        const Grid next(r),prior(old?*old:r);
        digits(p,d,next,old?&prior:nullptr);
    }
    if(!old||r.percent!=old->percent||r.energy!=old->energy||r.lowEnergy!=old->lowEnergy){
        if(p){
            if(old)p->rect(112,342,242,64,0,black);
            energy(*p,r,233,374,40);
        }else mark(*d,112,342,242,64);
    }
    if(!old&&p&&r.demo)p->label(233,83,"演示",18,amber);
}
inline void draw(Paint &p,const Reading80 &r,const Reading80 *reuse){
    update(&p,nullptr,r,reuse);
}
inline void sample(Paint &p,const Reading80 &r,int cy){
    digits(&p,nullptr,Grid(r,181,cy,true),nullptr);
    energy(p,r,312,cy-5,18);
    for(int x=282;x<=342;x+=10)p.rect(x,cy+12,6,13,3,rgb(r.ink));
}
} // namespace dial::matrix
