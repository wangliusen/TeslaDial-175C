#pragma once
#include "model.hpp"
#include <string_view>

namespace dial::portal {
// Only the short-lived local form is accepted. Decode the field precisely
// once. Reject extra fields, embedded NULs, truncated and ambiguous values.
inline bool parseForm(std::string_view form, std::string_view token, char (&vin)[18]) {
    if (token.size() != 32 || !form.starts_with("token=") || form.substr(6, token.size()) != token)
        return false;
    form.remove_prefix(6 + token.size());
    if (!form.starts_with("&vin="))
        return false;
    form.remove_prefix(5);
    char draft[18]{};
    size_t used = 0;
    auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i < form.size(); ++i) {
        char c = form[i];
        if (c == '+')
            continue;
        if (c == '%') {
            if (i + 2 >= form.size())
                return false;
            int hi = hex(form[i + 1]), lo = hex(form[i + 2]);
            if (hi < 0 || lo < 0)
                return false;
            c = char(hi * 16 + lo);
            i += 2;
        }
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '-')
            continue;
        if (used == 17 || !c)
            return false;
        draft[used++] = c >= 'a' && c <= 'z' ? char(c - 'a' + 'A') : c;
    }
    if (!validVIN(draft))
        return false;
    std::memcpy(vin, draft, sizeof draft);
    return true;
}

// Single IN question only. Discard EDNS extras, never follow pointers from
// an untrusted query. For AAAA etc. return NOERROR with no records.
inline size_t answerDns(uint8_t *p, size_t size, size_t capacity) {
    if (size < 17 || size > capacity || p[2] & 0xfa || p[4] || p[5] != 1)
        return 0;
    size_t i = 12;
    while (i < size && p[i]) {
        if (p[i] > 63)
            return 0;
        i += 1 + p[i];
    }
    if (i + 5 > size || i >= 12 + 255 || p[i + 3] || p[i + 4] != 1)
        return 0;
    bool a = p[i + 1] == 0 && p[i + 2] == 1;
    i += 5;
    p[2] = 0x80 | (p[2] & 1);
    p[3] = 0x80;
    std::memset(p + 6, 0, 6);
    if (!a)
        return i;
    constexpr uint8_t answer[]{0xc0, 12, 0, 1, 0, 1, 0, 0, 0, 0, 0, 4, 192, 168, 4, 1};
    if (i + sizeof answer > capacity)
        return 0;
    p[7] = 1;
    std::memcpy(p + i, answer, sizeof answer);
    return i + sizeof answer;
}
} // namespace dial::portal
