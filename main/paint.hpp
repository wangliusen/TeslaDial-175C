#pragma once
#include "model.hpp"
#include <string>
namespace dial {
namespace panel {
struct Damage;
}
constexpr uint16_t rgb(unsigned c) {
    return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31);
}
constexpr uint16_t black = 0, snow = rgb(0xf5f8fa), mint = rgb(0x52efa8), grey = rgb(0x98a6ae),
                   slab = rgb(0x182127), line = rgb(0x303b42), deep = rgb(0x10382d), amber = rgb(0xffbd61),
                   coral = rgb(0xff7777);
class Paint {
    uint16_t *buf;
    int stride;

  public:
    // Volumetric faces consume this pose before drawing the shared overlays.
    int tiltX, tiltY;
    int level = 0;
    bool projected = false, incremental = false;
    Paint(uint16_t *p, int step, int tx = 0, int ty = 0) : buf(p), stride(step), tiltX(tx), tiltY(ty) {}
    uint16_t *frameBuffer() const { return buf; }
    int rowStride() const { return stride; }
    void rect(int left, int top, int w, int h, int radius, uint16_t color);
    void arc(int radius, int width, int start, int sweep, uint16_t color);
    void label(int cx, int cy, const std::string &text, int size, uint16_t color, int tracking = 0,
               int clipLeft = 0, int clipRight = diameter);
    void scaled(int cx,int cy,const std::string &str,int source,int size,uint16_t color,int track=0);
    void replaceNumber(int cx, int cy, const std::string &before, int oldSize, const std::string &after,
                       int size, uint16_t ink, int tracking, panel::Damage &damage);
};
} // namespace dial
