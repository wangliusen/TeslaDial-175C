#include "ui.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace dial {
using std::abs;
using std::string;
namespace {
bool inside(int n,int a,int b){return n>=a&&n<=b;}
int percent(int value,int start,int span){return std::clamp(((value-start)*100+span/2)/span,0,100);}
bool fullPark(const Snapshot& s){return s.stage==Stage::Live&&s.drive.gear=='P'&&s.drive.speed==0&&s.drive.exactZero;}
}
bool Layout::import87(const Layout87 &old){
    if(old.schema!=0x54443801||old.selected>SummerFace)return false;
    Layout v;
    v.face[0]=old.face[0];v.face[1]=old.face[1];
    v.selected=old.selected;v.percent=old.percent;v.hud=old.hud;v.light=old.light;
    if(!v.valid())return false;
    *this=v;
    return true;
}
bool Layout::valid()const{
    if(schema!=0x54443802||selected>=FaceCount||percent>1||hud>1||light<1||light>100)return false;
    for(auto& f:face){
        if(f.choice>6||f.scale<50||f.scale>100)return false;
        for(auto c:f.swatches)if(c>0xffffff)return false;
    }
    return true;
}
int swatchAt(Point p){
    for(int i=0;i<7;i++){
        const int dx=p.x-(53+60*i),dy=p.y-204;
        if(dx*dx+dy*dy<=28*28)return i;
    }
    return -1;
}
void Ui::begin(const Snapshot &s,int64_t us,const uint8_t *data,Movie::Memory *mem,uint16_t *background){
    updated=now_=us/1000;car=s;
    player.file=data;player.ram=mem;plate=background;
    driveGuard=moving(car);
}
void Ui::go(Screen page){
    if(page_==Screen::Phone)qr={};
    brightnessOrigin=-1;
    meterEnd=0;tip=nullptr;
    page_=page;needPaint=true;noticeSecond=-1;
    if(page==Screen::Home||page==Screen::Menu){vin.clear();phoneVin=false;}
}
void Ui::toast(const char *text){
    tip=text;tipEnd=now_+1450;needPaint=true;
}
bool Ui::allowDemo()const{
    if(driveGuard||car.stage==Stage::Card)return false;
    if(car.stage==Stage::Live)return fullPark(car);
    return car.known||!busy(car.stage);
}
void Ui::leaveDemo(){
    if(!demo_)return;
    const auto light=layout.light;
    layout=restore;layout.light=light;demo_=false;
    go(Screen::Home);
}
bool Ui::wantsPhone()const{
    return page_==Screen::Phone && !car.known && !car.hasKey && !demo_ && !busy(car.stage) &&
           car.stage!=Stage::Live&&phoneStage!=PhoneStage::Failed&&phoneStage!=PhoneStage::Expired;
}
void Ui::openVin(){
    vin.clear();tab=1;phoneVin=false;phoneStage=PhoneStage::Start;scanEnd=now_+120000;
    go(Screen::Phone);
}
void Ui::phoneReady(const PhoneCode &c){
    if(wantsPhone()){qr=c;phoneStage=PhoneStage::Scan;needPaint=true;}
}
void Ui::phoneConnected(bool connected){
    if(!wantsPhone()||phoneStage==PhoneStage::Received)return;
    auto s=connected?PhoneStage::Connected:PhoneStage::Scan;
    if(phoneStage!=s){phoneStage=s;needPaint=true;}
}
void Ui::phoneReceived(){
    if(wantsPhone()){phoneStage=PhoneStage::Received;qr={};needPaint=true;}
}
void Ui::phoneFailed(){
    phoneStage=PhoneStage::Failed;qr={};needPaint=true;
}
void Ui::offerVin(const char *v){
    if(!wantsPhone()||phoneStage!=PhoneStage::Received||!validVIN(v))return;
    vin=v;phoneVin=true;go(Screen::Confirm);
}
int Ui::seconds()const{return int(std::max<int64_t>(0,(scanEnd-now_+999)/1000));}
void Ui::update(const Snapshot &s,int64_t us,int lux10){
    // Present the saved standby once even if the link was ready on the first tick.
    // Normal signal handling resumes on the very next update with no timer.
    firstStandby=lastScene.kind<0;
    now_=us/1000;
    if(lux10>=0)lastLux=lux10;
    light.update(now_,lux10,layout.light,brightnessOrigin>=0,lastScene.kind<0);
    if(demo_&&onDial())elapsed+=now_-updated;
    updated=now_;
    bool changed=car.stage!=s.stage||car.known!=s.known||car.hasKey!=s.hasKey;
    bool report=changed||car.seconds!=s.seconds;
    car=s;
    const bool entered=!driveGuard&&moving(car);
    if(moving(car))driveGuard=true;
    if(fullPark(car)||car.stage==Stage::Empty||(car.known&&(car.stage==Stage::Standby||car.stage==Stage::Sleeping)))driveGuard=false;
    if(!driveGuard)shownDrive=false;
    if(demo_&&!allowDemo())leaveDemo();
    if(entered&&!onDial())go(Screen::Home);
    if(page_==Screen::Phone){
        int left=seconds();
        if(left!=noticeSecond){needPaint=true;noticeSecond=left;}
        if(!left&&phoneStage!=PhoneStage::Received&&phoneStage!=PhoneStage::Expired){
            phoneStage=PhoneStage::Expired;qr={};needPaint=true;
        }
    }
    if(waiting&&(changed||now_>=waitUntil))waiting=false;
    if(page_==Screen::Progress){
        if(report)needPaint=true;
        if(!waiting&&!busy(car.stage))go(car.stage==Stage::Live?Screen::Done:Screen::Link);
    }
    if(page_==Screen::Link&&report)needPaint=true;
    if(tip&&now_>=tipEnd){tip=nullptr;needPaint=true;}
}
Request Ui::handle(const Tap &tap){
    Request request{};
    const bool matches=tap.matches(page());
    if(tap.drag==Drag::Light){
        if(!matches||tap.cancelled){
            brightnessOrigin=-1;meterEnd=0;needPaint=true;
            return {};
        }
        if(brightnessOrigin<0)brightnessOrigin=brightness();
        int pixels=std::max(0,abs(tap.lift)-24);
        int delta=(pixels*99+160)/320;
        lightPreview=std::clamp(brightnessOrigin+(tap.lift<0?-delta:delta),1,100);
        meterEnd=now_+1050;
        if(tap.released){
            brightnessOrigin=-1;
            layout.light=restore.light=uint8_t(lightPreview);
            light.commit(now_,lightPreview);
            save=saveLight=true;
        }
        return {};
    }
    if(tap.key==SideKey::Hud&&matches&&onDial()){
        layout.hud^=1;save|=!demo_;needPaint=true;return {};
    }
    if(onDial()&&matches&&tap.swipe){
        if(tap.standby>=0){
            if(extra.ready()){
                animation=(animation+(tap.swipe>0?1:2))%3;
                saveAnimation=true;
                needPaint=true;
            }
        }else if(demo_||car.stage==Stage::Live){
            layout.selected=(layout.selected+(tap.swipe>0?1:FaceCount-1))%FaceCount;save|=!demo_;needPaint=true;
        }
        return {};
    }
    if(tap.key==SideKey::Power){
        if(onDial())go(Screen::Menu);
        else go(Screen::Home);
        return {};
    }
    if(!matches||tap.key!=SideKey::None)return {};
    Style& st=layout.face[face()];
    const auto [x,y]=tap.point;
    if(tap.drag!=Drag::None){
        if(page_==Screen::Colors&&tap.drag==Drag::Size){
            st.scale=50+(percent(x,80,306)+1)/2;
            save|=tap.released&&!demo_;
        }
        if(page_==Screen::Picker){
            if(tap.drag==Drag::Hue)picker.h=std::clamp((x-88)*360/290,0,359);
            if(tap.drag==Drag::Square){
                picker.s=percent(x,88,290);picker.d=percent(y,136,128);
            }
        }
        needPaint=true;return {};
    }
    if(onDial()){
        if(tap.held){go(Screen::Colors);return {};}
        const bool hit=face()==SummerFace ? abs(x-233)<=112&&abs(y-94)<=42 :
                       face()==MatrixFace ? abs(x-233)<=108&&abs(y-374)<=37 :
                       abs(x-233)<=156&&inside(y,313,437);
        if(hit&&!video()){layout.percent^=1;save|=!demo_;needPaint=true;}
        return {};
    }
    if(page_==Screen::Colors){
        int i=swatchAt(tap.point);
        if(i>=0){
            if(tap.held&&i<6){activeSlot=i;picker.from(readable(st.swatches[i]));go(Screen::Picker);}
            else{st.choice=i;needPaint=true;save|=!demo_;}
        }else if(inside(y,347,407)&&abs(x-233)<103)go(Screen::Home);
        return {};
    }
    if(page_==Screen::Picker){
        if(inside(y,340,405)&&inside(x,94,372)&&abs(x-233)>7){
            if(x>233){st.swatches[activeSlot]=picker.ink();st.choice=activeSlot;save|=!demo_;}
            go(Screen::Colors);
        }
        return {};
    }
    request=activate(tap.point);
    if(request.op!=Op::None){waiting=true;waitUntil=now_+1200;}
    return request;
}
Request Ui::activate(Point pt){
    const auto [x,y]=pt;
    const bool left=x<226,right=x>240;
    const int dx=abs(x-233);
    Request r{};
    if(page_==Screen::Menu){
        if(inside(y,133,209)&&dx<=149){
            if(demo_)leaveDemo();
            else if(allowDemo()){restore=layout;demo_=true;elapsed=0;go(Screen::Home);}
            else toast("停车后可用");
        }else if(inside(y,224,300)&&dx<=149){
            if(driveGuard){toast("停车后可用");return {};}
            if(demo_){toast("请先退出演示");return {};}
            if(car.stage==Stage::Storage||car.stage==Stage::Radio)go(Screen::Link);
            else if(car.hasKey||car.known)go(Screen::Link);
            else if(busy(car.stage))go(Screen::Progress);
            else openVin();
        }else if(inside(y,325,395)&&dx<102)go(Screen::Home);
        return {};
    }
    if(driveGuard){go(Screen::Home);return {};}
    if(page_==Screen::Phone){
        if(inside(y,327,381)&&dx<153){
            if(left)go(Screen::Vin);
            if(right&&(phoneStage==PhoneStage::Expired||phoneStage==PhoneStage::Failed))openVin();
        }else if(inside(y,388,434)&&dx<80)go(Screen::Menu);
        return {};
    }
    if(page_==Screen::Vin){
        if(inside(y,106,151)&&dx<=165){tab=std::clamp((x-68)/110,0,2);needPaint=true;}
        if(inside(y,162,326)&&inside(x,53,412)){
            int slot=(y-162)/55*4+(x-53)/90;
            if(slot<int(std::strlen(keys[tab]))&&vin.size()<17){vin+=keys[tab][slot];needPaint=true;}
        }
        if(inside(y,334,386)&&dx<138){
            if(left&&!vin.empty()){vin.pop_back();needPaint=true;}
            if(right&&validVIN(vin.c_str()))go(Screen::Confirm);
        }
        if(inside(y,390,430)&&dx<76)go(Screen::Menu);
        return {};
    }
    if(dx>157)return {};
    const bool first=inside(y,244,309)&&dx<=142;
    const bool second=inside(y,322,384)&&dx<=126;
    switch(page_){
        case Screen::Confirm:
            if(first&&validVIN(vin.c_str())&&(!car.hasKey||vin==car.vin)&&!car.known&&!busy(car.stage)){
                r.op=Op::Pair;std::memcpy(r.vin,vin.c_str(),18);go(Screen::Progress);
            }else if(second){
                if(car.hasKey)go(Screen::Link);
                else if(phoneVin)openVin();
                else go(Screen::Vin);
            }
            break;
        case Screen::Progress:
            if(second&&!waiting){r.op=Op::Stop;go(Screen::Link);}
            break;
        case Screen::Link:
            if(waiting)break;
            if(first){
                if(busy(car.stage))go(Screen::Progress);
                else if(car.stage==Stage::Live)go(Screen::Home);
                else if(car.hasKey&&car.known){r.op=Op::Retry;go(Screen::Progress);}
                else if(car.hasKey){vin=car.vin;go(Screen::Confirm);}
                else if(car.stage==Stage::Radio||car.stage==Stage::Storage)go(Screen::Menu);
                else openVin();
            }else if(second)go(car.hasKey?Screen::Forget:Screen::Menu);
            break;
        case Screen::Forget:
            if(first)go(Screen::Link);
            else if(second&&car.hasKey){r.op=Op::Forget;go(Screen::Link);}
            break;
        case Screen::Done:if(first||second)go(Screen::Home);break;
        default:break;
    }
    return r;
}
Reading80 Ui::reading()const{
    auto &style=layout.face[face()];
    const bool live=car.stage==Stage::Live;
    char gear=demo_?'D':live?car.drive.gear:'-';
    int speed=demo_?int(std::lround(60-60*std::cos((elapsed%28903)/4600.f))):live?car.dialSpeed():missing;
    bool percent=layout.percent;
    // A partial reply can still be useful. Always display the matching unit
    // and keep the user's preference for when both fields are available.
    if (live && !demo_ && (percent ? car.battery.soc : car.battery.km)<0 &&
                           (percent ? car.battery.km : car.battery.soc)>=0)
        percent=!percent;
    int energy=demo_?(percent?76:318):percent?car.battery.soc:car.battery.km;
    if((page_==Screen::Colors||page_==Screen::Picker)&&!demo_){
        if(gear!='P'&&speed<0){gear='D';speed=68;}
        if(energy<0)energy=layout.percent?76:318;
    }
    // A missing sample is not zero speed. Hold only the speed-linked hue.
    const bool holdHue=onDial()&&driveGuard&&face()!=BasicFace&&style.choice==6&&
                       speed<0&&gear!='P'&&lastScene.kind==2&&lastScene.face==face()&&!lastScene.demo;
    const unsigned color=holdHue?previous.ink:page_==Screen::Picker?picker.ink():accent(style,face()!=BasicFace,gear=='P'?0:speed,now_);
    const bool low=face()==MatrixFace&&!demo_&&live&&car.battery.soc>=0&&car.battery.soc<15;
    return {speed,energy,gear,percent,layout.selected,demo_,style.scale,color,low};
}
} // namespace dial
