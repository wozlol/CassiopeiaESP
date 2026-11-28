#include "launcher_guard.h"
#include <stdlib.h>
#include <string.h>
#include "a11_keys.h"
#include "app_camera.h"
#include "display.h"
#include "status_led.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "settings.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "guard";
#define MAGIC 0x47554152UL
static RTC_NOINIT_ATTR struct { uint32_t magic, tries; } g;
static bool cold_start, deep_wake;   // how this run began
#define MOD_SHIFT 1
#define MOD_CTRL 2
#define MOD_ALT 4
#define MOD_GUI 8

static bool running_is(const char *name) {   // this program is the one built with that name
    esp_app_desc_t d;
    const esp_partition_t *p = esp_ota_get_running_partition();
    return p && esp_ota_get_partition_description(p, &d) == ESP_OK && !strcmp(d.project_name, name);
}

void launcher_guard_go_loader(void) {
    const esp_partition_t *f = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL);
    if (f) esp_ota_set_boot_partition(f);
    esp_restart();
}

// GUI and Esc together go back to the loader at once. A tiny hourglass shows in the lower left first, in case the jump takes a moment.
static void hourglass_then_loader(void) {
    static const uint8_t HG[9] = {0x7F, 0x41, 0x22, 0x14, 0x08, 0x14, 0x2A, 0x5D, 0x7F};
    enum { SC = 2, PAD = 4, W = 7 * SC + 2 * PAD, H = 9 * SC + 2 * PAD };
    uint16_t *px = heap_caps_calloc((size_t)W * H, 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (px) {
        for (int r = 0; r < 9; r++) for (int c = 0; c < 7; c++) if (HG[r] & (0x40 >> c))
            for (int dy = 0; dy < SC; dy++) for (int dx = 0; dx < SC; dx++) px[(PAD + r * SC + dy) * W + PAD + c * SC + dx] = 0xFFFF;
        display_raw(true);
        display_draw_pixels(6, 320 - H - 6, W, H, px);
        free(px);
    }
    ESP_LOGW(TAG, "GUI and Esc, back to the loader");
    launcher_guard_go_loader();
}

static void guard_task(void *arg) {
    bool healthy = false;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(30));
        int64_t now = esp_timer_get_time();
        if (!healthy && now > 20000000LL) { g.tries = 0; healthy = true; }   // it has been running for a while, not crashing
        // GUI held while the power comes on or the board is reset: straight to the loader
        static int held_polls;
        if (cold_start && now > 400000 && now < 4000000) {
            if (a11_keys_down(A11_HID_LEFT_GUI)) { if (++held_polls >= 14) { ESP_LOGW(TAG, "GUI held at start, back to the loader"); launcher_guard_go_loader(); } }
            else held_polls = 0;
        }
        // GUI held with On to wake from Off: the loader too, unless the secret unlock press is GUI alone
        static bool wake_checked;
        if (deep_wake && !wake_checked && now > 600000) {
            wake_checked = true;
            uint16_t codes[16];
            int n = a11_keys_wake_held(codes, 16), m = 0;
            for (int i = 0; i < n; i++) m |= codes[i] == A11_HID_LEFT_SHIFT ? MOD_SHIFT : codes[i] == A11_HID_LEFT_CTRL ? MOD_CTRL : codes[i] == 226 ? MOD_ALT : codes[i] == A11_HID_LEFT_GUI ? MOD_GUI : 0;
            int secret = settings_get("wakemask", MOD_CTRL | MOD_GUI);
            if (n >= 0 && m == MOD_GUI && secret != MOD_GUI) { ESP_LOGW(TAG, "GUI held with On, back to the loader"); launcher_guard_go_loader(); }
            // Ctrl held with On: the Library with the camera folder, from any program that has not done it itself
            if (n >= 0 && m == MOD_CTRL && secret != MOD_CTRL && !running_is("library")) { ESP_LOGW(TAG, "Ctrl held with On, the camera folder"); app_camera_request(); }
        }
        if (a11_keys_down(A11_HID_LEFT_GUI) && a11_keys_down(A11_HID_ESCAPE)) hourglass_then_loader();
    }
}

void launcher_guard_start(void) {
    esp_reset_reason_t r = esp_reset_reason();
    bool crash = r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT || r == ESP_RST_WDT || r == ESP_RST_BROWNOUT;
    if (g.magic != MAGIC) { g.magic = MAGIC; g.tries = 0; }
    else if (crash) g.tries++;
    else g.tries = 0;
    deep_wake = r == ESP_RST_DEEPSLEEP;
    cold_start = !crash && !deep_wake;
    ESP_LOGI(TAG, "reset reason %d, crashes in a row %u", (int)r, (unsigned)g.tries);
    if (g.tries >= 3) {
        ESP_LOGE(TAG, "this mode crashed three times in a row, starting the loader");
        g.tries = 0;
        launcher_guard_go_loader();
    }
    xTaskCreate(guard_task, "guard", 4096, NULL, 6, NULL);
}
