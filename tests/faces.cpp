#include "face_device.hpp"
#include "nvs.h"
#include "face_fixture.hpp"
#include <vector>
#include <fstream>
#include <iostream>
using namespace dial;
int main(int argc, char **argv) {
    assert(argc == 2);
    auto fixture = [&](std::string file) {
        std::ifstream f(std::string(argv[1]) + "/" + file + ".frame", std::ios::binary);
        assert(f.good());
        return std::string(std::istreambuf_iterator<char>(f), {});
    };
    const auto tide = fixture("tide");
    FaceReader reader;
    auto parse = [&](const std::string &line) {
        FaceReader::Result r = FaceReader::More;
        for (char c : line)
            r = reader.feed(c);
        return r;
    };
    assert(parse(tide.substr(0, 100) + "\n") == FaceReader::Bad);
    assert(parse("TD1:1234z\n") == FaceReader::Bad);
    auto damaged = tide;
    damaged[133] ^= 1;
    assert(parse(damaged) == FaceReader::Bad);
    assert(parse(fixture("badkind")) == FaceReader::Bad);
    assert(parse(fixture("jade")) == FaceReader::Complete);
    assert(!memcmp(&reader.candidate, &shelf().at(jadeFace), sizeof(FacePack)));
    assert(shelf().target(reader.candidate) == -1);
    auto s = sample(0);
    s.known = true;
    s.drive.speed = 0;
    s.drive.gear = 'P';
    s.drive.power = missing;
    int64_t now = 100;
    Ui u;
    std::vector<uint16_t> buffer(diameter * diameter);
    auto draw = [&] {
        now += 42;
        u.update(s, now);
        u.render(buffer.data(), diameter);
    };
    auto tap = [&](int x, int y, int swipe = 0) {
        bool demo = u.demo();
        int was = u.face();
        auto r = u.touch(x, y, now, swipe);
        assert(r.op == Op::None);
        saveFaceChoice(u, was, demo);
        draw();
    };
    auto styles = [&] {
        tap(233, 193);
        tap(315, 321);
        tap(320, 299);
        assert(u.screen() == Screen::Styles);
    };
    auto boot = [&] {
        shelf() = FaceShelf{};
        u = Ui{};
        u.begin(s, 75, now);
        startFaces(u);
        draw();
    };
    // Seed slots saved by older firmware. Production has no slot writer.
    auto restore = [&](const std::string &name, int slot) {
        assert(parse(fixture(name)) == FaceReader::Complete);
        const auto &saved = reader.candidate;
        dbMock["slot" + std::to_string(slot)] = std::string(reinterpret_cast<const char *>(&saved), sizeof saved);
        dbMock["active"] = std::string(saved.id) + char(0);
        const auto before = dbMock;
        boot();
        assert(dbMock == before && u.face() == builtins + slot);
        return u.face();
    };
    boot();
    assert(u.face() == 0);
    auto first = buffer;
    styles();
    tap(394, 173);
    tap(150, 257);
    assert(u.screen() == Screen::StylePreview && u.face() == 0);
    auto percent = buffer;
    tap(233, 374);
    assert(u.rangeMode() && u.screen() == Screen::StylePreview && buffer != percent);
    tap(233, 374);
    assert(!u.rangeMode() && buffer == percent);
    tap(233, 200);
    assert(u.screen() == Screen::Styles);
    tap(316, 257);
    assert(u.face() == 1 && u.screen() == Screen::Home && buffer != first);
    assert(std::string(dbMock["active"].c_str()) == "studio.jade");
    styles();
    const auto prior = dbMock;
    tap(233, 325); // Former import button is inert.
    assert(u.screen() == Screen::Styles && dbMock == prior);
    s.drive.gear = 'D';
    draw();
    assert(u.screen() == Screen::Home && shelf().size() == builtins);
    s.drive.gear = 'P';
    draw();
    restore("tide", 0);
    assert(shelf().size() == builtins + 1 && shelf().at(builtins).valid());
    for (auto offset : {48, 64, 68, 80, 112, 120, 124, 128, 248})
        assert(parse(fixture("corrupt" + std::to_string(offset))) == FaceReader::Bad);
    for (std::string name : {"Summer", "Pixel"}) {
        const int active = restore(name, name == "Summer" ? 1 : 2);
        assert(u.face() == active && shelf().at(active).valid());
        styles();
        tap(150, 257);
        assert(u.screen() == Screen::StylePreview);
        tap(233, 200);
        tap(316, 257);
        int cy = name == "Summer" ? 82 : 388;
        tap(233, cy);
        assert(u.rangeMode());
        tap(233, cy);
        assert(!u.rangeMode());
        auto parked = buffer;
        s.drive.gear = 'D';
        draw();
        assert(buffer != parked);
        s.drive.speed = 38;
        draw();
        auto firstFrame = buffer;
        assert(u.update(s, now + 10));
        draw();
        if (name == "Pixel")
            assert(buffer != firstFrame);
        now += 410;
        draw();
        assert(u.update(s, now + 10) == (name == "Summer"));
        FaceAnimation anim{};
        auto frame = [&](int speed, char gear, int64_t time) {
            Paint paint(buffer.data(), diameter, 340, -340);
            auto in = sample(0);
            in.drive.speed = speed;
            in.drive.gear = gear;
            drawDrive(paint, in, active, false, false, &anim, time);
        };
        frame(38, 'D', 5);
        frame(112, 'D', 10);
        assert(anim.current == 112);
        if (name == "Summer") {
            assert(!anim.fading && anim.previous == 112 && anim.floating);
            assert(shelf().at(summerFace).spec().fadeMs == 0);
            // Compare the first frame of each change with a fresh, settled render at the same pose.
            FaceAnimation live{};
            std::vector<uint16_t> expected(buffer.size());
            int64_t time = 10;
            for (int speed : {38, 39, 99, 100, 98, 9, 0}) {
                auto in = sample(0);
                in.drive.gear = 'D';
                in.drive.speed = speed;
                Paint actual(buffer.data(), diameter, 145, -145);
                Paint reference(expected.data(), diameter, 145, -145);
                drawDrive(actual, in, summerFace, false, false, &live, time);
                drawDrive(reference, in, summerFace, false, false, nullptr, time);
                assert(!live.fading && live.current == speed && live.previous == speed && live.floating);
                assert(buffer == expected);
                time += 17;
            }
            std::cout << "PASS Summer instant speed changes, first-frame pixel parity and motion retained\n";
        } else {
            assert(anim.fading && anim.previous == 38);
        }
        frame(missing, '-', 20);
        assert(!anim.fading && anim.current == missing);
        frame(0, 'P', 30);
        assert(!anim.fading && anim.current == (name == "Summer" ? 1000 : 0));
        frame(0, 'D', 40);
        assert(!anim.fading && anim.current == 0);
        for (int speed : {1, 8, 12, 38, 88, 100, 188, 288, 888, 999, missing}) {
            frame(speed, 'D', 100);
            frame(speed, 'D', 195);
            frame(speed, 'D', 520);
        }
        s.drive.speed = 0;
        s.drive.gear = 'P';
        draw();
    }
    assert(shelf().lookup("studio.tide") == builtins);
    std::cout
        << "PASS v2 legacy storage, mixed slots, menus, cold boot, parking, missing data, fades, motion, range taps and corrupted payloads\n";
    dbMock.erase("slot1");
    dbMock.erase("slot2");
    dbMock["active"] = std::string("studio.tide") + char(0);
    shelf() = FaceShelf{};
    u = Ui{};
    u.begin(s, 75, now);
    startFaces(u);
    draw();
    for (int i = 0; i < 3; i++) {
        restore("custom" + std::to_string(i), i + 1);
        assert(shelf().size() == builtins + 2 + i);
    }
    const int selected = u.face();
    for (int i = 1; i <= shelf().size(); ++i) {
        tap(233, 233, 1);
        assert(u.face() == (selected + i) % shelf().size() && u.screen() == Screen::Home);
        assert(!std::strcmp(dbMock.at("active").c_str(), shelf().at(u.face()).id));
    }
    tap(233, 233, -1);
    assert(u.face() == (selected + shelf().size() - 1) % shelf().size());
    tap(233, 233, 1);
    const auto saved = dbMock;
    for (char gear : {'D', 'R', 'N'}) {
        s.drive.gear = gear;
        s.drive.speed = gear == 'D' ? 68 : 4;
        draw();
        tap(233, 233);
        assert(u.screen() == Screen::Home && u.face() == selected);
        tap(233, 233, 1);
        assert(u.face() == (selected + 1) % shelf().size() && !u.demo());
        assert(!std::strcmp(dbMock.at("active").c_str(), shelf().at(u.face()).id));
        tap(233, 233, -1);
        assert(u.face() == selected && u.screen() == Screen::Home && dbMock == saved);
    }
    for (auto stage : {Stage::Retry, Stage::Standby, Stage::Sleeping}) {
        s.stage = stage;
        draw();
        tap(233, 233, -1);
        assert(u.face() == selected && dbMock == saved);
    }
    s.stage = Stage::Live;
    s.drive.gear = 'P';
    s.drive.speed = 0;
    draw();
    std::cout << "PASS moving D/R/N both swipes, menu lock, no standby or offline swipe, slots unchanged\n";
    tap(233, 233);
    tap(233, 158);
    assert(u.demo() && u.screen() == Screen::Home);
    tap(233, 233, 1);
    assert(u.face() != selected && dbMock == saved);
    tap(233, 233);
    tap(150, 298);
    assert(!u.demo() && u.face() == selected && dbMock == saved);
    std::cout << "PASS swipe through all seven faces, menu demo, persistent choice and temporary selection restore\n";
    assert(parse(fixture("custom3")) == FaceReader::Complete);
    assert(shelf().target(reader.candidate, 1) == -1 && shelf().target(reader.candidate, builtins) == builtins);
    assert(shelf().set(builtins, reader.candidate) && shelf().lookup("studio.tide") == -1);
    for (int i = 0; i < shelf().size(); ++i)
        for (int j = 0; j < sceneCount; j++) {
            for (int speed : {missing, 0, 88, 100, 260}) {
                auto scene = sample(j);
                if (scene.drive.gear != 'P')
                    scene.drive.speed = speed;
                Paint p(buffer.data(), diameter);
                p.rect(0, 0, 466, 466, 0, 0);
                drawDrive(p, scene, i);
                auto original = buffer;
                scene.battery.kw = 44;
                scene.drive.power = 81;
                scene.flags.hard = 15;
                scene.localMinute = 120;
                Paint next(buffer.data(), diameter);
                drawDrive(next, scene, i);
                assert(buffer == original);
                scene.battery.soc = 44;
                Paint changed(buffer.data(), diameter);
                auto hit = drawDrive(changed, scene, i);
                assert(hit.halfWidth > 0 && buffer != original);
                Paint swapped(buffer.data(), diameter);
                drawDrive(swapped, scene, i, false, true);
                assert(buffer != original);
            }
        }
    dbMock["slot0"] = "bad";
    shelf() = FaceShelf{};
    u = Ui{};
    u.begin(s, 75, now);
    startFaces(u);
    draw();
    assert(u.face() == 0);
    s = Snapshot{};
    u = Ui{};
    u.begin(s, 75, now);
    startFaces(u);
    draw();
    tap(233, 393);
    assert(u.demo());
    styles();
    tap(394, 173);
    tap(316, 257);
    assert(u.face() == 1);
    tap(233, 188);
    tap(150, 323);
    assert(!u.demo() && u.face() == 0);
    std::cout
        << "PASS face catalog, views, v1 serial frames, CRC and type checks, no import button, movement, NVS mock, reboot, capacity, demo isolation, all builtin and imported layouts\n";
}
