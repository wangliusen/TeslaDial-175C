// Exercise the exact firmware renderer, panel clipping, DMA byte order and gesture handling.
#include "ui.hpp"
#include "pointer.hpp"
#include "frame_clock.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
#include <algorithm>
#include <numeric>
#include <map>
#include <string>
#include <cmath>
using namespace dial;
using namespace std;
static vector<uint8_t> movie;
constexpr int pixelCount=466*466;
static uint16_t surface[2][pixelCount],plate[pixelCount],lcd[pixelCount];
static Movie::Memory ram;
static uint32_t dma[466*12/2];
static map<string,vector<int>> pixels;
static uint64_t draws=0;
static Ui ui;
static Snapshot car;
static int frame=0;
static int64_t us=0;
static void save(string name){
    ofstream out(name+".raw",ios::binary);out.write((char*)lcd,sizeof(lcd));
}
static uint16_t moviePixel(const uint32_t *surface,int x,int y){
    const int dx=x%2,dy=y%2;
    const auto *p=surface+(y/2)*Movie::pitch+(x/2);
    auto component=[&](int shift,int step){
        const int lookup[4]={1,5,7,3};
        const int threshold=lookup[dy*2+dx]/(8/step);
        int sum=0;
        for(int j=0;j<=dy;++j)for(int i=0;i<=dx;++i)
            sum+=int((p[j*Movie::pitch+i]>>shift)&1023);
        return (sum/((1+dx)*(1+dy))+threshold)/step;
    };
    return uint16_t((component(20,8)<<11)|(component(10,4)<<5)|component(0,8));
}
static void draw(string label="",int64_t advance=16667){
    us+=advance;
    ui.update(car,us);
    auto *back=surface[(frame+1)%2],*old=surface[frame%2];
    panel::Damage damage{};
    bool full=false;
    if(!ui.render(back,old,us,false,damage,full))return;
    ++frame;++draws;
    int moved=0;
    int lastTop=-1;
    damage.rectangles(full,ui.hud(),[&](int x,int y,int w,int h){
        const int top=panel::panelY(y,h,ui.hud());
        assert(top>=lastTop&&top+h<=466&&x>=0&&x+w<=466&&x>=0&&top>=0);
        lastTop=top;
        assert(!((x|y|w|h)&1)&&w*h<=466*12&&w>0&&h>0);
        if(ui.compactFrame())panel::packMovie(dma,back,x,y,w,h,ui.hud());
        else assert(w==panel::pack(dma,back,y,h,x,x+w,ui.hud()));
        moved+=w*h;
        for(int j=0;j<h;j++)for(int k=0;k<w;k++){
            auto c=reinterpret_cast<uint16_t*>(dma)[j*w+k];
            lcd[(top+j)*466+x+k]=uint16_t((c<<8)|(c>>8));
        }
    });
    if(!label.empty())pixels[label].push_back(moved);
    if(!ui.transitioning()&&(label=="basic"||label=="summer"||label=="matrix"||label=="rainbow"||label=="demo"||label=="scaled"||label=="speed-ink")){
        static uint16_t ref[pixelCount],base[pixelCount];static unsigned baseKey=~0u;
        Paint expected(ref,466);
        drawFace(expected,ui.reading(),base,baseKey);
        if(memcmp(ref,back,sizeof ref)){
            for(int j=0;j<pixelCount;j++)if(ref[j]!=back[j]){
                printf("cache error %s speed %d (%d,%d) %x vs %x\n",label.c_str(),ui.reading().speed,j%466,j/466,ref[j],back[j]);abort();
            }
        }
    }
    for(int y=0;y<466;y++){
        int inset=panel::crop.x[y];
        for(int x=inset;x<466-inset;x++){
            auto value=lcd[(ui.hud()?465-y:y)*466+x];
            if(!ui.video()||ui.transitioning()){if(value!=back[y*466+x]){printf("stale pixel %d,%d us=%lld\n",x,y,(long long)us);abort();}}
            else if(ui.idleClip()>0){assert(!ui.compactFrame());}
            else if(ui.compactFrame()||y<30||y>=74){
                if(value!=moviePixel(ram.picture,x,y)){printf("stale movie pixel %d,%d at %lld us\n",x,y,(long long)us);abort();}
            }
        }
    }
}
static Request action(int x,int y,bool held=false,int swipe=0,SideKey key=SideKey::None){
    auto tap=ui.page();tap.point={x,y};tap.key=key;tap.held=held;tap.swipe=swipe;
    auto a=ui.handle(tap);draw();return a;
}
static void pwr(){action(0,0,false,0,SideKey::Power);}
static void hud(){action(0,0,false,0,SideKey::Hud);}
static void finger(int x,int y,int endx,int endy,bool hold=false){
    Pointer t;Tap out{};
    t.show(ui.page());t.press(x,y,0);
    t.press(endx,endy,hold?701:100);
    if(t.preview(out))ui.handle(out);
    if(t.release(out))ui.handle(out);
    draw();
}
static void run(){
    Layout87 legacy;
    legacy.schema=0x54443801;
    legacy.face[0]=ui.layout.face[0];legacy.face[1]=ui.layout.face[1];
    legacy.face[1].scale=67;legacy.face[0].swatches[4]=0xff2200;
    legacy.selected=1;legacy.hud=1;legacy.percent=1;legacy.light=72;
    Layout migrated;
    assert(migrated.import87(legacy)&&migrated.valid()&&migrated.face[1].scale==67&&
           migrated.selected==1&&migrated.light==72&&migrated.hud&&migrated.percent&&
           migrated.face[0].swatches[4]==0xff2200&&migrated.face[2].swatches[0]==0xffef21);
    legacy.selected=2;assert(!migrated.import87(legacy));migrated.selected=3;assert(!migrated.valid());
    ui.begin(car,0,movie.data(),&ram,plate);
    draw("",0);
    assert(ui.idleClip()==0 && ui.compactFrame() && !ui.transitioning());
    car.stage=Stage::Live;car.drive={};car.drive.gear='P';car.drive.speed=0;car.drive.exactZero=true;
    car.known=car.hasKey=true;car.battery.km=318;car.battery.soc=76;
    draw("fade");assert(ui.isLiveDial()&&ui.transitioning());
    for(int i=1;i<=14;i++){draw("fade");if(i==7)save("fade");}
    assert(!ui.transitioning());
    assert(ui.reading().gear=='P');save("park");
    auto same=frame;
    for(int i=0;i<120;i++)draw();
    assert(same==frame);
    finger(232,366,232,366);assert(ui.layout.percent);
    hud();finger(232,99,232,99);assert(!ui.layout.percent);
    finger(204,132,204,285);assert(ui.brightness()==60);hud();draw("",1500000);
    finger(233,200,233,200,true);assert(ui.screen()==Screen::Colors);save("custom");
    finger(98,302,80,302);assert(ui.layout.face[0].scale==50);
    finger(80,302,386,302);assert(ui.layout.face[0].scale==100);
    finger(113,204,113,204,true);assert(ui.screen()==Screen::Picker);
    finger(143,303,242,303);finger(160,157,300,225);save("picker");
    action(310,373);assert(ui.screen()==Screen::Colors);
    action(413,204);action(233,374);
    for(int i=0;i<720;i++)draw("rainbow");
    action(233,170,true);action(53,204);action(230,373);
    pwr();assert(ui.screen()==Screen::Menu);save("settings");
    action(220,170);assert(ui.demo());draw("",3400000);save("demo");
    for(int i=0;i<330;i++)draw("demo");
    car.drive.gear='D';car.drive.speed=8;car.drive.exactZero=false;draw();assert(!ui.demo()&&ui.onDial());
    for(int round=0;round<FaceCount;round++){
        assert(ui.face()==round);
        const char *name=round==MatrixFace?"matrix":round?"summer":"basic";
        draw("",300000);
        for(int v=0;v<=280;v++){
            car.drive.speed=v;
            draw(name);
            if(v==88)save(string(name)+"88");
            if(v==260)save(string(name)+"260");
        }
        if(round==MatrixFace){
            car.drive.speed=88;car.battery={72,356};draw(name);save("matrix-km");
            finger(233,374,233,374);assert(ui.layout.percent);draw(name,260000);save("matrix-pct");
            hud();draw(name,260000);finger(233,91,233,91);assert(!ui.layout.percent);hud();draw(name,260000);
            car.drive.gear='P';car.drive.speed=0;car.drive.exactZero=true;
            draw();draw(name,260000);save("matrix-P");
            car.drive.gear='D';car.drive.exactZero=false;car.drive.speed=128;draw();draw(name,260000);save("matrix-128");
            for(int v: {14,15,0,missing,100}){car.battery.soc=v;draw(name);}
            for(int km: {0,123,3000,9,1000,missing}){car.battery.km=km;draw(name);}
            car.battery={72,356}; car.drive.speed=missing;draw(name);save("matrix-lost");
            car.drive.speed=88;draw(name);int at=frame;for(int i=0;i<120;i++)draw(name);assert(frame==at);
            finger(233,212,233,212,true);draw("",260000);save("matrix-edit");
            assert(ui.screen()==Screen::Colors);finger(83,302,330,302);
            assert(ui.layout.face[2].scale<100);action(173,204);action(233,370);
            assert(ui.screen()==Screen::Home && ui.layout.face[2].choice==2);
            draw(name,260000);ui.layout.face[2].choice=0;
            puts("PASS matrix P, HUD tap, percent, static frames, charge threshold, size, custom and missing");
        }
        for(int speed:{100,99,10,9,0,missing,8}){
            car.drive.speed=speed;draw(name);
        }
        for(int k=0;k<280;k++){
            ui.layout.face[round].scale=50+k%51;
            car.drive.speed=(k*73)%281;
            draw("scaled");
        }
        ui.layout.face[round].scale=100;
        if(round){
            ui.layout.face[round].choice=6;
            for(int v=0;v<=200;v++){car.drive.speed=v;draw("speed-ink");}
        }
        finger(330,233,120,230);assert(ui.face()==(round+1)%FaceCount);
    }
    car.drive.speed=33;car.predictedDigit=35;draw();assert(ui.reading().speed==35);
    car.stage=Stage::Retry;draw();assert(ui.reading().speed==missing&&!ui.video());
    car={};draw();assert(ui.video());
    for(int i=0;i<1160;i++){draw("standby");if(i==28)save("wait");}
    pwr();action(232,261);assert(ui.wantsPhone());
    ui.phoneReady(PhoneCode{});draw();save("phone");
    action(150,354);assert(ui.screen()==Screen::Vin);save("vin");
    action(120,126);
    for(int i=0;i<17;i++)action(96,187);
    action(305,359);assert(ui.screen()==Screen::Confirm);save("confirm");
    auto req=action(232,270);assert(req.op==Op::Pair&&validVIN(req.vin));
    car.stage=Stage::Card;draw();assert(ui.screen()==Screen::Progress);
    car.stage=Stage::Live;car.hasKey=car.known=true;car.drive.gear='P';car.drive.speed=0;car.drive.exactZero=true;
    draw();assert(ui.screen()==Screen::Done);
    action(231,272);pwr();action(230,260);assert(ui.screen()==Screen::Link);
    assert(action(232,353).op==Op::None);assert(ui.screen()==Screen::Forget);
    assert(action(232,278).op==Op::None);assert(ui.screen()==Screen::Link);
    pwr();car={};draw();pwr();action(232,260);
    ui.phoneReady(PhoneCode{});ui.phoneReceived();ui.offerVin("5YJS0000000123456");draw();
    assert(ui.screen()==Screen::Confirm);
    pwr();assert(!ui.wantsPhone());
    // No paired vehicle: exercise direct standby and immediate live preemption.
    ui=Ui{};frame=0;us=0;car={};ui.begin(car,us,movie.data(),&ram,plate);
    for(int i=0;i<249;i++){
        if(i==24||i==125||i==231||i==243){
            auto tap=ui.page();tap.key=SideKey::Hud;ui.handle(tap);
        }
        if(i==65||i==232){
            auto tap=ui.page();tap.drag=Drag::Light;tap.lift=-85;tap.released=true;ui.handle(tap);
        }
        if(i==15||i==50){
            auto swipe=ui.page();swipe.swipe=1;
            ui.handle(swipe);
            assert(ui.idleClip()==0&&ui.face()==0&&!ui.mediaReady());
        }
        draw();
    }
    for(int i=0;i<98;i++)draw();
    assert(ui.video());car.stage=Stage::Live;car.drive.gear='D';car.drive.speed=0;draw();assert(!ui.video()&&ui.reading().speed==0);
    finger(334,223,112,221);assert(ui.face()==1);
    for(int i=0;i<2;++i){
        action(233,200,true);action(53,204,true);
        assert(ui.screen()==Screen::Picker);
        for(int h=0;h<=290;h+=5){
            auto drag=ui.page();drag.point={88+h,303};drag.drag=Drag::Hue;ui.handle(drag);draw("hue");
            drag.point={88+h,136+h%129};drag.drag=Drag::Square;ui.handle(drag);draw("picker");
        }
        action(i?310:160,373);action(233,374);assert(ui.onDial());
        car.drive.speed=9+i;draw("summer");
    }
}
static void animations(const char *path){
    ifstream source(path,ios::binary);
    vector<uint8_t> bytes(istreambuf_iterator<char>(source),{});
    assert(bytes.size()==Idle83::length);
    ui=Ui{};frame=0;us=0;car={};
    assert(!ui.mount(bytes.data(),bytes.size()-1));
    bytes.back()^=1;bytes[1500]^=1;
    assert(!ui.mount(bytes.data(),bytes.size()));
    bytes.back()^=1;bytes[1500]^=1;
    // An already-live link must not replace the very first standby transfer.
    for(int choice:{0,1,2})for(int speed:{missing,0,88}){
        ui=Ui{};frame=0;us=0;car={};car.stage=Stage::Live;
        car.drive.gear=speed==missing?'P':'D';car.drive.speed=speed;
        assert(ui.mount(bytes.data(),bytes.size(),choice));
        ui.begin(car,0,movie.data(),&ram,plate);draw("",0);
        assert(frame==1&&ui.idleClip()==choice&&ui.page().standby==choice);
        assert(!ui.isLiveDial()&&!ui.transitioning()&&ui.compactFrame()==(choice==0));
        int lit=0;
        for(int y=0;y<466;y++)for(int x=0;x<466;x++)
            if((2*x-465)*(2*x-465)+(2*y-465)*(2*y-465)<466*466&&lcd[y*466+x])++lit;
        assert(lit>100);
        if(speed==missing)printf("PASS first transfer standby=%d lit=%d px\n",choice,lit);
        draw();assert(ui.isLiveDial()&&ui.transitioning()&&ui.idleClip()<0);
        draw("",219999);assert(ui.transitioning());
        draw("",1);assert(ui.isLiveDial()&&!ui.transitioning());
    }
    puts("PASS immediate P, valid zero and 88 km/h at startup for each of three saved choices");
    ui=Ui{};frame=0;us=0;car={};
    assert(ui.mount(bytes.data(),bytes.size())&&ui.selectedAnimation()==0);
    assert(Ui::fromStored(0)==0&&Ui::fromStored(1)==0&&Ui::fromStored(2)==1&&Ui::fromStored(3)==2);
    ui.begin(car,0,movie.data(),&ram,plate);
    for(int i=0;i<=240;i++)draw();
    assert(ui.idleClip()==0&&ui.compactFrame());
    auto left=[](){finger(343,230,120,231);};
    auto right=[](){finger(120,230,343,231);};
    // A connection, energy data or gear without speed cannot open the live face.
    car.stage=Stage::Live;car.battery.km=318;draw();
    assert(ui.idleClip()==0&&!ui.isLiveDial());
    car.drive.gear='D';draw();assert(ui.idleClip()==0&&!ui.isLiveDial());
    car.drive.gear='-';car.drive.speed=0;draw();
    assert(ui.isLiveDial()&&ui.transitioning()&&ui.reading().speed==0);
    draw("",220000);assert(!ui.transitioning());
    car={};draw();assert(ui.idleClip()==0&&ui.transitioning());
    draw("",220000);assert(ui.compactFrame());
    car.stage=Stage::Live;car.drive.gear='P';draw();
    assert(ui.isLiveDial()&&ui.reading().gear=='P'&&ui.transitioning());
    draw("",220000);car={};draw();draw("",220000);
    assert(ui.idleClip()==0&&ui.compactFrame());
    puts("PASS standby until a live P or speed, including 0 km/h and P without speed");
    const auto layout=ui.layout;
    static uint16_t a[pixelCount],b[pixelCount],ref[pixelCount];
    Idle83 full;
    assert(full.attach(bytes.data(),bytes.size()));
    int counts[]={0,480,224};
    for(int clip:{1,2}){
        left();
        assert(ui.idleClip()==clip&&ui.face()==0&&ui.saveAnimation&&!ui.save);
        assert(ui.transitioning()&&ui.storedAnimation()==clip+1);
        full.start(us,a,b);
        string name=vector<string>{"","orbit","star"}[clip];
        ofstream stream;
        if(getenv("TD_FRAMES"))stream.open(name+".rgb565",ios::binary);
        for(int i=0;i<counts[clip]+7;i++){
            if(i)draw(name);
            assert(ui.mediaReady()&&ui.idleClip()==clip);
            panel::Damage dirty{};
            assert(full.paint(clip,us,ref,dirty,true,true));
            if(i<14){
                assert(ui.transitioning());
                for(int y=0;y<466;y++){
                    const int l=panel::crop.x[y];
                    for(int x=l;x<466-l;x++){
                        int j=y*466+x;
                        assert(lcd[j]==Movie::mix(ref[j],ram.from[j],Movie::opacity(i*16667,220000)));
                    }
                }
            }else for(int y=0;y<466;y++){
                assert(!ui.transitioning());
                int l=panel::crop.x[y];
                assert(memcmp(lcd+y*466+l,ref+y*466+l,(466-2*l)*2)==0);
            }
            if(i==0||i==22||i==71||i==117||i==175)save(name+to_string(i));
            if(i<counts[clip]&&stream.is_open())stream.write((char*)ref,sizeof ref);
        }
    }
    left();assert(ui.idleClip()==0&&ui.layout==layout);
    for(int clip:{2,1,0,2,1}){
        right();assert(ui.idleClip()==clip&&ui.layout==layout);
    }
    hud();finger(204,132,204,285);assert(ui.brightness()==60&&ui.hud());
    draw("",1500000);hud();assert(!ui.hud()&&ui.idleClip()==1);
    left();auto pending=ui.page();pending.swipe=1;
    car.stage=Stage::Live;car.drive.gear='P';car.drive.speed=0;car.drive.exactZero=true;
    draw();ui.handle(pending);draw();
    assert(!ui.video()&&ui.face()==0&&ui.reading().gear=='P');
    left();assert(ui.face()==1&&ui.selectedAnimation()==2);draw("summer");
    car.drive.speed=60;car.drive.gear='D';car.drive.exactZero=false;draw("summer");
    car.stage=Stage::Retry;draw();left();assert(!ui.video()&&ui.face()==1);
    car={};draw();assert(ui.idleClip()==2);
    pwr();action(220,170);assert(ui.demo());left();assert(ui.face()==MatrixFace&&ui.selectedAnimation()==2);left();assert(ui.face()==0);right();assert(ui.face()==MatrixFace);
    pwr();action(220,170);assert(ui.idleClip()==2&&ui.face()==1);
    car.stage=Stage::Live;car.drive.gear='P';car.drive.speed=0;draw("summer");
    puts("PASS all 464 native frames + midpoints, both swipe directions, wraps, bad media, demo, HUD, reconnect and driving loss");
}
int main(int argc,char **argv){
    FrameClock clock{0};
    int due=0;
    for(int64_t t=0;t<60000000;t+=1000) {
        due+=clock.consume(t);
        assert(clock.waitMs(t)>=1&&clock.waitMs(t)<=18);
    }
    assert(due==3600 && clock.next==60000000);
    assert(clock.consume(60000000) && clock.waitMs(60017000)==1);
    assert(clock.consume(60018000) && clock.next==60033333);
    assert(clock.consume(62000000) && clock.waitMs(62000001)==17);
    puts("PASS 3600 scheduled ticks in 60 simulated seconds with early events, 17 ms overrun and suspend");
    assert(argc==3);
    ifstream f(argv[1],ios::binary);
    movie.assign(istreambuf_iterator<char>(f),{});
    assert(movie.size()>1000);
    {
        static Movie::Memory stage;
        Movie clip;clip.file=movie.data();clip.ram=&stage;clip.begin(0);
        panel::Damage d{};clip.advance(0,d);
        static uint32_t ref[Movie::area];
        memcpy(ref,stage.picture,sizeof ref);
        for(int i=1;i<=570;++i)clip.advance((i*1000000LL+30)/60,d);
        assert(!memcmp(ref,stage.picture,sizeof ref));
    }
    puts("PASS exact standby loop, interpolated RGB565 output");
    run();
    animations(argv[2]);
    for(auto &[k,v]:pixels){
        sort(v.begin(),v.end());int n=v.size();
        printf("%-10s n=%d mean=%ld p50=%d p95=%d max=%d pix\n",k.c_str(),n,accumulate(v.begin(),v.end(),0L)/n,v[n/2],v[n*95/100],v.back());
    }
    printf("PASS %llu frames, masks + HUD, parking, demo override, lost signal, pairing consent, color and slide\n",(unsigned long long)draws);
}
