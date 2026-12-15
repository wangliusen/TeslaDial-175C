#include "face_device.hpp"
#include "nvs.h"
namespace dial {
namespace {
// The UI task owns all changes. No writes to pairing, calibration or vehicle state.
nvs_handle_t db = 0;
bool storage = false;
constexpr const char *keys4[] = {"slot0", "slot1", "slot2", "slot3"};
static_assert(capacity - builtins == 4);
struct ColorRecord {
    char id[24];
    FaceColors colors;
};
constexpr size_t singleColorSize = offsetof(ColorRecord, colors) + sizeof(uint32_t);
static_assert(singleColorSize == 28 && sizeof(ColorRecord) == 40);
// Preserve the original ink3..6 keys for all four legacy user slots.
constexpr const char *colorKeys[] = {"ink0",  "ink1", "ink2", "ink7", "ink8",
                                     nullptr, "ink3", "ink4", "ink5", "ink6"};
static_assert(matrixFace == 3 && retroFace == 4 && colorKeys[speedFace] == nullptr);
static_assert(sizeof colorKeys / sizeof *colorKeys == capacity);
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
    uint8_t gravity = 1;
    if (nvs_get_u8(db, "dot_gravity", &gravity) == ESP_OK && gravity <= 1)
        u.setMatrixGravity(gravity != 0);
    Ui::Colors colors{};
    for (int i = 0; i < shelf().size(); ++i) {
        if (!colorKeys[i])
            continue;
        ColorRecord entry{};
        size_t n = sizeof entry;
        if (nvs_get_blob(db, colorKeys[i], &entry, &n) != ESP_OK ||
            std::strncmp(entry.id, shelf().at(i).id, sizeof entry.id) || !entry.colors.valid())
            continue;
        if (n == singleColorSize)
            colors[i] = FaceColors(entry.colors.accent);
        else if (i == retroFace && n == sizeof entry)
            colors[i] = entry.colors;
    }
    u.restoreColors(colors);
    char id[24]{};
    size_t len = sizeof id;
    if (nvs_get_str(db, "active", id, &len) == ESP_OK)
        u.selectFace(shelf().lookup(id));
}
void saveMatrixGravity(Ui &u) {
    if (!u.demo())
        u.saveResult(storage && nvs_set_u8(db, "dot_gravity", u.matrixGravity()) == ESP_OK &&
                     nvs_commit(db) == ESP_OK);
}
void saveFaceColor(Ui &u) {
    if (!u.savingColor() || u.demo() || !colorKeys[u.face()])
        return;
    ColorRecord entry{};
    const int i = u.face();
    std::memcpy(entry.id, shelf().at(i).id, sizeof entry.id);
    entry.colors = u.draftPalette();
    const size_t size = i == retroFace ? sizeof entry : singleColorSize;
    u.colorSaved(storage && nvs_set_blob(db, colorKeys[i], &entry, size) == ESP_OK &&
                 nvs_commit(db) == ESP_OK);
}
void saveFaceChoice(Ui &u, int oldIndex, bool wasDemo) {
    if (!u.demo() && !wasDemo && oldIndex != u.face()) {
        u.faceSaved(storage && nvs_set_str(db, "active", shelf().at(u.face()).id) == ESP_OK &&
                    nvs_commit(db) == ESP_OK);
    }
}
} // namespace dial
