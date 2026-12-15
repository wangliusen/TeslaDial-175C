#include "faces.hpp"
#include "motion_face.hpp"
#include "matrix_face.hpp"
#include "retro_face.hpp"
#include "speed_face.hpp"
#include <cstdio>
#include <cmath>

#if !defined(__wasm__)
#include "halo.hpp"
#ifdef ESP_PLATFORM
#include "halo_worker.hpp"
#include "panel.hpp"
#endif
#endif

namespace dial {
using std::string;
#if defined(__wasm__) && defined(TESLADIAL_PREVIEW_FACES)
// Browser-only surface. Its projected reading supplies the same touch bounds.
EnergyArea previewSurface(int index, const Snapshot &s, bool range, bool over, bool alert, bool footer, uint32_t fixedColor);
#else
// The UI task owns the renderer. Keep the mesh between frames and drop it during phone setup.
static halo::Renderer renderer;
#ifdef ESP_PLATFORM
void pauseHalo() {
    // Dispatch is synchronous. LCD DMA only reads the finished RGB565 frame.
    renderer.reset();
}
#endif
static EnergyArea haloSurface(Paint &g, const Snapshot &s, bool range, uint32_t fixedColor) {
    static_assert(halo::side == diameter);
#include "halo_theme.inc"
    halo::Input input;
    input.hueOffset = hueOffset;
    input.accent = fixedColor ? fixedColor : accent;
    input.fixedTint = fixedColor != 0;
    input.speed = s.drive.speed;
    input.gear = s.drive.gear;
    input.soc = s.battery.soc;
    input.km = s.battery.km;
    input.range = range;
    input.energyArc = false;
    input.alert = s.drive.speed == missing;
    input.tiltX = g.tiltX;
    input.tiltY = g.tiltY;
    input.level = g.level;
    input.retained = g.haloFrame != HaloFrame::Native && g.incremental && !g.level && !g.tiltX && !g.tiltY;
    input.speedOnly = g.haloFrame == HaloFrame::Speed;
#ifdef ESP_PLATFORM
    // A perspective transform can sample outside the panel crop.
    input.insets = input.retained ? nullptr : panel::crop.x;
    input.prewarm = true;
    constexpr auto split = HaloWorker::dispatch;
#else
    constexpr auto split = nullptr;
#endif
    auto frame = renderer.render(g.frameBuffer(), g.rowStride(), input, split);
    return frame ? EnergyArea{frame.tapY, 83, 40, frame.tapX} : EnergyArea{};
}
#endif
Snapshot sample(int scene) {
    Snapshot s;
    s.stage = Stage::Live;
    const int index = std::clamp(scene, 0, sceneCount - 1);
    constexpr int speeds[] = {88, 4, 0, 0};
    s.drive.speed = speeds[index];
    s.drive.gear = "DRNP"[index];
    s.battery = {72, 356};
    return s;
}
static int filled(const Layer &l, const Snapshot &s, int dimension) {
    if (!l.source)
        return dimension;
    const int v = s.drive.speed;
    return (std::clamp(v, 0, int(l.extent)) * dimension + int(l.extent) / 2) / int(l.extent);
}
static void background(Paint &g, const Layer &l, const Snapshot &s) {
    // v1 files can still contain legacy layers. Only fixed and speed sources are visible.
    if (l.source > 1)
        return;
    const auto color = rgb(l.color);
    switch (l.kind) {
    case ArcLayer:
        g.arc(l.w, l.h, l.a, filled(l, s, l.b), color);
        break;
    case TickLayer:
        for (unsigned i = 0; i < l.extent; i++) {
            const auto a = (l.a + l.b * float(i) / (l.extent - (l.b < 360 ? 1 : 0))) * .01745329252f;
            float dx = std::sin(a), dy = -std::cos(a);
            for (unsigned j = 0; j < l.h; ++j)
                g.rect(int(233 + dx * (l.w - j)) - 1, int(233 + dy * (l.w - j)) - 1, 2, 2, 0, color);
        }
        break;
    case BarLayer:
        g.rect(int(l.x) - int(l.w / 2), int(l.y) - int(l.h / 2), filled(l, s, l.w), l.h, l.a, color);
        break;
    default:
        break;
    }
}

EnergyArea drawDrive(Paint &g, const Snapshot &s, int faceIndex, bool demo, bool range,
                     FaceAnimation *animation, int64_t now, FaceColors colors) {
    EnergyArea hit;
    const auto &d = s.drive;
    if (faceIndex == speedFace) {
        // Full paint also serves as the reference for the wire-order path.
        g.rect(0, 0, diameter, diameter, 0, black);
        const auto reading = speed::Reading::from(d.speed);
        g.label(speed::cx, speed::cy, reading.count ? std::to_string(d.speed) : "--", speed::font, 0xffff,
                speed::gap(reading.count));
        g.label(233, 342, "km/h", 30, rgb(0xbcc7cf), 2);
        if (demo)
            g.label(233, 76, "演示 >", 18, amber);
        if (animation) {
            animation->current = d.speed;
            animation->lastDemo = demo;
            animation->cached = true;
        }
        return {};
    }
    const auto &face = shelf().at(faceIndex);
    if (faceIndex == retroFace)
        return retro::draw(g, s, range, demo, colors, animation, now);
    const auto fixedColor = colors.accent;
    if (faceIndex == matrixFace)
        return matrix::draw(g, s, range, demo, fixedColor, animation);
    if (face.motion()) {
        g.projected = g.level == 0;
        hit = kinetic::draw(g, s, face, range, animation, now, fixedColor);
        if (demo)
            g.label(349, 127, "演示 >", 18, amber);
        return hit;
    }
#if defined(__wasm__) && defined(TESLADIAL_PREVIEW_FACES)
    g.rect(0, 0, diameter, diameter, 0, black);
    if (faceIndex == haloFace)
        hit = previewSurface(faceIndex, s, range, false, d.speed == missing, false, fixedColor);
#else
    if (faceIndex == haloFace)
        hit = haloSurface(g, s, range, fixedColor);
#endif
    g.projected = hit.halfWidth > 0;
    if (!g.projected) {
        // A failed Halo allocation falls back to Jade without stale pixels.
        const int layout = faceIndex == haloFace ? jadeFace : faceIndex;
        const auto &pack = shelf().at(layout);
        const auto &speed = *pack.find(SpeedLayer);
        const auto &gear = *pack.find(GearLayer);
        const auto &energy = *pack.find(EnergyLayer);
        const int value = range ? s.battery.km : s.battery.soc;
        const auto ink = value == missing                           ? grey
                         : s.battery.soc >= 0 && s.battery.soc < 15 ? amber
                                                                    : rgb(fixedColor ? fixedColor : energy.color);

        // Only the built-in Jade layout has three disjoint, fixed bands.
        // Fallbacks and user layouts can contain arbitrary overlapping layers.
        auto *cache = faceIndex == jadeFace && animation ? &animation->jade : nullptr;
        const bool partial = cache && g.incremental && animation->cached && cache->source == g.frameBuffer();
        if (cache) {
            animation->partial = partial;
            animation->cached = g.incremental;
            animation->updateMask = {};
        }
        if (!partial)
            g.rect(0, 0, diameter, diameter, 0, black);
        auto clearBand = [&](int left, int top, int right, int bottom) {
            if (!partial)
                return;
            g.rect(left, top, right - left, bottom - top, 0, black);
            for (int y = top; y < bottom; y += panel::rows)
                animation->updateMask.mark(y, left, right);
        };
        const bool header = !partial || cache->gear != d.gear || cache->accent != fixedColor ||
                            cache->demo != demo || cache->badge || animation->lightBadge;
        if (header) {
            clearBand(128, 12, 400, 96);
            for (unsigned i = 0; i < pack.count; i++) {
                auto layer = pack.layers[i];
                if (fixedColor && layout == jadeFace && layer.kind == BarLayer)
                    layer.color = layer.w == 16 ? fixedColor : (fixedColor & 0xfcfcfc) >> 2;
                background(g, layer, s);
            }
            const auto color = d.gear == 'R'   ? amber
                               : d.gear == '-' ? grey
                                               : rgb(fixedColor ? fixedColor : gear.color);
            const int x = demo && gear.x > 239 ? 233 : int(gear.x), y = gear.y;
            const bool pill = !gear.h || d.gear == 'R';
            g.rect(x - 39, y - 26, 78, 53, 17, pill ? color : gear.h == 1 ? color : black);
            if (gear.h == 1 && !pill)
                g.rect(x - 36, y - 23, 72, 47, 14, black);
            g.label(x, y, string(1, d.gear), 40, pill ? black : color);
        }
        if (!partial || cache->speed != d.speed) {
            auto text = [](int v) { return v == missing ? string("--") : std::to_string(v); };
            auto size = [&](int v) { return v >= 100 ? speed.h : speed.w; };
            const int font = size(d.speed);
            const auto color = d.speed == missing ? grey : rgb(speed.color);
            if (partial)
                g.replaceNumber(speed.x, speed.y, text(cache->speed), size(cache->speed), text(d.speed), font,
                                color, -5, animation->updateMask);
            else
                g.label(speed.x, speed.y, text(d.speed), font, color, font >= 200 ? -5 : -3);
        }
        if (!partial || cache->energy != value || cache->ink != ink || cache->range != range) {
            clearBand(96, 336, 370, 420);
            const auto label = (value == missing ? "-" : std::to_string(value)) + (range ? " km" : "%");
            g.label(energy.x, energy.y, label, energy.w, ink, energy.w >= 52 ? -1 : 0);
        }
        hit = {int(energy.y), energy.w >= 48 ? 115 : 94, 39, int(energy.x)};
        if (demo && header)
            g.label(337, 66, "演示 >", 18, amber);
        if (cache)
            *cache = {g.frameBuffer(),       d.speed,   value, ink, d.gear, range, demo,
                      animation->lightBadge, fixedColor};
    } else if (demo) {
        g.label(233, 113, "演示 >", 18, amber);
    }
    return hit;
}
} // namespace dial
