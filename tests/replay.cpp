// Synthetic timing, real renderer, drive/predictor and publication logic. No device I/O.
#include "ui.hpp"
#include "drive_stream.hpp"
#include "road66.hpp"
#include "quantized_predictor.hpp"
#include <fstream>
#include <cassert>
#include <vector>
#include <cstdio>
#include <memory>
using namespace dial;
static std::vector<uint8_t> movie;
static std::string folder;
static std::ofstream rows;
static bool patch;
struct Simulator {
    int64_t now_=0;
    DriveStream stream_;
    QuantizedPredictor predictor_;
    Snapshot state_;
    struct {bool needFresh=false;} guard_;
    void feedMotion(int64_t) {} // caller already delivered all due IMU samples
    int64_t esp_timer_get_time() {return now_*1000;}
    void publish(){
#include "publish.inc"
    }
    Ui ui;
    Movie::Memory ram{};
    uint16_t plate[466*466]{},buf[2][466*466]{},lcd[466*466]{};
    int cur=0, lit=0, black=0, count=0, sent=0;
    bool full=false;
    long long light=0;
    Simulator(int face,bool dynamic=false,bool hud=false) {
        state_.stage=Stage::Live; state_.battery={76,318};
        ui.layout.selected=face;
        if(dynamic)ui.layout.face[face].choice=6;
        ui.layout.hud=hud;
        ui.begin(state_,0,movie.data(),&ram,plate);
    }
    void rx(int ms,int speed,char gear='D') {
        Drive s{}; s.gear=gear;s.speed=speed;s.exactZero=speed==0;
        assert(stream_.accept(s,0,ms));
    }
    void draw(int ms,bool force=false){
        now_=ms;
        publish();
        ui.update(state_,ms*1000LL);
        panel::Damage d{};
        full=false;
        auto dst=buf[cur^1];
        const bool delivered=ui.render(dst,buf[cur],ms*1000LL,force,d,full);
        if(delivered){
            sent++;
            uint32_t dma[466*12/2]{};
            d.rectangles(full,ui.hud(),[&](int x,int y,int w,int h){
                const int top=panel::panelY(y,h,ui.hud());
                if(ui.compactFrame())panel::packMovie(dma,dst,x,y,w,h,ui.hud());
                else assert(panel::pack(dma,dst,y,h,x,x+w,ui.hud())==w);
                for(int j=0;j<h;j++)for(int k=0;k<w;k++){
                    uint16_t value=reinterpret_cast<uint16_t*>(dma)[j*w+k];
                    lcd[(top+j)*466+x+k]=uint16_t((value>>8)|(value<<8));
                }
            });
            cur^=1;
            lit=0; light=0;
            for(int y=0;y<466;y++)for(int x=0;x<466;x++){
                if((2*x-465)*(2*x-465)+(2*y-465)*(2*y-465)>466*466)continue;
                uint16_t px=lcd[y*466+x]; lit+=px!=0;
                light+=2*2126*(px>>11)+7152*((px>>5)&63)+2*722*(px&31);
                if(!ui.compactFrame())assert(px==buf[cur][panel::panelY(y,1,ui.hud())*466+x]);
            }
        }
        if(ms>=500 && !ui.video()){
            count++;
            if(!lit)black++;
        }
    }
    // All live frames after a timeout must match a new rendering with no
    // cached needle, prior digit, stale gradient or previous fade image.
    void reference()const{
        static uint16_t control[466*466]{},base[466*466]{};
        unsigned key=~0u;
        Paint p(control,466);
        drawFace(p,ui.reading(),base,key);
        for(int y=0;y<466;y++)for(int x=0;x<466;x++){
            if((2*x-465)*(2*x-465)+(2*y-465)*(2*y-465)<=466*466)
                assert(control[y*466+x]==lcd[panel::panelY(y,1,ui.hud())*466+x]);
        }
    }
    void note(std::string test,int elapsed,bool save=false)const{
        if(patch)reference();
        rows<<test<<','<<elapsed<<','<<stream_.value.speed<<','<<ui.reading().speed<<','
            <<predictor_.expiredLead()<<','<<ui.transitioning()<<','<<full<<','<<lit<<','<<light<<'\n';
        if(save){
            std::ofstream f(folder+"/"+test+"-"+std::to_string(elapsed)+".rgb565",std::ios::binary);
            f.write((const char*)lcd,sizeof lcd);
        }
    }
    void warm(){
        for(int t=0;t<=1000;t+=200){
            rx(t,63+t/200);
            draw(t);
        }
        assert(!ui.transitioning() && ui.reading().speed==68 && lit>0);
    }
};
static void lead(int dir,int phase=-1,int face=SummerFace){
    auto sim=std::make_unique<Simulator>(face); auto& s=*sim;
    unsigned seq=0;
    std::string name=dir==1?"accel":"brake";
    for(int ms=0;ms<=3700;ms++){
        if(ms%20==0)s.predictor_.motion(ms*1000,{0,1,ms<1900?0.f:-dir*.28325f},{});
        if((ms>=200&&ms<1900&&(ms-200)%450==0)||(ms>=2000&&ms<=3000&&ms%200==0)||ms==3450){
            const bool d=ms>=2000;
            int v=d?36+dir*(ms-2000)/100:0;
            int64_t sent=(ms==3450?3001:ms-199)*1000;
            s.rx(ms,v,d?'D':'P');
            s.predictor_.receive(++seq,sent,ms*1000,v,d?'D':'P',true);
            if(d)s.predictor_.request(seq+1,ms*1000+1000,true);
        }
        if(phase>=0){
            // Free-running 60 Hz render clock at a variety of phases.
            if(ms%20==0){ s.now_=ms; s.publish(); }
            if(ms>=phase && ((ms-phase)*60)%1000<60){
                s.draw(ms);
                if(ms>3400 && ms<3450){
                    assert(s.ui.reading().speed==missing);
                    if(patch)s.reference();
                }
                if(ms>=3450 && patch)assert(s.ui.reading().speed==50 && s.lit);
            }
            continue;
        }
        if(ms%20==0 || ms==3401 || ms==3418 || ms==3434 || ms==3450 || ms==3560 || ms==3670){
            s.draw(ms);
            if(ms>=3400){
                s.note(name,ms-3000,dir==1);
                assert(s.state_.stage==Stage::Live && s.ui.drivingScreen() && !s.ui.video());
                if(ms==3400)assert(s.ui.reading().speed==36+dir*12 && !s.ui.transitioning() && s.lit);
                if(ms>3400 && ms<3450)assert(s.predictor_.expiredLead() && s.ui.reading().speed==missing);
                if(ms==3401)assert(patch ? s.lit>0 && !s.ui.transitioning() : s.full && !s.lit);
                if(ms>=3450)assert(s.ui.reading().speed==36+dir*14);
            }
        }
    }
    if(phase>=0){assert(s.predictor_.stats.expired==1 && s.black==(patch?0:1));return;}
    printf("%s synthetic D + IMU, Live through 450ms gap, expired=%d, black=%d\n",name.c_str(),s.predictor_.stats.expired,s.black);
    assert(s.black==(patch?0:1));
}
static void late(int face,bool dynamic=false,bool hud=false){
    auto sim=std::make_unique<Simulator>(face,dynamic,hud); auto& s=*sim;
    s.warm();
    unsigned originalHue=s.ui.reading().ink;
    auto name=std::string(face==MatrixFace?"matrix":face?"summer":"basic")+(dynamic?"-dynamic":"")+(hud?"-hud":"");
    for(int age:{400,401,583,599,600,617,633,650,667,683,700,733,767,800,850,870,900}){
        if(age==650)s.rx(1650,70);
        s.draw(1000+age);
        s.note(name,age,face&&!dynamic&&!hud);
        assert(!s.ui.video() && s.state_.stage==Stage::Live);
        assert(s.ui.reading().speed==(age<600?68:age<650?missing:70));
        if(face && patch && age<650)assert(s.ui.reading().ink==originalHue);
        if(age==600)assert(patch ? s.lit>0 && !s.ui.transitioning() : s.full && !s.lit);
        if(patch || age<600 || age>=870)assert(!s.ui.transitioning() && s.lit>0);
    }
    printf("%s synthetic D, Live through 650ms gap, black=%d\n",name.c_str(),s.black);
    assert(s.black==(patch?0:1));
}
static void sweep(bool dynamic){
    auto sim=std::make_unique<Simulator>(1,dynamic); auto& s=*sim;
    s.warm();
    for(int i=0;i<=400;i++){
        int t=1200+200*i; s.rx(t,i<=200?i:400-i); s.draw(t,i%60==0);
        assert(!s.ui.video() && !s.ui.transitioning() && s.lit);
    }
    printf("Summer %s, 0 to 200 to 0, 401 readings 200ms apart, black=%d\n",dynamic?"speed-color":"orange",s.black);
    assert(!s.black);
}
static void fadingLoss(){
    auto sim=std::make_unique<Simulator>(1,true); auto& s=*sim;
    s.warm();
    auto tap=s.ui.page();tap.key=SideKey::Hud;s.ui.handle(tap);
    s.draw(1510); s.draw(1590); assert(s.ui.transitioning());
    s.draw(1600); assert(s.lit && !s.ui.transitioning() && s.ui.reading().speed==missing);
    s.reference();
    s.draw(1700,true);s.reference();
    s.state_.stage=Stage::Retry; s.state_.battery={}; s.draw(1750);
    assert(s.lit && !s.ui.video() && s.ui.reading().speed==missing);s.reference();
    s.state_.stage=Stage::Live; s.state_.battery={77,317}; s.rx(1840,0); s.draw(1840);
    assert(!s.ui.transitioning() && s.ui.reading().speed==0);s.reference();
    s.rx(1999,0,'P'); s.draw(1999); assert(s.ui.transitioning());s.draw(2219);s.reference();
    s.rx(2400,3,'D'); s.draw(2400);assert(s.ui.transitioning());
    s.rx(2460,missing,'D'); s.draw(2460);assert(!s.ui.transitioning());s.reference();
    auto swipe=s.ui.page();swipe.swipe=1;s.ui.handle(swipe);s.draw(2560);
    assert(s.ui.transitioning());s.draw(2780);s.reference();
    assert(s.black==0);
    puts("PASS loss mid HUD and P-D fade, retry, true zero, P, forced refresh, swipe during loss");
}
int main(int argc,char**argv){
    assert(argc==3); folder=argv[1]; patch=std::string(argv[2])=="after";
    std::ifstream f("main/movies.bin",std::ios::binary); assert(f);
    movie.assign(std::istreambuf_iterator<char>(f),{});assert(!movie.empty());
    rows.open(folder+"/frames.csv");
    rows<<"case,ms_since_sample,raw,display,lead_expired,fade,full,nonblack_pixels,weighted_rgb\n";
    for(int phase=0;phase<17;phase++){lead(1,phase);lead(1,phase,MatrixFace);}
    printf("60 Hz at 17 render phases, 450 ms response spacing, black frames = %d\n",patch?0:17);
    if(patch)fadingLoss();
    for(int dir:{1,-1})lead(dir);
    for(bool dynamic:{false,true}){sweep(dynamic); for(bool hud:{false,true})for(int face:{2,1,0})late(face,dynamic,hud);}
}
