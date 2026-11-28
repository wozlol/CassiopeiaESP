#include <stdio.h>
#include <string.h>
#include "a11_keys.h"
#include "app_camera.h"
#include "app_switch.h"
#include "esp_bit_defs.h"
#include "esp_sleep.h"
#include "settings.h"

bool app_camera_wake(void) {
    if (!(esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_EXT1))) return false;   // woken from Off by the On key
    uint16_t codes[16];
    int n = a11_keys_wake_held(codes, 16), m = 0;
    for (int i = 0; i < n; i++) m |= codes[i] == A11_HID_LEFT_SHIFT ? 1 : codes[i] == A11_HID_LEFT_CTRL ? 2 : codes[i] == A11_HID_LEFT_ALT ? 4 : codes[i] == A11_HID_LEFT_GUI ? 8 : 0;
    return n >= 0 && m == 2 && settings_get("wakemask", 2 | 8) != 2;   // Ctrl alone, unless the secret unlock press of the terminal is Ctrl alone
}
void app_camera_request(void) {
    settings_set("camreq", 1);
    if (!app_switch("library")) settings_set("camreq", 0);   // no Library installed: the program starts as it always did
}
bool app_camera_take_request(void) {
    bool r = settings_get("camreq", 0) != 0;
    if (r) settings_set("camreq", 0);
    return r;
}
void app_camera_folder(char *out, size_t cap) {
    settings_get_str("camdir", out, cap);
    if (!out[0]) snprintf(out, cap, "%s", CAMERA_FOLDER_DEFAULT);
}
void app_camera_set_folder(const char *path) { settings_set_str("camdir", path); }

void app_camera_remember(const char *file, const char *folder, uint32_t card, bool sleeping) {
    if (file) {
        settings_set_str("camfile", file);
        settings_set_str("camwhere", folder);
        settings_set("camcard", (int32_t)card);
    }
    settings_set("camsleep", file && sleeping ? 1 : 0);
}
bool app_camera_resume(void) {
    bool was = settings_get("camsleep", 0) != 0;
    if (was) settings_set("camsleep", 0);   // used up, a start by reset or crash later does not jump anywhere
    return was && (esp_sleep_get_wakeup_causes() & BIT(ESP_SLEEP_WAKEUP_EXT1));
}
bool app_camera_last(char *file, size_t cap, const char *folder, uint32_t card) {
    file[0] = 0;
    char where[160];
    settings_get_str("camwhere", where, sizeof where);
    if (strcmp(where, folder) != 0 || (uint32_t)settings_get("camcard", 0) != card) return false;   // another folder, or another card
    settings_get_str("camfile", file, cap);
    return file[0] != 0;
}
