#include "ui.hpp"
#include "matrix_face.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdio>
namespace dial {
using std::string;
namespace {
uint32_t pack(int r,int g,int b){return (r<<16)|(g<<8)|b;}
uint32_t mixColor(uint32_t a,uint32_t b,int t,int max){
    uint32_t c=0;
    for(int k=0;k<=16;k+=8)c|=((((a>>k)&255)*(max-t)+((b>>k)&255)*t+max/2)/max)<<k;
    return c;
}
uint32_t hsv(int h,int s,int v){
    int k=h/60,lo=v-(s*v+127)/255,up=(v-lo)*(h%60)/60;
    switch(k%6){
        case 0:return pack(v,lo+up,lo);
        case 1:return pack(v-up,v,lo);
        case 2:return pack(lo,v,lo+up);
        case 3:return pack(lo,v-up,v);
        case 4:return pack(lo+up,lo,v);
        default:return pack(v,lo,v-up);
    }
}
bool bright(uint32_t c){
    static const auto linear=[]{
        std::array<uint16_t,256> lut{};
        for(int i=0;i<256;i++){
            float x=i/255.f;
            lut[i]=uint16_t((x<=.04045f?x/12.92f:powf((x+.055f)/1.055f,2.4f))*10000.f+.5f);
        }
        return lut;
    }();
    // Test the actual RGB565 levels the panel receives.
    return 2126*linear[(c>>16)&248]+7152*linear[(c>>8)&252]+722*linear[c&248]>=19000000;
}
int maxSat(int h){
    if(bright(hsv(h,255,255)))return 255;
    int l=0,r=255;
    while(r-l>1){int m=(l+r)/2;if(bright(hsv(h,m,255)))l=m;else r=m;}
    return l;
}
int minValue(int h,int s){
    int l=0,r=255;
    while(r-l>1){int m=(l+r)/2;if(bright(hsv(h,s,m)))r=m;else l=m;}
    return r;
}
int hue(uint32_t c){
    int r=(c>>16)&255,g=c>>8&255,b=c&255;
    int hi=std::max({r,g,b}),diff=hi-std::min({r,g,b});
    if(!diff)return 0;
    return (360+(hi==r?60*(g-b)/diff:hi==g?120+60*(b-r)/diff:240+60*(r-g)/diff))%360;
}
uint32_t speedColor(int v){
    constexpr int stops[]={0,20,40,60,75,85,100,120,160,200};
    constexpr uint32_t colors[]={0xaa55ff,0x386aff,0x05d6ff,0x1bef91,0xa0f522,0xffdb17,0xff8012,0xff293d,0xff3395,0xba49ff};
    v=std::clamp(v,0,200);
    for(int i=1;i<10;i++)if(v<=stops[i])return mixColor(colors[i-1],colors[i],v-stops[i-1],stops[i]-stops[i-1]);
    return colors[9];
}
constexpr uint8_t material[466*466]={
#include "summer_material.inc"
};
constexpr uint16_t spans[12*320][6]={
#include "round.inc"
};
unsigned glow(unsigned a,int i){
    // Original R5 neutral bezel subtraction, falloff, shoulder and lower white lip.
    int k=std::max(0,(i-96)*191/159);
    unsigned edge=(a&255)>(a>>16)?0x396fff:0xff3c16;
    if(k<22)return 0;
    if(k<114)return mixColor(0,a,(k-22)*(k-22),92*92);
    unsigned shoulder=mixColor(a,edge,6,32),lip=mixColor(a,0xf5f8fa,8,32);
    if(k<151)return mixColor(a,shoulder,k-114,37);
    if(k<173)return mixColor(shoulder,lip,k-151,22);
    return mixColor(lip,0xf5f8fa,k-173,18);
}
void radial(uint16_t *dst,float degrees,int a,int b,float width,uint16_t ink){
    constexpr float rad=.01745329252f;
    float dx=sinf(degrees*rad),dy=-cosf(degrees*rad);
    float x0=232.5f+dx*a,y0=232.5f+dy*a;
    float x1=232.5f+dx*b,y1=232.5f+dy*b;
    for(int y=std::max(0,int(std::min(y0,y1))-2);y<=std::min(465,int(std::max(y0,y1))+3);y++){
        for(int x=std::max(0,int(std::min(x0,x1))-2);x<=std::min(465,int(std::max(x0,x1))+3);x++){
            float u=x-x0,v=y-y0,k=u*dx+v*dy;
            if(k<0||k>b-a)continue;
            float alpha=std::clamp(width/2+.5f-std::abs(u*dy-v*dx),0.f,1.f);
            if(alpha>0){auto &pixel=dst[y*466+x];pixel=Movie::mix(pixel,ink,unsigned(alpha*32+.5f));}
        }
    }
}
void makePlate(uint16_t *plate,unsigned ink){
    uint16_t lookup[256];
    for(int i=0;i<256;i++)lookup[i]=rgb(glow(ink,i));
    std::memset(plate,0,466*233*2);
    for(int i=466*233;i<466*466;i++)plate[i]=lookup[material[i]];
    for(int i=0;i<81;i++)radial(plate,2.6f*i-104,183,201,1.7f,rgb(0x686668));
}
string digits(const Reading80& r){
    if(r.gear=='P')return "P";
    return r.speed>=0&&r.speed<=999?std::to_string(r.speed):"--";
}
string energy(const Reading80& r){
    return (r.energy>=0?std::to_string(r.energy):"--")+(r.percent?"%":" km");
}
constexpr int roundWidth(char c){return c=='1'?119:c=='%'?231:250;}
int roundSpan(const string &text,int gap){
    int span=-gap;
    for(char c:text)span+=roundWidth(c)+gap;
    return span;
}
void rounded(Paint &p,const string& text,int cx,int cy,int size,int step,int limit,int gap,uint16_t ink){
    const int span=roundSpan(text,gap);
    const int sx=std::min(size*4096/320,limit*4096/span);
    int origin=(cx<<12)-span*sx/2;
    int offset=step*(int(text.size())-1);
    for(char c:text){
        int code=c=='P'?10:c=='%'?11:c-'0';
        int top=cy-size/2+offset/2;
        for(int j=0;j<size;j++){
            int y=top+j;if(unsigned(y)>=466)continue;
            auto *row=p.frameBuffer()+466*y;
            const auto &line=spans[320*code+(2*j+1)*160/size];
            for(int l=0;l<6&&line[l+1];l+=2){
                int a=(origin+(line[l]*sx>>4))>>7,b=(origin+(line[l+1]*sx>>4))>>7;
                int x=a>>5,end=b>>5;
                if(x<0||end>=466||a>=b)continue;
                if(x==end){row[x]=Movie::mix(row[x],ink,b-a);continue;}
                row[x]=Movie::mix(row[x],ink,32-(a&31));
                std::fill(row+x+1,row+end,ink);
                row[end]=Movie::mix(row[end],ink,b&31);
            }
        }
        origin+=(roundWidth(c)+gap)*sx;
        offset-=2*step;
    }
}
// Match the R5 speed outlines. Only numbers and % exist in the round set.
// Centre the complete reading including the separate lowercase unit.
void summerEnergy(Paint &p,const Reading80 &r,int cx,int cy,bool sample=false){
    const int height=sample?16:24,unitSize=sample?18:24;
    const auto ink=rgb(r.ink);
    if(r.energy<0){p.label(cx,cy,energy(r),unitSize,ink);return;}
    const string text=std::to_string(r.energy)+(r.percent?"%":"");
    constexpr int gap=34;
    const int limit=sample?68:88;
    const int unitWidth=sample?27:37,space=sample?5:7;
    const int offset=r.percent?0:(unitWidth+space)/2;
    rounded(p,text,cx-offset,cy,height,0,limit,gap,ink);
    if(!r.percent){
        int width=std::min(limit,(roundSpan(text,gap)*height+160)/320);
        p.label(cx+(width+space)/2,cy+(sample?1:3),"km",unitSize,ink);
    }
}
void primary(Paint &p,const Reading80 &r,int cx,int cy,int maxHeight,int maxWidth){
    auto s=digits(r);
    if(r.face!=SummerFace||s=="--"){
        int source=s=="P"?160:232;
        p.scaled(cx,cy,s,source,(maxHeight*r.size+50)/100,r.face==SummerFace?0xffff:rgb(r.ink),s.size()==3?-6:8);
        return;
    }
    const bool triple=s.size()==3;
    const float f=r.size*.01f*(s.size()==2?.96f:1.f)*maxHeight/209;
    int limit=s.size()==2?(s[0]=='2'?276:300):313;
    rounded(p,s,cx,cy,int((triple?159:209)*f+.5f),int(32*f*(triple?.39f:1)+.5f),std::min(maxWidth,limit),15,0xffff);
}
} // namespace
uint32_t readable(uint32_t c){
    if(bright(c))return c;
    int h=hue(c),v=std::max({c>>16,(c>>8)&255,c&255});
    int lo=std::min({c>>16,(c>>8)&255,c&255});
    int s=v?std::min(maxSat(h),(v-lo)*255/v):0;
    return hsv(h,s,minValue(h,s));
}
uint32_t accent(const Style& st,bool bySpeed,int speed,int64_t ms){
    if(st.choice<6)return readable(st.swatches[st.choice]);
    return readable(bySpeed?speedColor(speed):hsv(int(ms%12000)*360/12000,173,255));
}
unsigned Picker::shade(int h,int x,int y){
    int s=maxSat(h)*x/100,m=minValue(h,s);
    return hsv(h,s,255-(255-m)*y/100);
}
unsigned Picker::ink()const{return shade(h,s,d);}
void Picker::from(unsigned c){
    h=hue(c);
    int v=std::max({c>>16,c>>8&255,c&255}),m=std::min({c>>16,c>>8&255,c&255});
    int sat=v?(v-m)*255/v:0,low=minValue(h,std::min(maxSat(h),sat));
    s=std::clamp(sat*100/std::max(1,maxSat(h)),0,100);
    d=std::clamp((255-v)*100/std::max(1,255-low),0,100);
}
void matrixDamage(panel::Damage &d,const Reading80 &prior,const Reading80 &next){
    matrix::update(nullptr,&d,next,&prior);
}
void drawSample(Paint& p,const Reading80& r,int cy,int size){
    if(r.face==MatrixFace){matrix::sample(p,r,cy);return;}
    primary(p,r,184,cy,size,135);
    if(r.face==SummerFace){
        summerEnergy(p,r,316,cy,true);
        for(int y=0;y<18;y++)p.rect(281,cy+15+y,70,1,0,rgb(glow(r.ink,106+y*8)));
    }else p.scaled(316,cy,energy(r),52,21,rgb(r.ink));
}
void drawFace(Paint &p,const Reading80& r,uint16_t *plate,unsigned &key,const Reading80 *reuse){
    if(reuse&&(r.face!=reuse->face||r.demo!=reuse->demo))reuse=nullptr;
    if(r.face==MatrixFace){matrix::draw(p,r,reuse);return;}
    if(r.face==SummerFace){
        if(key!=r.ink){makePlate(plate,r.ink);key=r.ink;}
        if(reuse&&reuse->ink==r.ink){
            // Restore the digit band and the previous pointer from the static plate.
            // All round glyphs live below y=136 and above y=382.
            for(int y=132;y<385;y++)
                std::memcpy(p.frameBuffer()+y*466+72,plate+y*466+72,322*2);
            for(int y=68;y<132;y++)
                std::memcpy(p.frameBuffer()+y*466+110,plate+y*466+110,246*2);
            if(reuse->gear!='P'&&reuse->speed>=0){
                float a=(std::min(200,reuse->speed)*1.04f-104)*.01745329252f;
                float dx=sinf(a),dy=-cosf(a);
                int x0=std::max(0,int(232+std::min(181*dx,220*dx))-4);
                int x1=std::min(466,int(233+std::max(181*dx,220*dx))+5);
                int y0=std::max(0,int(232+std::min(181*dy,220*dy))-4);
                int y1=std::min(466,int(233+std::max(181*dy,220*dy))+5);
                for(int y=y0;y<y1;y++)
                    std::memcpy(p.frameBuffer()+466*y+x0,plate+466*y+x0,2*(x1-x0));
            }
        }else std::memcpy(p.frameBuffer(),plate,466*466*2);
        if(r.gear!='P'&&r.speed>=0)radial(p.frameBuffer(),std::min(200,r.speed)*1.04f-104,181,220,2.6f,0xffff);
        summerEnergy(p,r,233,94);
        if(r.gear=='D'||r.gear=='N'||r.gear=='R')p.label(310,99,string(1,r.gear),18,0xffff);
        primary(p,r,233,r.gear=='P'?253:260,209,313);
    }else{
        if(!reuse)std::memset(p.frameBuffer(),0,466*466*2);
        const auto after=digits(r);
        const auto before=reuse?digits(*reuse):string();
        if(reuse&&r.ink==reuse->ink&&r.size==100&&reuse->size==100&&before.size()==after.size()&&
           before[0]>='0'&&before[0]<='9'&&after[0]>='0'&&after[0]<='9'){
            panel::Damage inkBounds;
            p.replaceNumber(233,210,before,232,after,232,rgb(r.ink),after.size()==3?-6:8,inkBounds);
        }else{
            if(reuse){
                const int half=std::min(227,72*int(std::max(before.size(),after.size()))+10);
                p.rect(233-half,106,2*half,208,0,black);
            }
            primary(p,r,233,210,232,450);
        }
        if(!reuse||r.energy!=reuse->energy||r.percent!=reuse->percent||r.ink!=reuse->ink){
            if(reuse)p.rect(135,340,196,52,0,black);
            p.scaled(233,366,energy(r),52,26,rgb(r.ink));
        }
    }
    if(r.demo&&(!reuse||(r.face==SummerFace&&reuse->ink!=r.ink)))p.label(233,r.face==SummerFace?404:65,"演示",18,amber);
}
} // namespace dial
