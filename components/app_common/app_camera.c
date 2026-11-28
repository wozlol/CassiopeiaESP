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
