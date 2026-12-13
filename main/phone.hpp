#pragma once
#include "model.hpp"

namespace dial {
enum class PhoneStage { Start, Scan, Connected, Received, Expired, Failed };
// Version 4, 33 modules, 6 display pixels per module. Store a single
// immutable bitmap while the QR page owns it, never the plaintext password.
struct PhoneCode {
    static constexpr int side = 33;
    std::array<uint8_t, (side * side + 7) / 8> bits{};
    void set(int i) { bits[i / 8] |= uint8_t(1u << (i % 8)); }
    bool dark(int x, int y) const {
        int i = side * y + x;
        return bits[i / 8] & (1u << (i % 8));
    }
};
} // namespace dial
