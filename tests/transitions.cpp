// Replay the normal panel windows and a forced full-frame control in lockstep.
#include "ui.hpp"
#include <fstream>
#include <cassert>
#include <vector>
#include <cstdio>
#include <cstdint>
using namespace dial;
struct ScreenPair {
    Ui ui;
    Movie::Memory ram{};
    uint16_t plate[466*466]{},buf[2][466*466]{},lcd[466*466]{};
    int active=0;
    void draw(int64_t t,bool force){
        panel::Damage d;
        bool full=false;
        auto dst=buf[active^1];
        if(!ui.render(dst,buf[active],t,force,d,full))return;
        d.rectangles(full,ui.hud(),[&](int x,int y,int w,int h){
            for(int j=y;j<y+h;j++){
                for(int k=x;k<x+w;k++){
                    int id=panel::panelY(j,1,ui.hud())*466+k;
                    if(ui.compactFrame()){
                        auto src=reinterpret_cast<const uint32_t*>(dst);
                        auto q=panel::sampleMovieQuad(src+j/2*panel::pitch+k/2);
                        lcd[id]=j&1?(k&1?q.br:q.bl):(k&1?q.tr:q.tl);
                    }else lcd[id]=dst[j*466+k];
                }
            }
        });
        active^=1;
    }
};
static ScreenPair a,b;
int main(){
    std::ifstream f("main/movies.bin",std::ios::binary),g("main/idle83.bin",std::ios::binary);
    std::vector<uint8_t> boot(std::istreambuf_iterator<char>(f),{}),bank(std::istreambuf_iterator<char>(g),{});
    Snapshot s{};
    for(auto *screen:{&a,&b}){
        assert(screen->ui.mount(bank.data(),bank.size(),2));
        screen->ui.begin(s,0,boot.data(),&screen->ram,screen->plate);
    }
    int64_t t=0;
    for(int i=0;i<1050;i++){
        t+=i<235?16667:i%57==3?210000:i%17==4?45500:8000+(i*16127)%12913;
        if(i==211||i==400||i==702){s.stage=Stage::Live;s.drive.gear='P';s.drive.speed=0;s.drive.exactZero=true;}
        if(i==217||i==431||i==744)s={};
        for(auto *c:{&a,&b}){
            c->ui.update(s,t);
            auto tap=c->ui.page();
            if(i==204||i==207||(i>244&&i%53==19))tap.swipe=(i%4)?1:-1;
            else if(i%139==115)tap.key=SideKey::Hud;
            else if(i%163==27){tap.drag=Drag::Light;tap.released=true;tap.lift=i%2?142:-142;}
            if(tap.swipe||tap.drag!=Drag::None||tap.key!=SideKey::None)c->ui.handle(tap);
            c->draw(t,c==&b);
        }
        for(int y=0;y<466;y++){
            const int dy=2*y-465;
            for(int x=0;x<466;x++){
                const int dx=2*x-465;
                if(dx*dx+dy*dy<=466*466&&a.lcd[y*466+x]!=b.lcd[y*466+x]){
                    printf("FAILED tick=%d t=%lld x=%d y=%d clip=%d HUD=%d\n",i,(long long)t,x,y,a.ui.idleClip(),a.ui.hud());
                    return 1;
                }
            }
        }
    }
    puts("PASS 1050 partial vs forced-full frames across fade, brightness, HUD, skipped frames, bidirectional swipes and mid-fade reconnect");
}
