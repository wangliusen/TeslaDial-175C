#pragma once
#include "model.hpp"
#include "paint.hpp"
#include "movie.hpp"
#include "idle83.hpp"
#include "side_keys.hpp"
#include "phone.hpp"
#include <string>

namespace dial {
enum class Screen : uint8_t {Home,Menu,Colors,Picker,Phone,Vin,Confirm,Progress,Link,Forget,Done};
enum class Drag : uint8_t {None,Light,Size,Hue,Square};
struct Point{int x=0,y=0;};
struct Tap {
    Point point{};
    Screen page{};
    int face=0;
    bool demo=false,hud=false,onDial=false;
    int swipe=0,lift=0;
    SideKey key=SideKey::None;
    bool held=false;
    uint32_t powerInfo=0;
    Drag drag=Drag::None;
    bool released=false,cancelled=false;
    int standby=-1;
    bool matches(const Tap& other) const{
        return page==other.page&&face==other.face&&demo==other.demo&&hud==other.hud&&standby==other.standby;
    }
};
struct Style{
    uint32_t swatches[6]{};
    uint8_t choice=0,scale=100;
    bool operator==(const Style&)const=default;
};
struct Layout{
    uint32_t schema=0x54443801;
    Style face[2]={{{0xb197ff,0xffffff,0x85d4ff,0x69edb4,0xffcb72,0xff8c81},1,100},
                   {{0xff7809,0xefeff3,0x168eff,0x1ce7a2,0xff539f,0xaa65ff},0,100}};
    uint8_t selected=0,percent=0,hud=0,light=100;
    bool valid()const;
    bool operator==(const Layout&)const=default;
};
struct Picker{
    int h=0,s=0,d=0;
    void from(unsigned hex);
    unsigned ink() const;
    static unsigned shade(int h,int x,int y);
};
uint32_t readable(uint32_t ink);
uint32_t accent(const Style &style,bool summer,int speed,int64_t ms);
struct Reading80 {
    int speed=missing,energy=missing;
    char gear='-';
    bool percent=false,summer=false,demo=false;
    int size=100;
    unsigned ink=0xffffff;
    bool operator==(const Reading80&) const=default;
};
void drawFace(Paint &p,const Reading80 &r,uint16_t *plate,unsigned &plateKey,const Reading80 *reuse=nullptr);
void drawSample(Paint &p,const Reading80 &r,int cy,int size);
int swatchAt(Point pt);
class Ui{
    Screen page_=Screen::Home;
    bool demo_=false,driveGuard=false,needPaint=true,phoneVin=false;
    int64_t now_=0,elapsed=0,updated=0,scanEnd=0,meterEnd=0,waitUntil=0,tipEnd=0;
    int lastMeter=-1,brightnessOrigin=-1,tab=1,activeSlot=0;
    bool firstStandby=true,fading=false,waiting=false;
    const char *tip=nullptr;
    std::string vin;
    PhoneStage phoneStage=PhoneStage::Start;
    PhoneCode qr{};
    Snapshot car{};
    bool shownDrive=false;
    bool hasReading()const{
        return car.stage==Stage::Live&&(car.drive.gear=='P'||(car.drive.speed>=0&&car.drive.speed<=999));
    }
    bool awaitingReading()const{return !hasReading()&&!(driveGuard&&shownDrive);}
    Layout restore{};
    Picker picker;
    unsigned plateKey=~0u;
    uint16_t *plate=nullptr;
    Movie player;
    Idle83 extra;
    uint8_t animation=0;
    struct Scene {
        int kind=-1;
        Screen page=Screen::Home;
        bool summer=false,demo=false,parked=false,percent=false,hud=false,lost=false;
        bool operator==(const Scene&)const=default;
    } lastScene;
    int64_t fadeStart=0;
    static constexpr int64_t fadeDuration=220000;
    int noticeSecond=-1;
    Reading80 previous{};
    struct Cached {
        uint16_t *pixels=nullptr;
        Reading80 reading{};
        bool intact=false;
    } cache[2];
    bool clean=false,haveTarget=false,compact=false;
    Reading80 fadeReading{};

    void go(Screen page);
    void toast(const char *text);
    void openVin();
    void leaveDemo();
    void drawSheet(Paint &p,const Reading80 &r);
    void drawMeter(Paint &p);
    Request activate(Point pt);
    bool allowDemo()const;
    int seconds()const;
  public:
    Layout layout{};
    bool save=false,saveAnimation=false;
    bool mount(const void *src,size_t n,uint8_t choice=0){
        animation=0;
        if(!extra.attach(src,n))return false;
        animation=choice<3?choice:0;
        return true;
    }
    // Keep stable on-device ids across upgrades. Retired id 1 becomes camera.
    static constexpr uint8_t fromStored(uint8_t v){return v==2?1:v==3?2:0;}
    uint8_t storedAnimation()const{return animation?animation+1:0;}
    bool transitioning()const{return fading;}
    uint8_t selectedAnimation()const{return animation;}
    int idleClip()const{return video()?int(animation):-1;}
    bool mediaReady()const{return extra.ready();}
    void begin(const Snapshot &s,int64_t us,const uint8_t *data,Movie::Memory *mem,uint16_t *background);
    Screen screen() const{return page_;}
    int face()const{return layout.selected;}
    bool demo()const{return demo_;}
    bool onDial()const{return page_==Screen::Home;}
    bool hud()const{return onDial()&&layout.hud;}
    bool drivingScreen()const{return driveGuard;}
    int brightness()const{return layout.light;}
    bool compactFrame() const {return compact;}
    bool video()const{return onDial()&&!demo_&&(firstStandby||awaitingReading());}
    bool isLiveDial()const{return onDial()&&!firstStandby&&!demo_&&hasReading();}
    Tap page()const{
        Tap tap{{},page_,face(),demo_,hud(),onDial()};
        if(video())tap.standby=animation;
        return tap;
    }
    bool wantsPhone()const;
    void phoneReady(const PhoneCode &code);
    void phoneConnected(bool connected);
    void phoneReceived();
    void phoneFailed();
    void offerVin(const char *v);
    void update(const Snapshot &s,int64_t us);
    Request handle(const Tap &tap);
    Reading80 reading()const;
    bool render(uint16_t *buf,const uint16_t *prior,int64_t us,bool force,panel::Damage &damage,bool &full);
    void queueFailed(){waiting=false;go(Screen::Menu);toast("请求失败");}
    const Layout &saved()const{return demo_?restore:layout;}
};
} // namespace dial
