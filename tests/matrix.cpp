#include "faces.hpp"
#include "glass.hpp"
#include <cassert>
#include <iostream>
#include <vector>
using namespace dial;
int main() {
    // Replay the actual panel windows, including pixels between two changed digits.
    std::vector<uint16_t> src(diameter * diameter), reference(src), seen(src), dst(src), expected(src);
    for (int level : {0, 120, -455, 900}) {
        FaceAnimation cache;
        Glass glass;
        int patches = 0;
        for (int i = 0; i < 360; ++i) {
            auto s = sample(0);
            s.drive.speed = i < 251 ? i : i%3 == 0 ? missing : i%3 == 1 ? 8 : 180;
            s.drive.gear = i == 40 ? 'R' : i == 41 ? '-' : 'D';
            s.battery.soc = i == 51 ? missing : i < 150 ? 72 : 9;
            s.battery.km = i < 73 ? 356 : 355;
            const bool demo = i > 45, range = i >= 60 && i < 80;
            const int tint = i >= 106 ? 0x00dbff : 0;
            int x = i < 32 ? 0 : i%5 == 1 ? -340 : i%5 == 2 ? 340 : i*43%180 - 90;
            int y = i < 32 ? 0 : i%5 == 1 ? 340 : i*59%250 - 125;
            Paint patch(src.data(), diameter, x, y), full(reference.data(), diameter, x, y);
            patch.incremental = true;
            patch.level = level;
            cache.lightBadge = i >= 84 && i < 90;
            drawDrive(patch, s, matrixFace, demo, range, &cache, i*17, tint);
            drawDrive(full, s, matrixFace, demo, range, nullptr, i*17, tint);
            if (cache.lightBadge) {
                patch.rect(166, 24, 134, 47, 20, slab);
                full.rect(166, 24, 134, 47, 20, slab);
            }
            assert(src == reference);
            glass.index(reference.data(), diameter);
            glass.draw(reference.data(), expected.data(), diameter, Pose{level});
            if (cache.partial) {
                ++patches;
                auto damage = cache.updateMask;
                if (level)
                    glass.rotateWindows(src.data(), dst.data(), diameter, Pose{level}, damage);
                else
                    damage.copyTo(src.data(), dst.data(), diameter);
                damage.copyTo(dst.data(), seen.data(), diameter);
            } else seen = expected;
            assert(seen == expected);
        }
        assert(patches > 330);
        std::cout << "PASS matrix 360 frames, level=" << level << ", patches=" << patches << "\n";
    }
}
