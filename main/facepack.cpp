#include "facepack.hpp"
#include <cstring>
#include <cassert>
#include <bit>
namespace dial {
namespace {
static_assert(std::endian::native == std::endian::little);
bool between(uint32_t v, uint32_t lo, uint32_t hi) {
    return v >= lo && v <= hi;
}
bool digit(char c) {
    return c >= '0' && c <= '9';
}
bool lower(char c) {
    return c >= 'a' && c <= 'z';
}
bool token(const char *s, int n, bool id) {
    for (int i = 0; i < n; ++i) {
        char c = s[i];
        if (!c)
            return i > 0;
        if (lower(c) || (!id && ((c >= 'A' && c <= 'Z') || digit(c))))
            continue;
        if (!i || !(digit(c) || c == '-' || c == '_' || c == '.' || (!id && c == ' ')))
            return false;
    }
    return false;
}
uint32_t crc32(const uint8_t *p, int n) {
    uint32_t v = 0xffffffff;
    while (n--) {
        v ^= *p++;
        for (int i = 0; i < 8; ++i)
            v = (v >> 1) ^ ((v & 1) ? 0xedb88320u : 0u);
    }
    return ~v;
}
bool baseFont(uint32_t n) {
    return n == 112 || n == 160 || n == 212;
}
bool check(const Layer &l) {
    if (l.color > 0xffffff)
        return false;
    if (l.kind <= EnergyLayer &&
        ((l.color >> 16) * 213 + ((l.color >> 8) & 255) * 715 + (l.color & 255) * 72) < 100000)
        return false;
    const auto x = l.x, y = l.y, w = l.w, h = l.h;
    bool source = l.source <= 5 && between(l.extent, 1, 2000);
    switch (l.kind) {
    case SpeedLayer:
        return between(x, 217, 249) && between(y, 177, 210) && (baseFont(w) || (w == 232 && y <= 202)) &&
               baseFont(h) && h <= w;
    case GearLayer:
        return between(x, 172, 294) && between(y, 55, 90) && h <= 2;
    case EnergyLayer:
        return between(x, 203, 263) && between(y, 369, 391) && (w == 30 || w == 40 || w == 52);
    case PowerLayer:
        return between(x, 210, 256) && between(y, 295, 315) && between(w, 110, 300) && h <= 1;
    case ArcLayer:
        return between(w, 10, 228) && between(h, 1, 18) && l.a < 360 && between(l.b, 1, 360) && source;
    case TickLayer:
        return between(w, 24, 228) && between(h, 2, 20) && l.a < 360 && between(l.b, 1, 360) &&
               between(l.extent, 2, 72);
    case BarLayer:
        return x < 466 && y < 466 && between(w, 1, 466) && between(h, 1, 80) && l.a <= 40 && source;
    case ClockLayer:
        return between(x, 102, 364) && between(y, 56, 297);
    default:
        return false;
    }
}
} // namespace
bool MotionSpec::valid() const {
    auto bright = [](uint32_t c) {
        return c <= 0xffffff && (c >> 16) * 213 + ((c >> 8) & 255) * 715 + (c & 255) * 72 >= 100000;
    };
    if (!between(height, 112, 212) || !between(triple, 96, 160) || triple > height || stagger > 32 ||
        depth > 200 || amplitude > 200 || fadeMs > 400 || park > 1 || reverseLayout > 1 ||
        (energySize != 30 && energySize != 40 && energySize != 52) || ticks > 120 || needle > 1 ||
        !between(maxSpeed, 40, 320) || glow > 100 || !bright(top) || !bright(bottom) || scale > 0xffffff ||
        !between(stops, 1, 10) || custom > 1 || blackBase > 1 || digitsOnly > 1)
        return false;
    for (auto v : padding)
        if (v)
            return false;
    for (unsigned i = 0; i < 10; ++i) {
        const auto &p = colors[i];
        if (i >= stops) {
            if (p.speed || p.color)
                return false;
        } else if (p.color > 0xffffff || p.speed > 320 || (i ? p.speed <= colors[i - 1].speed : p.speed != 0))
            return false;
    }
    return true;
}
bool FacePack::valid() const {
    if ((magic != 0x31464454 && !motion()) || !between(revision, 1, 65535) || !token(id, sizeof id, true) ||
        !token(name, sizeof name, false) || !between(count, 3, 16) ||
        crc != crc32(reinterpret_cast<const uint8_t *>(this), offsetof(FacePack, crc)))
        return false;
    if (motion()) {
        const auto m = spec();
        if (count != 16 || !m.valid())
            return false;
        for (unsigned i = 0; i < 11; ++i) {
            unsigned bits = 0;
            for (unsigned y = 0; y < 20; ++y)
                bits |= mask(i, y);
            if (bool(bits) != bool(m.custom))
                return false;
        }
        return true;
    }
    unsigned seen = 0;
    for (unsigned i = 0; i < count; i++) {
        const auto &l = layers[i];
        if (!check(l))
            return false;
        const unsigned bit = 1u << l.kind;
        if ((seen & bit) && (l.kind <= PowerLayer || l.kind == ClockLayer))
            return false;
        seen |= bit;
    }
    if ((seen & 14) != 14)
        return false;
    auto &speed = *find(SpeedLayer);
    auto &gear = *find(GearLayer);
    auto power = find(PowerLayer);
    // Leave room for the mandatory readings. Sizes are fixed glyph atlas sizes.
    auto half = (speed.w * 41 + 99) / 100;
    return gear.y + 27 + half <= speed.y && (!power || speed.y + half + 5 <= power->y);
}
const Layer *FacePack::find(uint32_t k) const {
    if (motion())
        return nullptr;
    for (unsigned i = 0; i < count; i++)
        if (layers[i].kind == k)
            return layers + i;
    return nullptr;
}
FaceShelf::FaceShelf() {
#if !defined(__wasm__) || !defined(TESLADIAL_PREVIEW_FACES)
#include "catalog.inc"
    static_assert(sizeof(bundled) == sizeof(FacePack) * builtins);
    for (int i = 0; i < builtins; i++) {
        std::memcpy(&entries_[i], bundled[i], sizeof(FacePack));
        assert(entries_[i].valid());
    }
#endif
}
int FaceShelf::size() const {
    int n = preloaded;
    while (n < capacity && entries_[n].magic)
        ++n;
    return n;
}
int FaceShelf::lookup(const char *id) const {
    for (int i = 0; i < size(); ++i)
        if (!std::strcmp(entries_[i].id, id))
            return i;
    return -1;
}
int FaceShelf::target(const FacePack &f, int fallback) const {
    if (!f.valid())
        return -1;
    int i = lookup(f.id);
    if (i >= 0)
        return i >= builtins ? i : -1;
    if (size() < capacity)
        return size();
    return fallback >= builtins && fallback < capacity ? fallback : -1;
}
bool FaceShelf::set(int slot, const FacePack &f) {
    // target() allows appending a web preset once, then protects its ID and slot.
    if (slot < preloaded || slot >= capacity || target(f, slot) != slot)
        return false;
    entries_[slot] = f;
    return true;
}
FaceShelf &shelf() {
    static FaceShelf value;
    return value;
}
} // namespace dial
