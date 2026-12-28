#include "drive_stream.hpp"
#include "fields.hpp"
#include "energy86.hpp"
#include "car_server.pb.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "parking_guard.hpp"
#include "road66.hpp"
#include "recovery71.hpp"
#include "ui.hpp"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
using namespace dial;
static Drive sample(char gear,int speed,bool exact=false) {
    Drive d{}; d.gear=gear; d.speed=speed; d.exactZero=exact; return d;
}
static void batteryTest() {
    BatteryStream b; DriveStream d;
    assert(!b.start(0,d,false,false));
    assert(d.accept(sample('P',missing),1,100));
    assert(!b.start(100,d,true,false));
    assert(b.start(100,d,false,false)==1050);
    assert(!b.start(100,d,false,false));
    assert(b.accept({0,missing},561));
    assert(d.accept(sample('P',0),2,2100));
    assert(!b.start(2100,d,false,false)); // rounded zero
    assert(d.accept(sample('P',1),3,2150));
    assert(!b.start(2150,d,false,false));
    assert(d.accept(sample('P',0,true),4,2200));
    assert(!b.start(2200,d,true,false));
    assert(b.start(2200,d,false,true)==1300);
    assert(!b.start(2201,d,false,true));
    assert(b.accept({missing,334},2770));
    assert((b.visible(2771)==Energy{0,334}));
    b.interrupted();
    assert((b.visible(4570)==Energy{0,334}) && b.retryAt==-1);
    assert((b.visible(60561)==Energy{missing,334}) && b.visible(62770)==Energy{});
    assert(!b.start(62771,d,false,false));
    b={}; d={};
    d.accept(sample('P',0,true),1,10);
    assert(b.start(10,d,false,false));
    assert(b.accept({67,360},471));
    assert(b.retryAt<0);
    d.accept(sample('P',0,true),2,15010);
    assert(b.start(15010,d,false,false));
    assert(b.accept({66,missing},15471));
    assert(b.retryAt==17010);
    d.accept(sample('P',0,true),3,17009);
    assert(!b.start(17010,d,false,false));
    d.accept(sample('P',0,true),4,17300);
    assert(b.start(17300,d,false,false));
    assert(b.retryAt==-1);
    assert(!b.accept({101,3001},17310));
    assert((b.visible(17320)==Energy{66,360}));
    for(char gear:std::string("DRN-")){
        d={};b={};
        for(int i=1;i<=3;++i){
            d.begin(i*200-200);
            assert(d.accept(sample(gear,36),i,i*200));
            assert(!b.start(200*i,d,false,false));
            assert(bool(b.start(200*i,d,true,false))==(gear=='D' && i==3));
        }
        b={};
        assert(!b.start(626,d,true,false));
        d.begin(650); d.accept(sample(gear,36),4,990);
        assert(!b.start(990,d,true,false));
        d.begin(1390); d.accept(sample(gear,36),5,1600);
        assert(!b.start(1600,d,true,false));
    }
    d={};b={};
    for(int i=1;i<21;i++) {
        d.begin(200*i-200); d.accept(sample('D',i),i,i*200);
        assert(!b.start(i*200,d,true,false));
    }
    for(int i=21;i<24;i++) {
        d.begin(200*i-200); d.accept(sample('D',20),i,i*200);
        assert(bool(b.start(i*200,d,true,false))==(i==22));
    }
    d.begin(4601); d.accept(sample('P',0,true),24,4850);
    assert(b.start(4850,d,false,false)==1050); // immediate full window after D failure
    d={};b={};
    int speedPolls=0,singles=0,now=0,peak=0;
    while(now<900000) {
        assert(d.due(now,false) && !d.due(now,true));
        d.begin(now); ++speedPolls; now+=210;
        int gap=now-int(d.received); peak=std::max(peak,gap);
        assert(d.accept(sample('D',42),now,now));
        if (int w=b.start(now,d,true,false)) {
            assert(w==325);
            ++singles;
            now+=295;
            assert(b.accept({65,312},now));
        }
        if (now>=630) assert((b.visible(now)==Energy{65,312}));
    }
    assert(singles==36 && peak==505);
    std::printf("PASS 15 min stable D simulation (210 ms speed / 295 ms charge): %d drive, %d independent charge, %d ms peak gap\n",speedPolls,singles,peak);
    d={};b={}; singles=0;
    for(int t=200;t<=25000;t+=200) {
        d.begin(t-200);d.accept(sample('D',21),t,t);
        if(b.start(t,d,true,false)) ++singles;
    }
    assert(singles==2 && b.visible(25000)==Energy{});
    auto g=ParkingGuard{};
    assert(!g.allowed()); g.mode=ParkingGuard::Mode::Ready;
    assert(g.allowed()); g.begin(); assert(!g.allowed());
    g.finish(false,123); assert(!g.allowed()); g.mode=ParkingGuard::Mode::Asleep;
    assert(!g.allowed());g.mode=ParkingGuard::Mode::Locked; assert(!g.allowed());
    g.resetLink(); assert(!g.allowed());
    CarServer_ChargeState c{};
    assert(batteryAndRange(c)==Energy{});
    c.which_optional_battery_level=CarServer_ChargeState_battery_level_tag;
    c.optional_battery_level.battery_level=0;
    c.which_optional_battery_range=CarServer_ChargeState_battery_range_tag;
    c.optional_battery_range.battery_range=221.25;
    assert((batteryAndRange(c)==Energy{0,356}));
    c.optional_battery_level.battery_level=101;
    c.which_optional_usable_battery_level=CarServer_ChargeState_usable_battery_level_tag;
    c.optional_usable_battery_level.usable_battery_level=66;
    assert((batteryAndRange(c)==Energy{66,356}));
    Ui ui; Snapshot s{};s.stage=Stage::Live;s.drive=sample('D',43);s.battery={66,missing};
    ui.begin(s,0,nullptr,nullptr,nullptr);
    for(int face=0;face<FaceCount;++face){
        ui.layout.selected=face;
        ui.layout.percent=false;
        s.battery={66,missing}; ui.update(s,1000);
        assert(ui.reading().percent && ui.reading().energy==66 && !ui.saved().percent);
        s.battery={67,320}; ui.update(s,2000);
        assert(!ui.reading().percent && ui.reading().energy==320);
        ui.layout.percent=true;
        s.battery={missing,318}; ui.update(s,3000);
        assert(!ui.reading().percent && ui.reading().energy==318 && ui.saved().percent);
        s.battery={0,0}; ui.update(s,4000);
        assert(ui.reading().percent && ui.reading().energy==0);
        s.battery={}; ui.update(s,5000);
        assert(ui.reading().energy==missing);
    }
    puts("PASS P without speed, exact P, freshness, partial replies, privacy, zero, units, TTL, same-car retry");
}
static void radioTest(const char* journal) {
    using namespace recovery71;
    const auto normal=timing(true,false,false),recover=timing(true,true,true);
    assert(normal.low==8 && normal.high==8 && normal.timeout==250);
    assert(normal.needsUpdate(8,0,200,true,true) && !normal.needsUpdate(8,0,250,true,true));
    assert(recover.low==10 && recover.high==10 && recover.timeout==250);
    assert(!recover.needsUpdate(10,0,250,true,false));
    assert(timing(true,true,false).low==6 && timing(false,false,true).low==12);
    struct Params { int scan_itvl,scan_window,itvl_min,itvl_max,latency,supervision_timeout; } p{};
    handshake(p);assert(p.itvl_min==10 && p.itvl_max==10 && p.latency==0 && p.supervision_timeout==250);
    const auto d=sample('D',65);
    assert(road66::display(d,1599,1000).speed==65);
    assert(road66::display(d,1600,1000).speed==missing);
    if(!journal) return;
    std::ifstream input(journal);
    std::string line; assert(std::getline(input,line)); int ok=0,rows=0;
    while(std::getline(input,line)){
        std::replace(line.begin(),line.end(),',',' ');
        std::istringstream in(line); uint32_t w[27]{};
        for(auto &n:w) assert(in>>n);
        road66::Record row;
        std::memcpy(&row,w,sizeof w);
        assert(row.valid()); ++rows;
        if(row.kind!=road66::fault) continue;
        uint32_t gap[8]; std::copy_n(&row.data[12],8,gap);
        assert(confirmed(gap)); ++ok;
        assert(gap[3]==8 && gap[5]==200);
        gap[1]=3; assert(!confirmed(gap));
        gap[1]=1; gap[0]=0x213;assert(!confirmed(gap));
    }
    assert(rows>0 && ok>0);
    std::printf("PASS saved lab8.4 journal: %d valid records, %d confirmed supervision timeouts, local close excluded\n",rows,ok);
}
static void wireTest(){
    uint8_t buf[64]{};
    CarServer_GetVehicleData req{};
    req.has_getChargeState=true;
    auto output=pb_ostream_from_buffer(buf,sizeof buf);
    assert(pb_encode(&output,CarServer_GetVehicleData_fields,&req));
    assert(output.bytes_written==2 && buf[0]==0x12 && buf[1]==0);
    // Independent test fixture, Response.vehicleData.charge_state, fields
    // 114 and 111. 200 miles is 0x43480000 in binary32.
    const uint8_t reply[]={0x12,11,0x1a,9,0x90,7,72,0xfd,6,0,0,0x48,0x43};
    auto parse=[](const uint8_t *p,size_t n,Energy &out){
        CarServer_Response res{};
        auto input=pb_istream_from_buffer(p,n);
        if(!pb_decode(&input,CarServer_Response_fields,&res) ||
            res.which_response_msg!=CarServer_Response_vehicleData_tag ||
            !res.response_msg.vehicleData.has_charge_state) return false;
        out=batteryAndRange(res.response_msg.vehicleData.charge_state);
        return true;
    };
    Energy e;
    assert(parse(reply,sizeof(reply),e));
    assert((e==Energy{72,322}));
    for(size_t i=0;i<sizeof(reply);++i) assert(!parse(reply,i,e));
    const uint8_t fallback[]={0x12,11,0x1a,9,0x98,7,0,0x85,7,0,0,0x48,0x43};
    assert(parse(fallback,sizeof(fallback),e));
    assert((e==Energy{0,322}));
    const uint8_t empty[]={0x12,2,0x1a,0};
    assert(parse(empty,sizeof(empty),e) && e==Energy{});
    puts("PASS nanopb GetChargeState, full response, truncation, fallback fields, real zero and empty");
}
static void logTest(){
    using namespace energy86;
    Log log;
    log.row.boot=101;
    assert(log.row.valid() && !log.noSlot(5000));
    log.liveSince=1;
    assert(!log.noSlot(5000) && log.noSlot(5001) && !log.noSlot(5002));
    Row saved{};
    assert(checkpoint(log.row,saved,0));
    log.begin(100, false);log.fields=3;
    assert(log.finish(561,Empty) && log.row.ms==461 && log.row.last==4);
    assert(log.row.valid() && !log.finish(563,Interrupted));
    saved=log.row;
    log.begin(1000,true);
    assert(log.finish(1330,Timeout) && checkpoint(log.row,saved,330));
    assert(log.row.valid() && log.row.outcomes[1][Timeout]==1);
    for(unsigned i=0;i<Count;++i){
        log.begin(1300+1000*i,true);
        assert(log.finish(1400+1000*i,Result(i)));
        assert(log.row.valid());
    }
    assert(log.row.count(0)==1 && log.row.count(1)==10);
    saved=log.row;
    log.begin(13010,true);
    assert(log.finish(13040,Interrupted));
    assert(!checkpoint(log.row,saved,59000) && checkpoint(log.row,saved,60000));
    char buf[252];log.row.format(buf);puts(buf);
    puts("PASS no-slot checkpoint, partial fields, terminal classification, persisted cadence");
}
int main(int argc,char **argv) {
    batteryTest();
    wireTest();
    logTest();
    radioTest(argc>1?argv[1]:nullptr);
    puts("PASS recovery parameters, 600 ms expiry, diagnostic counters");
}
