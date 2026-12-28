#include "ui.hpp"
#include <algorithm>
#include <cstring>
namespace dial {
namespace {
// Test only candidate bands. Whole unchanged rows are cheap and 16x12 cells
// keep transfer windows aligned even in HUD. A cell is never discarded on a hash.
void diff(panel::Damage &d,const uint16_t *old,const uint16_t *now,int begin,int end){
    for(int y=begin;y<end;++y){
        int l=panel::crop.x[y],r=466-l;
        const auto *a=old+y*466,*b=now+y*466;
        if(!std::memcmp(a+l,b+l,2*(r-l)))continue;
        auto &bits=d.bits[y/12];
        for(int x=l/16*16;x<r;x+=16){
            const unsigned bit=1u<<(x>>4);
            if(!(bits&bit)&&std::memcmp(a+x,b+x,std::min(16,466-x)*2))bits|=bit;
        }
    }
}
}
bool Ui::render(uint16_t *buf,const uint16_t *prior,int64_t us,bool force,panel::Damage &damage,bool &full){
    if(isLiveDial()&&driveGuard)shownDrive=true;
    const bool native=idleClip()>0;
    const int kind=native?3+animation:video()?1:onDial()?2:3;
    const bool reads=kind==2||page_==Screen::Colors||page_==Screen::Picker;
    const auto r=reads?reading():Reading80{};
    // A stale reading is a data update. Drop any in-flight blend that could
    // still show a speed and paint the placeholder on the normal dial.
    const bool lostSpeed=kind==2&&driveGuard&&r.speed<0&&r.gear!='P'&&
                         (lastScene.kind!=2||lastScene.parked||previous.speed>=0);
    const Scene scene{kind,page_,kind==2?int(r.face):int(BasicFace),kind==2&&demo_,kind==2&&r.gear=='P',
                      kind==2&&r.percent,hud()};
    const bool changedKind=kind!=lastScene.kind;
    const bool changed=scene!=lastScene;
    if(lostSpeed){
        fading=false;haveTarget=false;needPaint=true;
    }else if(changed&&lastScene.kind>=0){
        // Partial video buffers can be stale outside the last DMA windows.
        // Materialize the old frame before releasing its decoder caches.
        const uint16_t *src=prior;
        if(!fading&&lastScene.kind>=4){
            extra.snapshot(lastScene.kind-3,buf);
            src=buf;
        }else if(!fading&&lastScene.kind==1){
            player.expand(buf,{},true);
            src=buf;
        }
        player.capture(src,lastScene.hud!=scene.hud);
        // Never carry a simulated speed into a real drive.
        if(lastScene.demo&&!demo_&&driveGuard)
            std::memset(player.ram->from,0,sizeof player.ram->from);
        fadeStart=us;
        fading=true;haveTarget=false;needPaint=true;
    }
    const bool settled=fading&&us-fadeStart>=fadeDuration;
    if(settled){fading=false;needPaint=true;}
    const int meter=now_<meterEnd||brightnessOrigin>=0?brightness():0;
    const bool changedMeter=lastMeter!=meter;
    const bool must=force||changed||(settled&&(kind==1||native));
    Paint p(buf,466);
    const bool nextCompact=kind==1&&!meter&&!fading;
    full=must||compact!=nextCompact;
    auto &memo=cache[cache[0].pixels&&cache[0].pixels!=buf?1:0];
    memo.pixels=buf;
    const bool nextClean=kind==2&&!fading&&!meter;
    const bool dialUpdate=clean&&nextClean&&!changed;
    const bool numberOnly=dialUpdate&&r.face==BasicFace;
    const bool matrixUpdate=dialUpdate&&r.face==MatrixFace;
    // The drawing cache belongs to the back buffer. Transfer windows must
    // instead compare with the reading that actually reached the panel.
    if(matrixUpdate&&!full)matrixDamage(damage,previous,r);
    if((native||kind==1)&&(meter||changedMeter))
        for(int y=36;y<72;y+=12)damage.mark(y,136,330);
    if(native){
        if(changedKind){
            plateKey=~0u;haveTarget=false;
            extra.start(us,player.ram->target,plate);
        }
        if(!extra.paint(animation,us,buf,damage,full||fading,needPaint||changedMeter||fading)){
            if(extra.ready())return false;
            animation=0;damage={};
            return render(buf,prior,us,true,damage,full);
        }
    }else if(kind==1){
        if(changedKind)player.begin(us);
        player.advance(us,damage);
        if(!full&&damage.empty()&&!fading&&!needPaint)return false;
        if(nextCompact)std::memcpy(buf,player.ram->picture,sizeof player.ram->picture);
        else player.expand(buf,damage,full||fading);
    }else{
        if(!must&&!needPaint&&!changedMeter&&!fading&&(!reads||r==previous))return false;
        if(fading&&onDial()){
            if(!haveTarget||fadeReading!=r){
                Paint target(player.ram->target,466);
                drawFace(target,r,plate,plateKey);
                fadeReading=r;
                haveTarget=true;
            }
            std::memcpy(buf,player.ram->target,sizeof player.ram->target);
        }else if(onDial()){
            drawFace(p,r,plate,plateKey,memo.intact?&memo.reading:nullptr);
            memo.reading=r;
        }else drawSheet(p,r);
        previous=r;
    }
    memo.intact=nextClean;
    compact=nextCompact;
    if(fading)player.dissolve(buf,Movie::opacity(us-fadeStart,fadeDuration));
    if(meter)drawMeter(p);
    if(!full&&!matrixUpdate&&((kind>=2&&!native)||fading)){
        damage={};
        if(numberOnly){
            diff(damage,prior,buf,106,314);
            diff(damage,prior,buf,340,392);
        }else diff(damage,prior,buf,0,466);
    }
    clean=nextClean;
    const bool redraw=needPaint;
    lastScene=scene;lastMeter=meter;needPaint=false;
    return full||redraw||!damage.empty();
}
} // namespace dial
