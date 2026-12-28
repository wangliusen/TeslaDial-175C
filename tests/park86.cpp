// Host-only regression. The reply delay and field mask are from the
// 2026-12-14 lab3 trace. The displayed values are deliberately synthetic.
#include "drive_stream.hpp"
#include "fields.hpp"
#include "ui.hpp"
#include "car_server.pb.h"
#include "pb_decode.h"
#include <cstdio>
#include <cassert>
#include <fstream>
#include <vector>
using namespace dial;
static Movie::Memory ram;
static uint16_t lcd[2][466*466],plate[466*466];
static Ui ui;
static std::vector<uint16_t> region(int face,int active) {
    const int mid=face==MatrixFace?374:face?94:366;
    return {lcd[active]+(mid-20)*466,lcd[active]+(mid+20)*466};
}
int main(){
    std::ifstream movie("main/movies.bin",std::ios::binary);
    std::vector<uint8_t> data(std::istreambuf_iterator<char>(movie),{});
    assert(!data.empty());
    for(int face=0;face<FaceCount;face++)for(bool exact:{false,true}) {
        ui=Ui{};
        ui.layout.selected=face;
        Snapshot s{};
        DriveStream d; BatteryStream b;
        int current=0;
        ui.begin(s,0,data.data(),&ram,plate);
        auto draw=[&](int64_t us) {
            ui.update(s,us);
            panel::Damage damage;
            bool full=false;
            if(ui.render(lcd[1-current],lcd[current],us,false,damage,full))
                current=1-current;
        };
        draw(0);
        s.stage=Stage::Live; s.drive.gear='P';
        if(exact){s.drive.speed=0;s.drive.exactZero=true;}
        d.begin(0);
        assert(d.accept(s.drive,1,238));
        int timeout=b.start(240,d,false,false);
        assert(timeout>461);
        draw(238000);draw(480000);
        assert(ui.isLiveDial() && ui.reading().gear=='P' && ui.reading().energy==missing);
        const auto before=region(face,current);
        const uint8_t bytes[]={18,11,26,9,144,7,72,253,6,0,0,72,67};
        auto in=pb_istream_from_buffer(bytes,sizeof(bytes));
        CarServer_Response r{};
        assert(pb_decode(&in,CarServer_Response_fields,&r));
        assert(r.which_response_msg==CarServer_Response_vehicleData_tag);
        assert(r.response_msg.vehicleData.has_charge_state);
        assert(b.accept(batteryAndRange(r.response_msg.vehicleData.charge_state),701));
        s.battery=b.visible(701);
        draw(701000);draw(935000);
        auto km=region(face,current);
        assert(km!=before && ui.reading().energy==322 && !ui.reading().percent);
        auto tap=ui.page();tap.point={233,face==MatrixFace?374:face?94:366};
        ui.handle(tap);draw(960000);draw(1210000);
        auto percent=region(face,current);
        assert(percent!=before && percent!=km && ui.reading().energy==72 && ui.reading().percent);
        assert(ui.reading().gear=='P' && !ui.demo());
        printf("PASS host face=%d P %s, 461ms synthetic response: changed pixels from missing to 322km then 72%% on tap, demo off\n",face,exact?"zero":"speed omitted");
    }
}
