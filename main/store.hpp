#pragma once
#include "adapters.h"
#include "model.hpp"
#include "mbedtls/platform_util.h"
#include "nvs.h"
#include "nvs_flash.h"
namespace dial {
// One atomic NVS record binds the private key to its VIN. Session counters
// live in RAM only. Never erase another namespace on initialization failure.
class Store final : public TeslaBLE::StorageAdapter {
    nvs_handle_t handle_ = 0;
    struct Record {
        char vin[18]{};
        uint8_t known = 0, version = 1;
        uint16_t size = 0;
        uint8_t bytes[512]{};
    } rec_;
    bool commitRecord() {
        bool ok =
            nvs_set_blob(handle_, "identity", &rec_, sizeof(rec_)) == ESP_OK && nvs_commit(handle_) == ESP_OK;
        if (!ok)
            fault = true;
        return ok;
    }

  public:
    bool fault = false;
    bool init(int &light) {
        if (nvs_flash_init() != ESP_OK || nvs_open("dial175", NVS_READWRITE, &handle_) != ESP_OK)
            return false;
        uint8_t l = 0;
        if (nvs_get_u8(handle_, "brightness", &l) == ESP_OK && l >= 10 && l <= 100)
            light = l;
        size_t size = sizeof(rec_);
        esp_err_t err = nvs_get_blob(handle_, "identity", &rec_, &size);
        if (err == ESP_ERR_NVS_NOT_FOUND)
            return true;
        return err == ESP_OK && size == sizeof(rec_) && rec_.version == 1 && !rec_.vin[17] &&
               validVIN(rec_.vin) && rec_.size > 0 && rec_.size <= sizeof(rec_.bytes);
    }
    Preferences prefs() const {
        Preferences p;
        size_t n = sizeof(p);
        if (nvs_get_blob(handle_, "prefs02", &p, &n) == ESP_OK && n == sizeof(p) && p.valid())
            return p;
        return {};
    }
    bool savePrefs(const Preferences &p) {
        return p.valid() && nvs_set_blob(handle_, "prefs02", &p, sizeof(p)) == ESP_OK &&
               nvs_commit(handle_) == ESP_OK;
    }
    bool setLight(int light) {
        return light >= 10 && light <= 100 && nvs_set_u8(handle_, "brightness", light) == ESP_OK &&
               nvs_commit(handle_) == ESP_OK;
    }
    bool hasKey() const { return rec_.size != 0; }
    bool known() const { return rec_.known == 1; }
    const char *vin() const { return rec_.vin; }
    bool select(const char *s) {
        if (!validVIN(s) || (hasKey() && std::strcmp(s, vin()) != 0))
            return false;
        std::memcpy(rec_.vin, s, 18);
        return true;
    }
    bool mark(bool live) {
        if (!hasKey())
            return false;
        if (live == known())
            return true;
        rec_.known = live;
        return commitRecord();
    }
    bool clear() {
        auto err = nvs_erase_key(handle_, "identity");
        if ((err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) || nvs_commit(handle_) != ESP_OK)
            return false;
        mbedtls_platform_zeroize(&rec_, sizeof(rec_));
        rec_.version = 1;
        return true;
    }
    bool save(const std::string &key, const std::vector<uint8_t> &data) override {
        if (key != "private_key")
            return true; // no persistent BLE sessions
        if (!validVIN(vin()) || data.empty() || data.size() > sizeof(rec_.bytes))
            return false;
        rec_.size = data.size();
        std::memcpy(rec_.bytes, data.data(), rec_.size);
        return commitRecord();
    }
    bool load(const std::string &key, std::vector<uint8_t> &buf) override {
        if (key != "private_key" || !hasKey())
            return false;
        buf.assign(rec_.bytes, rec_.bytes + rec_.size);
        return true;
    }
    bool remove(const std::string &key) override { return key != "private_key"; }
};
} // namespace dial
