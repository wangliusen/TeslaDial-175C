#pragma once
#include "motion.hpp"
#include "panel.hpp"
#include "../render/halo_a3d/lens.hpp"
namespace dial {
struct Point {
    int x, y;
};
// The display, hit test and web annotation coordinates share one camera.
class Glass {
    static constexpr int block = 16, count = (diameter + block - 1) / block;
    static_assert(count < 32);
    uint32_t occupied_[count]{};
    int c_ = 65536, s_ = 0, dx_ = 0, dy_ = 0;
    struct Lens {
        float nx, ny; // gradient of depth in the face
        float hx, hy; // same direction after in-plane leveling
        float cosine, sine, k, scale, shortScale;
    } lens_{};
    halo::Lens halo_{};
    bool haloView_ = false;
    Point inverseFixed(int x, int y) const;
    void sampleWindows(const uint16_t *src, uint16_t *dst, int stride, const panel::Damage &windows,
                       bool smooth);
    void markQuad(panel::Damage &out, Point a, Point b, Point c, Point d) const;
    panel::Damage lastInstruments_{}, haloLive_{};
    int haloCursor_ = 0;
    bool haloChanging_ = false;
    void perspective(const uint16_t *src, uint16_t *dst, int stride);
    void clipFace(uint16_t *dst, int stride) const;
    bool empty(int minU, int maxU, int minV, int maxV) const;

  public:
    // Set up touch inversion without resampling a directly projected image.
    void set(Pose pose);
    void index(const uint16_t *src, int stride);
    Point touch(int x, int y) const;
    Point project(int x, int y) const;
    // Requires a complete retained source and an unchanged installation angle.
    panel::Damage rotateDamage(const uint16_t *src, uint16_t *dst, int stride, Pose pose,
                               const panel::Damage &input);
    // Draw an already projected set of panel windows.
    void rotateWindows(const uint16_t *src, uint16_t *dst, int stride, Pose pose,
                       const panel::Damage &output);
    panel::Damage scan(const uint16_t *src, uint16_t *dst, int stride, Pose pose, int field);
    panel::Damage haloScan(const uint16_t *src, uint16_t *dst, int stride, Pose pose, int speed, bool whole,
                           bool changing);
    // At a fixed pose reproject only the old and new instruments. During
    // motion the live instruments are independent of alternating scale strips.
    panel::Damage instruments(const uint16_t *src, uint16_t *dst, int stride, Pose pose,
                              const panel::Damage &damage, const panel::Instruments &parts,
                              bool full, bool moving, int field);
    void draw(const uint16_t *src, uint16_t *dst, int stride, Pose pose);
};
} // namespace dial
