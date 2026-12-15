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
// The first word is the original per-face accent. Older single-color
// settings link the Retro needle and inner scale. Zero means factory ink.
struct FaceColors {
    uint32_t accent, outer, needle, digits;
    constexpr FaceColors(uint32_t tint = 0) : accent(tint), outer(0), needle(tint), digits(0) {}
    bool operator==(const FaceColors &) const = default;
    bool valid() const { return (accent | outer | needle | digits) <= 0xffffff; }
};
struct FaceAnimation {
    int current = missing, previous = missing;
    int64_t start = 0;
    float needleFrom = 0, drumFrom = 0;
    bool lastDemo = false;
    int lastCharge = missing;
    char gear = '-', lastGear = '-';
    bool fading = false, floating = false;
    bool cached = false, partial = false, lightBadge = false;
    struct JadeCache {
        const uint16_t *source = nullptr;
        int speed = missing, energy = missing;
        uint16_t ink = 0;
        char gear = '-';
        bool range = false, demo = false, badge = false;
        uint32_t accent = 0;
    } jade;
    struct MatrixCache {
        int dx = 0, dy = 0, km = missing;
        bool demo = false;
        uint32_t color = 0;
        const uint16_t *source = nullptr;
    } matrix;
    uint32_t plateCRC = 0;
    int plateSpeed = missing, bandsLeft = 0, labelY = -1, lastValue = missing;
    uint16_t lastTint = 0;
    FaceColors lastPalette{};
    const uint16_t *retroSource = nullptr;
    float lastNeedle = -1;
    panel::Instruments instruments{};
    bool lastRange = false;
    const uint16_t *needleEdges = nullptr;
    panel::Damage previousMask{}, updateMask{};
};
EnergyArea drawDrive(Paint &g, const Snapshot &s, int faceIndex, bool demo = false, bool range = false,
                     FaceAnimation *animation = nullptr, int64_t now = 0, FaceColors colors = {});
} // namespace dial
