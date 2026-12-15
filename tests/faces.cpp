#include "face_device.hpp"
#include "face_color.hpp"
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
        if (u.savingColor()) saveFaceColor(u);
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
    // Enter through the same picker as the device. Check the label glyphs,
    // persistence by ID and the absence of a color editor or legacy ink key.
    styles();
    for (int i = jadeFace; i < speedFace; ++i)
        tap(394, 173);
    tap(150, 257);
    assert(u.screen() == Screen::StylePreview && !u.energyAt(233, 374));
    tap(233, 233);
    tap(316, 257);
    assert(u.onDial() && u.face() == speedFace && std::string(dbMock.at("active").c_str()) == "factory.speed");
    const auto savedSpeed = dbMock;
    boot();
    assert(u.face() == speedFace && !u.wantsImu() && dbMock == savedSpeed);
    tap(233, 233);
    tap(316, 298);
    tap(233, 183);
    assert(u.screen() == Screen::Settings && dbMock == savedSpeed);
    tap(157, 276);
    assert(u.screen() == Screen::Motion && !u.wantsImu());
    std::cout << "PASS speed test picker, preview, restart, fixed direction and no palette writes\n";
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
    // v0.8.13 stored user colors by their old absolute indices 3..6.
    for (int i = 0; i < 4; ++i) {
        std::string record(shelf().at(builtins + i).id);
        record.resize(24);
        record.append(reinterpret_cast<const char *>(&picker::presets[i]), 4);
        dbMock["ink" + std::to_string(3+i)] = record;
    }
    boot();
    assert(!u.color(matrixFace) && !u.color(retroFace));
    for (int i = 0; i < 4; ++i)
        assert(u.color(builtins + i) == picker::presets[i]);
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
    std::cout
        << "PASS swipe through all ten faces, menu demo, persistent choice and temporary selection restore\n";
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
                if (i == speedFace)
                    assert(!hit.halfWidth && buffer == original);
                else
                    assert(hit.halfWidth > 0 && buffer != original);
                Paint swapped(buffer.data(), diameter);
                drawDrive(swapped, scene, i, false, true);
                assert((buffer == original) == (i == speedFace));
            }
        }
    // The arc and readout follow speed. The bars track SOC even in range mode.
    dbMock.clear();
    s = sample(0);
    s.known = true;
    boot();
    u.selectFace(matrixFace);
    draw();
    assert(u.matrixGravity() && u.digitsOnly());
    u.setMatrixGravity(false);
    saveMatrixGravity(u);
    boot();
    u.selectFace(matrixFace);
    assert(!u.matrixGravity() && !u.digitsOnly());
    u.setMatrixGravity(true);
    saveMatrixGravity(u);
    boot();
    u.selectFace(matrixFace);
    draw();
    assert(u.matrixGravity() && u.digitsOnly());
    auto matrixPercent = buffer;
    tap(88, 223);
    assert(u.rangeMode() && buffer != matrixPercent);
    tap(174, 318);
    assert(!u.rangeMode() && buffer == matrixPercent);
    assert(u.energyAt(164, 318) && !u.energyAt(250, 318));
    std::vector<uint16_t> gearOnly(diameter * diameter);
    Paint(gearOnly.data(), diameter).label(350, 318, "D", 30, rgb(0xbeff42));
    for (int y = 300; y < 337; ++y)
        for (int x = 218; x < 389; ++x)
            assert(buffer[y * diameter + x] == gearOnly[y * diameter + x]);
    for (int y = 365; y < 420; ++y)
        for (int x = 207; x < 259; ++x)
            assert(buffer[y * diameter + x] == black);
    s.drive.speed = 180;
    draw();
    assert(buffer != matrixPercent);
    s.drive.speed = missing;
    s.battery.soc = missing;
    draw();
    auto absent = buffer;
    s.drive.speed = 0;
    draw();
    assert(absent != buffer);
    absent = buffer;
    s.battery.soc = 0;
    draw();
    assert(absent != buffer);
    std::cout << "PASS matrix SOC and range hit areas, speed, unknown and zero readings\n";
    // A long hold opens only the displayed face. Live gear/speed keep updating.
    dbMock.clear();
    s = sample(0);
    s.known = true;
    boot();
    u.selectFace(summerFace);
    draw();
    tap(233, 233);
    assert(u.screen() == Screen::Home);
    for (char gear : {'P', 'R', 'N', 'D'}) {
        s.drive.gear = gear;
        s.drive.speed = gear == 'D' ? 99 : 0;
        draw();
        u.customize(now);
        draw();
        assert(u.screen() == Screen::Colors);
        tap(113, 259);
        assert(u.draftColor() == picker::presets[1]);
        auto first = buffer;
        if (gear == 'D') {
            s.drive.speed = 100;
            draw();
            assert(first != buffer);
        }
        tap(233, 382);
        assert(u.screen() == Screen::ColorPreview);
        tap(233, 100);
        tap(133, 382);
        assert(u.screen() == Screen::Home && !u.color(summerFace) && dbMock.empty());
    }
    for (int i = 0; i < builtins; ++i) {
        u.selectFace(i);
        draw();
        u.customize(now);
        draw();
        if (i == speedFace) {
            assert(u.screen() == Screen::Home && !u.color(i) && !u.savingColor());
            continue;
        }
        tap(65 + 48 * i, 259);
        tap(333, 382);
        assert(u.screen() == Screen::Home && u.color(i) == picker::presets[i]);
    }
    boot();
    for (int i = 0; i < builtins; ++i) {
        if (i == speedFace) {
            assert(!u.color(i));
            continue;
        }
        assert(u.color(i) == picker::presets[i]);
        u.selectFace(i);
        draw();
        auto customized = buffer;
        Paint plain(buffer.data(), diameter);
        drawDrive(plain, s, i, false, false, nullptr, now);
        assert(customized != buffer);
    }
    assert(dbMock.count("ink7") == 1 && dbMock.count("ink8") == 1);
    // Legacy Retro blobs stored only the linked inner/needle color.
    assert(dbMock["ink7"].size() == 28 && dbMock["ink8"].size() == 40);
    dbMock["ink8"].resize(28);
    boot();
    u.selectFace(retroFace);
    draw();
    assert(u.palette(retroFace) == FaceColors(picker::presets[retroFace]));
    u.customize(now);
    draw();
    for (int i = 0; i < 4; ++i) {
        tap(163 + 70 * i, 109);
        tap(65 + 48 * i, 259);
    }
    const auto split = u.draftPalette();
    assert(split.outer == picker::presets[0] && split.accent == picker::presets[1] &&
           split.needle == picker::presets[2] && split.digits == picker::presets[3]);
    tap(233, 382);
    assert(u.screen() == Screen::ColorPreview && u.palette(retroFace) != split);
    tap(233, 233);
    tap(333, 382);
    assert(dbMock["ink8"].size() == 40);
    boot();
    assert(u.palette(retroFace) == split);
    u.selectFace(retroFace);
    draw();
    u.customize(now);
    draw();
    tap(93, 109);
    tap(353, 259);
    assert(u.draftPalette().outer == split.outer && u.draftPalette().digits == split.digits &&
           u.draftPalette().accent == picker::presets[6] && u.draftPalette().needle == picker::presets[6]);
    tap(150, 318);
    assert(u.draftPalette() == FaceColors{});
    tap(133, 382);
    assert(u.palette(retroFace) == split);
    std::cout << "PASS Retro legacy ink, four independent colors, preview, save, reboot, link, reset and cancel\n";
    u.selectFace(summerFace);
    draw();
    auto priorColors = dbMock;
    u.customize(now);
    draw();
    tap(200, 188);
    assert(u.draftColor() == picker::color(200, 188));
    failSave = true;
    tap(333, 382);
    assert(u.screen() == Screen::Colors && dbMock == priorColors && u.color(summerFace) == picker::presets[2]);
    failSave = false;
    tap(150, 318);
    tap(333, 382);
    boot();
    assert(u.color(summerFace) == 0 && u.color(haloFace) == picker::presets[0]);
    u.customize(now);
    draw();
    now += 12000;
    draw();
    assert(u.screen() == Screen::Home);
    u.customize(now);
    s.stage = Stage::Retry;
    draw();
    assert(u.screen() == Screen::Home);
    s = sample(3);
    s.known = true;
    boot();
    u.selectFace(summerFace);
    draw();
    tap(233, 210);
    tap(233, 158);
    assert(u.demo());
    priorColors = dbMock;
    u.customize(now);
    draw();
    tap(113, 259);
    tap(333, 382);
    assert(u.color(summerFace) == picker::presets[1]);
    tap(233, 210);
    tap(150, 298);
    assert(!u.demo() && !u.color(summerFace) && dbMock == priorColors);
    dbMock.clear();
    std::cout << "PASS current face colors, all gears, live speed, preview, cancel, NVS, reset, demo, timeout, disconnect\n";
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
