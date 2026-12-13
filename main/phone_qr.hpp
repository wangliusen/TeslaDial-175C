#pragma once
#include "phone.hpp"
#include "src/libs/qrcode/qrcodegen.h"
#include <cstdio>
namespace dial::portal {
inline bool encodeWifi(const char *ssid, const char *password, PhoneCode &bitmap) {
    // Generated credentials use only ASCII letters, digits and hyphens.
    char text[64]{};
    int n = std::snprintf(text, sizeof text, "WIFI:T:WPA;S:%s;P:%s;;", ssid, password);
    constexpr int version = 4, len = qrcodegen_BUFFER_LEN_FOR_VERSION(version);
    uint8_t tmp[len], qr[len];
    if (n <= 0 || n >= int(sizeof text) ||
        !qrcodegen_encodeText(text, tmp, qr, qrcodegen_Ecc_MEDIUM, version, version, qrcodegen_Mask_AUTO,
                              true) ||
        qrcodegen_getSize(qr) != PhoneCode::side)
        return false;
    bitmap = {};
    for (int y = 0; y < PhoneCode::side; ++y)
        for (int x = 0; x < PhoneCode::side; ++x)
            if (qrcodegen_getModule(qr, x, y))
                bitmap.set(y * PhoneCode::side + x);
    return true;
}
} // namespace dial::portal
