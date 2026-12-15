#pragma once
#include <cstdint>
#include <cstddef>
#include <cstring>
namespace dial {
enum Kind : uint32_t {
    SpeedLayer = 1,
    GearLayer,
    EnergyLayer,
    PowerLayer,
    ArcLayer,
    TickLayer,
    BarLayer,
    ClockLayer
};
struct Layer {
    uint32_t kind, x, y, w, h, a, b, source, extent, color;
};
// TDF2 keeps the existing storage slot size. The first 200 bytes
// describe a kinetic layout, followed by eleven 16x20 bitmaps (0..9,P).
constexpr uint32_t motionMagic = 0x32464454;
struct MotionSpec {
    uint32_t height, triple, stagger, depth, amplitude, fadeMs, park, reverseLayout, energySize;
    uint32_t ticks, needle, maxSpeed, glow, top, bottom, scale, stops, custom, blackBase, digitsOnly;
    struct Stop {
        uint32_t speed, color;
    } colors[10];
    uint32_t padding[10];
    bool valid() const;
};
static_assert(sizeof(MotionSpec) == 200 && offsetof(MotionSpec, colors) == 80);
// Little-endian data record. Always validate before registering, including at boot.
struct FacePack {
    uint32_t magic, revision;
    char id[24], name[12];
    uint32_t count;
    Layer layers[16];
    uint32_t crc;
    bool motion() const { return magic == motionMagic; }
    MotionSpec spec() const {
        MotionSpec out;
        std::memcpy(&out, layers, sizeof out);
        return out;
    }
    uint16_t mask(unsigned glyph, unsigned row) const {
        uint16_t bits;
        std::memcpy(&bits,
                    reinterpret_cast<const unsigned char *>(layers) + sizeof(MotionSpec) + glyph * 40 + row * 2,
                    2);
        return bits;
    }
    bool valid() const;
    const Layer *find(uint32_t kind) const;
};
static_assert(sizeof(FacePack) == 692 && offsetof(FacePack, crc) == 688);
#if defined(__wasm__) && defined(TESLADIAL_PREVIEW_FACES)
// The browser registers its own presets in order before rendering the first frame.
constexpr int builtins = TESLADIAL_PREVIEW_FACES;
constexpr int preloaded = 0;
// The browser has no LCD transport and adds Summer after its four presets.
constexpr int matrixFace = 2, retroFace = 3, speedFace = -1;
static_assert(builtins == 4);
#else
constexpr int summerFace = 2, matrixFace = 3, retroFace = 4, speedFace = 5;
constexpr int builtins = speedFace + 1;
constexpr int preloaded = builtins;
#endif
constexpr int capacity = builtins + 4;
constexpr int haloFace = 0, jadeFace = 1;
constexpr bool fixedFace(int index) {
    return index == jadeFace || index == speedFace;
}
class FaceShelf {
    FacePack entries_[capacity]{};

  public:
    FaceShelf();
    int size() const;
    int lookup(const char *id) const;
    int target(const FacePack &face, int fallback = -1) const;
    bool set(int slot, const FacePack &face);
    const FacePack &at(int i) const { return entries_[i >= 0 && i < size() ? i : 0]; }
};
FaceShelf &shelf();
} // namespace dial
