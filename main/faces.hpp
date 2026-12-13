#pragma once
#include "paint.hpp"
#include "panel.hpp"
#include "facepack.hpp"
namespace dial {
constexpr int sceneCount = 4;
Snapshot sample(int scene);
#ifdef ESP_PLATFORM
void pauseHalo();
#endif
// Logical touch bounds of the reading in the last rendered frame.
struct EnergyArea {
    int cy = 0, halfWidth = 0, halfHeight = 0, cx = 233;
    bool contains(int x, int y) const {
        return halfWidth && x >= cx - halfWidth && x <= cx + halfWidth && y >= cy - halfHeight &&
               y <= cy + halfHeight;
    }
};
struct FaceAnimation {
    int current = missing, previous = missing;
    int64_t start = 0;
    char gear = '-', lastGear = '-';
    bool fading = false, floating = false;
    bool cached = false, partial = false, lightBadge = false;
    uint32_t plateCRC = 0;
    int plateSpeed = missing, bandsLeft = 0, labelY = -1, lastValue = missing;
    uint16_t lastTint = 0;
    bool lastRange = false;
    const uint16_t *needleEdges = nullptr;
    panel::Damage previousMask{}, updateMask{};
};
EnergyArea drawDrive(Paint &g, const Snapshot &s, int faceIndex, bool demo = false, bool range = false,
                     FaceAnimation *animation = nullptr, int64_t now = 0);
} // namespace dial
