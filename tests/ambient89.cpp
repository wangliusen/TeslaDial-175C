// Test the production reader and UI with a synthetic I2C bus + a repeatable light trace.
#include "veml7700.hpp"
#include "pointer.hpp"
#include <cassert>
#include <cstdlib>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <vector>
#include <string>
using namespace dial;
using namespace dial::ambient;
struct Bus {
    bool seen=true, broken=false, unwritable=false;
    int reads=0,writes=0;
    uint16_t chip=0xc481,power=1,config=1,raw=120;
    bool probe(){return seen;}
    bool read(uint8_t reg,uint16_t &v){
        ++reads;
        if(broken)return false;
        assert(reg==7||reg==3||reg==0||reg==4);
        v=reg==7?chip:reg==3?power:reg==0?config:raw;
        return true;
    }
    bool write(uint8_t reg,uint16_t v){
        ++writes;
        assert(reg==3||reg==0);
        if(unwritable)return false;
        if(reg==3)power=v;else config=v;
        return true;
    }
};
static void reader(){
    Veml7700 als;
    Bus b;
    b.seen=false;
    assert(als.poll(b,0)<0&&als.errors==1&&!b.reads&&!b.writes);
    b.seen=true;b.chip=0x1111;
    assert(als.poll(b,4999)<0&&!b.reads);
    assert(als.poll(b,5000)<0&&als.errors==2&&!b.writes);
    b.chip=0xc481;b.unwritable=true;
    assert(als.poll(b,10000)<0&&als.errors==3&&b.config==1);
    b.unwritable=false;
    assert(als.poll(b,15000)<0&&b.config==0x1000&&b.power==0);
    assert(als.poll(b,15269)<0);
    assert(als.poll(b,15270)==645&&als.poll(b,15470)==645&&als.poll(b,15670)==645);
    assert(b.config==0&&als.poll(b,15939)<0);
    b.raw=960;
    assert(als.poll(b,15940)==645);
    b.raw=0;
    assert(als.poll(b,16140)==0);
    b.raw=65535;
    assert(als.poll(b,16340)>30000&&b.config==0x1000);
    assert(als.poll(b,16610)==352316);
    b.config=1;
    assert(als.poll(b,16810)<0);
    b.broken=true;
    assert(als.poll(b,17010)<0&&als.poll(b,17210)<0&&als.errors==6);
    b.broken=false;b.raw=1000;
    assert(als.poll(b,22209)<0&&als.poll(b,22210)<0&&als.poll(b,22480)==5376);
    puts("PASS sensor ID guard, retry, readback, power reset, 1/8 and x1 range changes, dark and saturation");
}
static void control(){
    int prior=0;
    for(int x=0;x<=352316;++x){
        const int v=curve(x);
        assert(v>=prior&&v<=100&&v>=8);
        prior=v;
    }
    assert(curve(300)==28&&curve(700)==38&&curve(5000)==72);
    for(int manual=1;manual<=100;manual++)for(int ref=8;ref<=100;ref++){
        Control c;
        const auto key=uint16_t(ref*256+manual);
        c.restore(key,manual);
        assert(c.preference(manual)==key);
        int last=0;
        for(int x=0;x<=31000;x+=50){
            Control temp=c;
            temp.update(0,x,manual,false,true);
            int v=temp.value(manual);
            assert(v>=1&&v<=100&&v>=last);
            if(curve(x)==ref)assert(v==manual);
            last=v;
        }
    }
    Control c;
    c.restore(65535,74);assert(!c.preference(74));
    c.restore(38*256+75,74);assert(!c.preference(74));
    c.update(0,-1,73,false,true);assert(c.value(73)==73);
    c.update(100,700,73,false,true);assert(c.value(73)==38);
    auto run=[&](int start,int stop,int input) {
        for(int ms=start;ms<=stop;ms+=10){
            int old=c.value(73);
            c.update(ms,ms%200?-1:input,73,false,false);
            assert(std::abs(c.value(73)-old)<=1);
        }
    };
    run(110,2000,700);
    run(2010,2200,300000);run(2210,3000,700);
    run(3010,3400,0);run(3410,4200,700);
    assert(c.value(73)==38);
    for(int t=4400;t<=6400;t+=200)c.update(t,(t%400)?680:730,73,false,false);
    assert(c.value(73)==38);
    run(6410,9200,31000);assert(c.value(73)==100);
    run(9210,14600,0);assert(c.value(73)==8);
    run(14610,19000,-1);assert(!c.online(19000)&&c.value(73)==8);
    run(19010,22500,5000);assert(c.online(22500)&&c.value(73)==72);
    puts("PASS monotone curves for 9300 manual settings, transient light, jitter, slew, stale hold and recovery");
}
static void swipe(Ui &u,int amount,bool cancel=false){
    Pointer touch;Tap t{};
    touch.show(u.page());touch.press(233,233,0);touch.press(233,233-amount,50);
    int before=u.brightness(),saved=u.saved().light;
    assert(touch.preview(t)&&t.drag==Drag::Light);
    u.handle(t);
    assert(u.saved().light==saved);
    const int delta=(std::max(0,std::abs(amount)-24)*99+160)/320;
    int expected=std::clamp(before+(amount>0?delta:-delta),1,100);
    assert(u.brightness()==expected);
    if(cancel)touch.cancel();
    assert(touch.release(t));u.handle(t);
    assert(u.brightness()==(cancel?before:expected));
    assert(u.saved().light==(cancel?saved:expected));
    assert(u.save==!cancel&&u.saveLight==!cancel);
    u.save=u.saveLight=false;
}
static void gestures(){
    Snapshot view;
    for(int hud:{0,1})for(int face=0;face<FaceCount;face++){
        Ui u;
        u.layout.hud=hud;u.layout.selected=face;
        u.begin(view,0,nullptr,nullptr,nullptr);
        u.update(view,100000,700);
        assert(u.brightness()==38&&u.layout.light==100);
        swipe(u,-100,true);assert(u.lightPreference()==0);
        swipe(u,100);assert(u.brightness()==62&&u.layout.light==62);
        auto key=u.lightPreference();assert(key==38*256+62);
        for(int t=200;t<=2000;t+=100){
            u.update(view,1000LL*t,0);
            assert(u.brightness()==62);
        }
        for(int t=2100;t<=5100;t+=200)u.update(view,1000LL*t,700);
        assert(u.brightness()==62&&u.lightPreference()==key&&!u.save&&!u.saveLight);
        Ui fresh;
        fresh.layout=u.saved();fresh.restoreLight(key);
        fresh.begin(view,0,nullptr,nullptr,nullptr);fresh.update(view,0,700);
        assert(fresh.brightness()==62);
        for(int t=5300;t<=8000;t+=20)u.update(view,1000LL*t,t%200?-1:5000);
        assert(u.brightness()>62&&u.layout.light==62&&!u.save&&!u.saveLight);
        auto before=u.brightness();
        swipe(u,-100);assert(u.brightness()==before-24);
        for(int t=8200;t<=13000;t+=200)u.update(view,1000LL*t);
        assert(u.ambientLux10()==-1&&u.brightness()==before-24);
        swipe(u,100);assert(u.brightness()==before);
        for(int t=13200;t<=17200;t+=200)u.update(view,1000LL*t,40);
        assert(u.brightness()==before);
        Tap k=u.page();k.key=SideKey::Power;u.handle(k);assert(u.screen()==Screen::Menu);
        swipe(u,-125);assert(u.brightness()==before-31);
        assert(u.layout.hud==hud&&u.layout.selected==face);
    }
    Ui offline;
    offline.begin(view,0,nullptr,nullptr,nullptr);offline.update(view,0);
    swipe(offline,-200);swipe(offline,-210);assert(offline.brightness()==1);
    swipe(offline,200);swipe(offline,210);assert(offline.brightness()==100);
    puts("PASS swipe priority, cancellation, 1-100%, storage, reboot, menu, fallback, all face settings and HUD");
}
static void live(const char* moviePath){
    // Exercise light changes on the actual live renderer, including P -> D.
    std::ifstream src(moviePath,std::ios::binary);
    std::vector<uint8_t> movie((std::istreambuf_iterator<char>(src)),{});
    assert(!movie.empty());
    static Movie::Memory memory{};
    static uint16_t pixels[2][466*466]{},plate[466*466]{};
    for(int face=0;face<FaceCount;face++)for(int flip:{0,1}){
        Ui u;
        u.layout.selected=face;u.layout.hud=flip;
        auto original=u.layout;
        Snapshot car{};
        car.stage=Stage::Live;car.drive.gear='P';car.drive.speed=0;car.drive.exactZero=true;
        u.begin(car,0,movie.data(),&memory,plate);
        int shown=0;
        bool dark=false,day=false;
        for(int i=0;i<600;i++){
            const int64_t us=i*16667LL;
            if(i==50){car.drive.gear='D';car.drive.speed=42;car.drive.exactZero=false;}
            u.update(car,us,i%12?-1:(i<100?700:i<300?30000:0));
            panel::Damage dirty{};bool full=false;
            const bool changed=u.render(pixels[1-shown],pixels[shown],us,false,dirty,full);
            if(changed)shown=1-shown;
            if(i>100)assert(!changed&&u.isLiveDial()&&u.drivingScreen());
            assert(u.saved()==original&&!u.save&&!u.saveAnimation&&!u.saveLight);
            day|=u.brightness()==100;dark|=u.brightness()==8;
        }
        assert(day&&dark&&u.brightness()==8);
        swipe(u,100);assert(u.brightness()==32);
    }
    puts("PASS P to D on all three renderers and HUD, zero extra repaints or save requests during automatic changes");
}
static void replay(const char *path,const char *csv){
    std::ifstream in(path);std::ofstream out(csv);assert(in&&out);
    out<<"ms,als_raw,lux10,auto_base,simulated_panel_percent\n";
    std::string line;std::getline(in,line);
    int start=-1,step=0,rows=0,peak=0,min=101,first=0,last=0;
    Control c;
    while(std::getline(in,line)){
        std::stringstream s(line);std::vector<std::string> f;
        std::string it;while(std::getline(s,it,','))f.push_back(it);
        assert(f.size()==9);
        if(f[1]!="4")continue;
        assert(f[3]=="1"&&f[4]=="100"&&std::stoi(f[2])==rows);
        int at=std::stoi(f[0]),raw=std::stoi(f[5]);
        if(start<0)start=at;
        at-=start;
        int lux10=Veml7700::decilux(raw,0);
        assert(std::abs(lux10*.1-std::stod(f[7]))<.051);
        while(step<at){c.update(step,-1,100,false,false);step+=17;}
        c.update(at,lux10,100,false,rows==0);
        int b=c.value(100);
        if(rows==0)first=b;
        if(at<14000)assert(b==first);
        last=b;min=std::min(min,b);peak=std::max(peak,b);
        out<<at<<','<<raw<<','<<lux10<<','<<c.nominal()<<','<<b<<'\n';
        ++rows;
    }
    out.flush();
    assert(rows==220&&min<first&&peak>first&&last<first&&peak<70);
    std::printf("PASS ALS replay n=%d, simulated panel first=%d min=%d peak=%d last=%d\n",rows,first,min,peak,last);
}
int main(int argc,char **argv){
    assert(argc==4);
    reader();control();gestures();live(argv[3]);replay(argv[1],argv[2]);
}
