#include "app_bright.h"
#include "a11_keymap.h"
#include "display.h"
#include "settings.h"
#include "status_led.h"

static const int LEVELS[APP_BRIGHT_N] = {10, 25, 40, 60, 80, 100};
static bool dark;

int app_bright_percent(int idx) { return LEVELS[idx < 0 ? 0 : idx >= APP_BRIGHT_N ? APP_BRIGHT_N - 1 : idx]; }

void app_bright_apply(int idx) {
    if (idx < 0 || idx >= APP_BRIGHT_N) idx = APP_BRIGHT_N - 1;
    dark = false;
    display_set_backlight(LEVELS[idx]);
    status_led_set_brightness(LEVELS[idx]);
    settings_set("bl", idx);
}

void app_bright_button(int *idx, bool dimmer) {
    if (dimmer) {
        if (dark) { dark = false; *idx = APP_BRIGHT_N - 1; }
        else if (*idx <= 0) { dark = true; *idx = 0; }
        else (*idx)--;
    } else {
        if (dark) { dark = false; *idx = 0; }
        else if (*idx >= APP_BRIGHT_N - 1) { dark = true; *idx = APP_BRIGHT_N - 1; }
        else (*idx)++;
    }
    if (dark) {
        display_set_backlight(0);
        status_led_set_brightness(LEVELS[0]);   // the saved level stays as it was
    } else app_bright_apply(*idx);
}

bool app_bright_dark(void) { return dark; }

bool app_bright_wake(int *idx, uint16_t code) {
    if (!dark || code == A11_KEY_BACKLIGHT || code == A11_KEY_ON || code == A11_KEY_OFF) return false;
    *idx = 0;
    app_bright_apply(0);
    return true;
}
