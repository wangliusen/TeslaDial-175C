#pragma once
#include "ui.hpp"
#include <cstdlib>

namespace dial {
class Pointer {
    Tap displayed{},pressed{};
    int64_t lastReport=0,started=0;
    Point last{};
    int dx=0,dy=0;
    bool ready=false,down=false,cancelled=false,dragged=false,sent=false,sideways=false;
  public:
    bool active()const{return ready;}
    const Tap &page()const{return displayed;}
    void show(Tap page){
        if(down&&!pressed.matches(page))cancelled=true;
        displayed=page;ready=true;
    }
    void cancel(){cancelled=down;}
    void press(int x,int y,int64_t now){
        if(!ready||x<0||y<0||x>=466||y>=466)return;
        lastReport=now;
        y=panel::panelY(y,1,down?pressed.hud:displayed.hud);
        if(!down){
            pressed=displayed;
            down=true;started=now;
            pressed.point={x,y};
            if(pressed.page==Screen::Colors && y>=273&&y<=337&&x>=62&&x<=404)pressed.drag=Drag::Size;
            if(pressed.page==Screen::Picker && x>=76&&x<=390){
                if(y>=131&&y<=267)pressed.drag=Drag::Square;
                if(y>=272&&y<=329)pressed.drag=Drag::Hue;
            }
        }
        if(cancelled)return;
        dx=x-pressed.point.x;
        dy=pressed.hud?pressed.point.y-y:y-pressed.point.y;
        dragged|=std::abs(dx)>24||std::abs(dy)>24;
        if(pressed.drag==Drag::None&&!sideways&&dragged){
            if(std::abs(dy)>=2*std::abs(dx))pressed.drag=Drag::Light;
            else if(std::abs(dx)>=2*std::abs(dy))sideways=true;
        }
        if(sideways&&std::abs(dy)>72)cancelled=true;
    }
    bool preview(Tap &out){
        if(!down||cancelled)return false;
        if(pressed.drag!=Drag::None){
            const Point pt{pressed.point.x+dx,pressed.point.y+dy};
            if(sent&&pt.x==last.x&&pt.y==last.y)return false;
            sent=true;out=pressed;out.lift=-dy;last=out.point=pt;return true;
        }
        if(!dragged&&lastReport-started>=700&&(pressed.onDial||
            (pressed.page==Screen::Colors&&swatchAt(pressed.point)>=0&&swatchAt(pressed.point)<6))){
            out=pressed;out.held=true;cancelled=true;return true;
        }
        return false;
    }
    bool missingReport(int64_t now,Tap &out){return now-lastReport>=50&&release(out);}
    bool release(Tap &out){
        if(!down)return false;
        bool click=pressed.matches(displayed)&&!cancelled;
        if(pressed.drag!=Drag::None){
            pressed.released=true;pressed.lift=-dy;
            pressed.point={pressed.point.x+dx,pressed.point.y+dy};
            pressed.cancelled=!click;
            if(sent&&pressed.drag==Drag::Light)click=true;
        }else if(dragged){
            click&=pressed.onDial&&std::abs(dx)>=64&&std::abs(dx)>=2*std::abs(dy);
            pressed.swipe=dx<0?1:-1;
        }
        if(click)out=pressed;
        sent=down=cancelled=dragged=sideways=false;
        return click;
    }
};
} // namespace dial
