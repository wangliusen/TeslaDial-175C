#include "ui.hpp"
#include <cmath>
#include <cstdio>
#include <cstring>
#include <algorithm>
using std::string;
namespace dial {
namespace {
void button(Paint &p,int x,int y,int w,int h,const string &text,uint16_t bg=slab,uint16_t ink=0xffff,int size=24){
    p.rect(x-w/2,y-h/2,w,h,std::min(19,h/2),bg);
    p.label(x,y,text,size,ink);
}
void cursor(Paint &p,int x,int y,int r){
    p.rect(x-r,y-r,r*2,r*2,r,black);
    p.rect(x-r+2,y-r+2,r*2-4,r*2-4,r-2,0xffff);
}
// Reuse the summer backdrop's scratch space while the editor owns the
// screen. RGB backdrop keys use only the low 24 bits. No extra frame buffer.
constexpr unsigned wheelKey=0x01000000, fieldKey=0x02000000;
constexpr int disk=47, fieldWidth=291, fieldHeight=129;
static_assert(disk*disk+fieldWidth*(fieldHeight+1)<466*466);
void prepareWheel(uint16_t *plate,unsigned &key){
    if(key==wheelKey||(key>=fieldKey&&key<fieldKey+360))return;
    Style rainbow;
    rainbow.choice=6;
    for(int y=-23;y<=23;++y)for(int x=-23;x<=23;++x){
        auto &pixel=plate[(y+23)*disk+x+23];
        if(x*x+y*y>529){pixel=black;continue;}
        const float angle=atan2f(float(y),float(x));
        pixel=rgb(accent(rainbow,false,0,int((angle+3.142f)*1909)));
    }
    for(int x=0;x<fieldWidth;++x)
        plate[disk*disk+x]=rgb(Picker::shade(x*359/290,100,0));
    key=wheelKey;
}
void drawField(Paint &p,uint16_t *plate,unsigned &key,int hue){
    prepareWheel(plate,key);
    const auto *stripe=plate+disk*disk;
    auto *pixels=plate+disk*disk+fieldWidth;
    if(key!=fieldKey+unsigned(hue)){
        // The touch model has 101 saturation values. Quantize only the
        // endpoints, then write each row contiguously to external RAM.
        uint32_t top[101],bottom[101];
        for(int s=0;s<=100;++s){
            top[s]=Picker::shade(hue,s,0);
            bottom[s]=Picker::shade(hue,s,100);
        }
        for(int y=0;y<fieldHeight;++y)for(int x=0;x<fieldWidth;++x){
            const int s=x*100/290;
            auto v=[&](int c){return (((top[s]>>c)&255)*(128-y)+((bottom[s]>>c)&255)*y)/128;};
            pixels[y*fieldWidth+x]=rgb(v(16)<<16|v(8)<<8|v(0));
        }
        key=fieldKey+unsigned(hue);
    }
    for(int y=0;y<fieldHeight;++y)
        std::memcpy(p.frameBuffer()+(136+y)*466+88,pixels+y*fieldWidth,fieldWidth*2);
    for(int y=289;y<312;++y)
        std::memcpy(p.frameBuffer()+y*466+88,stripe,fieldWidth*2);
}
const char *status(Stage s){
    switch(s){
        case Stage::Live:return "连接成功";
        case Stage::Scanning:return "正在搜索车辆";
        case Stage::Gatt:return "正在连接车辆";
        case Stage::Card:return "请在车内刷卡";
        case Stage::Verifying:return "正在验证";
        case Stage::Denied:return "车辆拒绝配对";
        case Stage::Retry:return "等待重连";
        case Stage::Stopped:return "已停止连接";
        case Stage::NotFound:return "未找到车辆";
        case Stage::Sleeping:case Stage::Standby:return "车辆休眠";
        case Stage::Storage:return "存储异常";
        case Stage::Radio:return "蓝牙不可用";
        case Stage::Empty:return "未配对";
        case Stage::NoKey:return "请重新配对";
        case Stage::Transport:return "连接失败";
        case Stage::NoData:return "未收到车况";
        default:return "等待连接";
    }
}
}
void Ui::drawSheet(Paint& p,const Reading80& r){
    constexpr int cx=233;
    std::memset(p.frameBuffer(),0,466*466*2);
    auto title=[&](const char *text){p.label(cx,76,text,30,0xffff);};
    auto first=[&](const char *text){button(p,cx,276,284,63,text,mint,black);};
    auto second=[&](const char *text,uint16_t color=snow){button(p,cx,353,252,60,text,slab,color);};
    string tail=validVIN(car.vin)?string("VIN   ••• ")+string(car.vin+11,6):"";
    switch(page_){
    case Screen::Menu:
        title("设置");
        button(p,cx,171,298,76,demo_?"退出演示":"演示模式",slab,demo_||allowDemo()?amber:grey);
        button(p,cx,262,298,76,"配对车辆",slab,demo_||driveGuard?grey:mint);
        button(p,cx,360,204,64,"返回表盘",line);
        if(tip)p.label(cx,417,tip,18,amber);
        break;
    case Screen::Colors:{
        const auto &style=layout.face[face()];
        p.label(cx,52,"自定义",24,0xffff);
        drawSample(p,r,122,75);
        for(int i=0;i<=6;i++){
            int x=53+60*i;
            if(i==style.choice){
                p.rect(x-29,175,58,58,29,0xffff);
                p.rect(x-27,177,54,54,27,black);
            }
            if(i<6)p.rect(x-23,181,46,46,23,rgb(readable(style.swatches[i])));
            else{
                prepareWheel(plate,plateKey);
                for(int y=0;y<disk;++y)for(int j=0;j<disk;++j)
                    if(auto ink=plate[y*disk+j])p.frameBuffer()[(181+y)*466+x+j-23]=ink;
            }
        }
        p.label(138,256,"车速字号",18,grey);
        p.label(350,256,std::to_string(style.scale)+"%",18,0xffff);
        int offset=(style.scale-50)*306/50;
        p.rect(80,301,306,8,4,line);
        p.rect(80,301,offset,8,4,0xffff);
        cursor(p,80+offset,305,17);
        button(p,cx,377,204,60,"完成",0xffff,black);
        break;}
    case Screen::Picker:{
        drawSample(p,r,65,54);
        char hex[9];std::snprintf(hex,sizeof hex,"#%06X",r.ink);
        p.label(cx,108,hex,18,snow);
        drawField(p,plate,plateKey,picker.h);
        cursor(p,88+picker.s*290/100,136+picker.d*128/100,12);
        p.rect(81+picker.s*290/100,129+picker.d*128/100,14,14,7,rgb(r.ink));
        cursor(p,88+picker.h*290/359,300,15);
        button(p,160,372,130,62,"取消");
        button(p,306,372,130,62,"确定",0xffff,black);
        break;}
    case Screen::Phone:{
        bool retry=phoneStage==PhoneStage::Expired||phoneStage==PhoneStage::Failed;
        p.label(cx,45,"配对车辆",24,snow);
        const char *caption=phoneStage==PhoneStage::Connected?"手机已连接":phoneStage==PhoneStage::Expired?"二维码已过期":
            phoneStage==PhoneStage::Received?"已收到车架号":phoneStage==PhoneStage::Failed?"热点不可用":"扫码连接热点";
        if(phoneStage==PhoneStage::Scan||phoneStage==PhoneStage::Connected){
            p.rect(130,71,205,205,8,0xffff);
            for(int y=0;y<33;y++)for(int x=0;x<33;x++)if(qr.dark(x,y))p.rect(150+x*5,91+y*5,5,5,0,black);
        }else p.label(cx,175,caption,24,snow);
        p.label(cx,299,phoneStage==PhoneStage::Connected?"打开 192.168.4.1":string(caption)+"  "+std::to_string(seconds())+"s",18,snow);
        button(p,155,354,138,52,"手动输入",slab,snow,18);
        if(retry)button(p,311,354,138,52,"重新生成",slab,mint,18);
        else p.label(311,354,"等待手机",18,grey);
        p.label(cx,407,"返回",24,snow);
        break;}
    case Screen::Vin:{
        p.label(cx,47,"输入车架号",24,snow);
        p.label(cx,82,vin.empty()?"17 位 VIN":vin,18,vin.empty()?grey:snow);
        const char *labels[]={"123","A - M","N - Z"};
        for(int i=0;i<3;i++)button(p,123+110*i,128,103,45,labels[i],tab==i?mint:line,tab==i?black:snow,18);
        for(int i=0;keys[tab][i];i++)button(p,98+i%4*90,189+i/4*55,82,49,string(1,keys[tab][i]));
        button(p,161,360,128,50,"删除",line,snow,18);
        button(p,305,360,128,50,"下一步",vin.size()==17?mint:line,vin.size()==17?black:grey,18);
        p.label(cx,408,"返回",18,snow);
        break;}
    case Screen::Confirm:
        title("核对车架号");
        p.label(cx,147,vin,24,snow);
        if(vin.size()==17)p.label(cx,201,vin.substr(11),40,mint);
        first("发送配对申请");second(car.hasKey?"返回":"修改车架号");break;
    case Screen::Progress:
        title("配对车辆");
        p.label(cx,175,waiting?"正在连接":status(car.stage),30,snow);
        p.label(cx,231,tail,18,grey);
        if(car.seconds>0)p.label(cx,276,std::to_string(car.seconds)+" s",24,mint);
        second("停止连接");break;
    case Screen::Link:
        title("配对车辆");
        p.label(cx,145,waiting?"处理中":status(car.stage),24,snow);
        p.label(cx,199,tail,18,grey);
        first(busy(car.stage)?"查看进度":car.stage==Stage::Live?"返回表盘":
              car.stage==Stage::Storage||car.stage==Stage::Radio?"返回":car.known?"重新连接":"配对车辆");
        second(car.hasKey?"解除本机绑定":"返回",car.hasKey?coral:snow);break;
    case Screen::Forget:
        title("解除绑定");
        p.label(cx,145,"将移除本机配对记录",24,snow);
        p.label(cx,202,tail,18,grey);
        first("取消");second("确认解除",coral);break;
    case Screen::Done:
        title("配对成功");p.label(cx,168,tail,24,mint);first("返回表盘");break;
    default:break;
    }
}
void Ui::drawMeter(Paint& p){
    int y=onDial()?54:28;
    p.rect(137,y-16,192,32,16,black);
    p.rect(154,y-3,102,6,3,line);
    p.rect(154,y-3,layout.light,6,3,0xffff);
    p.label(290,y,std::to_string(layout.light)+"%",18,snow);
}
} // namespace dial
