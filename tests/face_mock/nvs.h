#pragma once
#include <cstring>
#include <string>
#include <map>
#include <cassert>
using nvs_handle_t = int;
constexpr int ESP_OK = 0, NVS_READWRITE = 1;
inline std::map<std::string, std::string> dbMock;
inline bool failSave = false;
inline int nvs_open(const char *label, int, nvs_handle_t *h) {
    assert(!std::strcmp(label, "dialfaces"));
    *h = 1;
    return 0;
}
inline int nvs_set_blob(int, const char *k, const void *buf, size_t size) {
    if (failSave)
        return -1;
    dbMock[k] = std::string(static_cast<const char *>(buf), size);
    return 0;
}
inline int nvs_get_blob(int, const char *k, void *buf, size_t *size) {
    auto it = dbMock.find(k);
    if (it == dbMock.end() || it->second.size() > *size)
        return -1;
    *size = it->second.size();
    std::memcpy(buf, it->second.data(), *size);
    return 0;
}
inline int nvs_set_str(int h, const char *k, const char *v) {
    return nvs_set_blob(h, k, v, std::strlen(v) + 1);
}
inline int nvs_get_str(int h, const char *k, char *v, size_t *n) {
    return nvs_get_blob(h, k, v, n);
}
inline int nvs_get_u8(int h, const char *key, uint8_t *v) {
    size_t size = 1;
    return nvs_get_blob(h, key, v, &size);
}
inline int nvs_set_u8(int h, const char *key, uint8_t v) {
    return nvs_set_blob(h, key, &v, 1);
}
inline int nvs_commit(int) {
    return 0;
}
