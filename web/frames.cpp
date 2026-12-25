// Render exactly one complete loop to raw little-endian RGB565 stdout.
#include "idle83.hpp"
#include "movie.hpp"
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>
using namespace dial;
static Movie::Memory memory;
static uint16_t frame[466*466]{};
int main(int argc,char **argv) {
    if(argc!=3 || argv[1][0]<'0' || argv[1][0]>'2')return 2;
    std::ifstream file(argv[2],std::ios::binary);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(file),{});
    const int clip=argv[1][0]-'0';
    Idle83 native;
    Movie movie;
    if(clip){
        if(!native.attach(data.data(),data.size()))return 3;
        native.start(0,memory.target,memory.from);
    }else{
        if(data.size()<1024+287*4)return 4;
        movie.file=data.data();
        movie.ram=&memory;
        movie.begin(0);
    }
    constexpr int counts[]={570,480,224};
    for(int i=0;i<counts[clip];++i){
        panel::Damage dirty{};
        const auto us=(i*1000000LL+30)/60;
        if(clip){
            if(!native.paint(clip,us,frame,dirty,true,true))return 5;
        }else{
            movie.advance(us,dirty);
            movie.expand(frame,dirty,true);
        }
        if(std::fwrite(frame,sizeof frame,1,stdout)!=1)return 6;
    }
}
