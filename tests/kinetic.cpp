#include "face_fixture.hpp"
// Reconstruct exactly what the LCD retains, including animation tails and
// old/new damage. Render independently into a clean buffer as the oracle.
#include "faces.hpp"
#include <iostream>
#include <fstream>
#include <vector>
#include <cassert>
using namespace dial;
int main(int argc, char **argv) {
    assert(argc == 2);
    std::vector<uint16_t> src(diameter * diameter), shown(src), full(src);
    for (std::string name : {"Summer", "Pixel"}) {
        std::ifstream in(std::string(argv[1]) + "/" + name + ".frame");
        FaceReader reader;
        for (char c; in.get(c);)
            reader.feed(c);
        assert(shelf().set(shelf().size(), reader.candidate));
        int idx = shelf().size() - 1;
        if (name == "Summer") {
            auto s = sample(0);
            s.drive.speed = 38;
            s.drive.gear = 'D';
            Paint left(src.data(), diameter, -145, 0), right(full.data(), diameter, 145, 0);
            drawDrive(left, s, idx, false, false, nullptr, 700);
            drawDrive(right, s, idx, false, false, nullptr, 700);
            assert(std::all_of(src.begin(), src.begin() + 12 * diameter, [](auto c) { return !c; }));
            assert(std::equal(src.begin(), src.begin() + 120 * diameter, full.begin()));
            assert(std::equal(src.begin() + 420 * diameter, src.end(), full.begin() + 420 * diameter));
            assert(src != full);
        }
        for (int level : {0, 120}) {
            if (level && name != "Summer")
                continue;
            FaceAnimation a{}, b{};
            int64_t ms = 0;
            int frames = 0;
            for (int speed : {0,   1,   8,   12,  23,  38,  40,  44,  68,      89, 99,
                              100, 108, 128, 178, 200, 300, 888, 999, missing, 0}) {
                for (int j = 0; j < 20; ++j) {
                    auto s = sample(0);
                    s.drive.speed = speed;
                    s.drive.gear = speed == 0 && j < 10 ? 'P' : speed == missing ? '-' : j == 18 ? 'R' : 'D';
                    s.battery.soc = j == 1 || j == 14 ? missing : (j * 23) % 101;
                    s.battery.km = j == 9 ? missing : 388;
                    int tilt = (frames * 43) % 680 - 340;
                    ms += 17;
                    if (!level)
                        std::fill(src.begin(), src.end(), 0xbb55);
                    Paint patch(src.data(), diameter, tilt, -tilt);
                    Paint oracle(full.data(), diameter, tilt, -tilt);
                    patch.level = oracle.level = level;
                    patch.incremental = true;
                    a.lightBadge = j >= 2 && j < 6;
                    drawDrive(patch, s, idx, true, j >= 8 && j < 12, &a, ms);
                    drawDrive(oracle, s, idx, true, j >= 8 && j < 12, &b, ms);
                    if (a.lightBadge) {
                        patch.rect(166, 24, 134, 47, 20, slab);
                        oracle.rect(166, 24, 134, 47, 20, slab);
                    }
                    if (!a.partial)
                        shown = src;
                    else
                        for (int y = 0; y < diameter; y += panel::rows) {
                            a.updateMask.windows(y, [&](int x, int end) {
                                assert(!(x & 1) && !(end & 1) && x >= 0 && end <= diameter && end > x);
                                for (int line = y; line < std::min(diameter, y + panel::rows); line++)
                                    std::copy_n(&src[line * diameter + x], end - x,
                                                &shown[line * diameter + x]);
                            });
                        }
                    if (level)
                        assert(src == shown);
                    if (a.bandsLeft) {
                        // A moving palette advances in bands. Its neutral sky must
                        // still be exact, and all bands must converge in eight frames.
                        assert(std::equal(shown.begin(), shown.begin() + 216 * diameter, full.begin()));
                    } else if (shown != full) {
                        for (size_t k = 0; k < full.size(); k++)
                            if (shown[k] != full[k]) {
                                std::cerr << name << " speed " << speed << " j=" << j << " mismatch "
                                          << k % diameter << "," << k / diameter << "  " << shown[k] << " vs "
                                          << full[k] << std::endl;
                                return 1;
                            }
                    }
                    frames++;
                }
            }
            std::cout << "PASS " << name << " " << frames << " partial frames at " << level
                      << " tenths, sky parity and settled full-frame parity\n";
        }
    }
}
