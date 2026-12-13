#include "face_device.hpp"
#include "nvs.h"
namespace dial {
namespace {
// The UI task owns all changes. No writes to pairing, calibration or vehicle state.
nvs_handle_t db = 0;
bool storage = false;
constexpr const char *keys4[] = {"slot0", "slot1", "slot2", "slot3"};
static_assert(capacity - builtins == 4);
} // namespace
void startFaces(Ui &u) {
    storage = nvs_open("dialfaces", NVS_READWRITE, &db) == ESP_OK;
    if (!storage) {
        u.faceSaved(false);
        return;
    }
    for (int i = builtins; i < capacity; ++i) {
        FacePack face{};
        size_t n = sizeof face;
        if (nvs_get_blob(db, keys4[i - builtins], &face, &n) != ESP_OK || n != sizeof face ||
            !shelf().set(i, face))
            break;
    }
    char id[24]{};
    size_t len = sizeof id;
    if (nvs_get_str(db, "active", id, &len) == ESP_OK)
        u.selectFace(shelf().lookup(id));
}
void saveFaceChoice(Ui &u, int oldIndex, bool wasDemo) {
    if (!u.demo() && !wasDemo && oldIndex != u.face()) {
        u.faceSaved(storage && nvs_set_str(db, "active", shelf().at(u.face()).id) == ESP_OK &&
                    nvs_commit(db) == ESP_OK);
    }
}
} // namespace dial
