#pragma once
#include "facepack.hpp"
namespace dial {
// Decode legacy frames only in desktop fixtures.
struct FaceReader {
    FacePack candidate{};
    int length = 0;
    enum Result { More, Complete, Bad };
    Result feed(char c);
};
inline FaceReader::Result FaceReader::feed(char c) {
    if (c == '\n') {
        int n = length;
        length = 0;
        return n == 0 ? More : n == 4 + int(2 * sizeof(FacePack)) && candidate.valid() ? Complete : Bad;
    }
    if (length < 0)
        return More;
    if (length < 4) {
        length = c == "TD1:"[length] ? length + 1 : -1;
        return More;
    }
    int pos = length - 4;
    int v = (c >= '0' && c <= '9') ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
    if (v < 0 || pos >= int(2 * sizeof(FacePack))) {
        length = -1;
        return More;
    }
    auto &b = reinterpret_cast<uint8_t *>(&candidate)[pos / 2];
    b = (pos & 1) ? (b | v) : (v << 4);
    ++length;
    return More;
}
} // namespace dial
