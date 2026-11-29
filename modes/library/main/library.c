// The Library program. No Wi-Fi, so all of the fast RAM is for reading, pictures and sound.
// It opens straight into the reader. The second row of the library list is Files, the whole card with pictures and sounds.
// The reader menu has the way back to the terminal (Mode 1), which restarts the handheld into it.
#include <stdio.h>
#include <string.h>
#include "a11_keys.h"
#include "app_camera.h"
#include "app_files.h"
#include "app_media.h"
#include "app_reader.h"
#include "app_sleep.h"
#include "app_switch.h"
#include "board.h"
#include "clipboard.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_littlefs.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "launcher_guard.h"
#include "sdcard.h"
#include "settings.h"
#include "status_led.h"
#include "themes.h"
#include "touch.h"

static const char *TAG = "library";
static const int BRIGHT[] = {10, 25, 40, 60, 80, 100};
static QueueHandle_t g_q, g_tq;
static int bright_idx;

// Files plays sounds with the same player the Library has always had.
static app_exit_t run_menu(void) { return reader_menu_modal(g_q, g_tq); }
static void play_sound(const char *path) { media_app_file(g_q, g_tq, path); }
// The Files row of the reader list. A text file chosen there comes back as a path for the reader to show.
static const char *run_files(void) {
    app_exit_t r = files_app(g_q, g_tq);
    if (r == APP_SLEEP) {   // Off was pressed inside Files, the sleep happens in the main loop after the reader notices
        a11_event_t ev = {.code = A11_KEY_OFF, .down = true};
        xQueueSendToFront(g_q, &ev, 0);
    }
    return files_take_doc();
}

// The Camera Folder row of the reader list, and the start of Ctrl and On.
static void camera_text(char *out, size_t cap) { char d[120]; app_camera_folder(d, sizeof d); snprintf(out, cap, "Camera Folder  %s", d); }
static void camera_open(void) {   // the folder as thumbnails, on the picture looked at last
    char d[120], p[200], pick[64];
    app_camera_folder(d, sizeof d);
    snprintf(p, sizeof p, "%s%s", SDCARD_MOUNT, strcmp(d, "/") ? d : "");
    if (!app_camera_last(pick, sizeof pick, d, sdcard_serial())) pick[0] = 0;
    files_open_at(p, true, pick[0] ? pick : NULL);
}

// Share hearts needs Wi-Fi, which this program does not have. The terminal program does it: it is asked once, opens the Share hearts screen after the
// PIN if there is one, and comes back here when the person leaves it.
static void share_open(void) {
    settings_set("sharereq", 1);
    display_busy_mark();
    if (!app_switch("mode1")) { settings_set("sharereq", 0); display_raw(false); ESP_LOGW(TAG, "the terminal program is not installed"); }
}

// Off. The back light goes dark first, it keeps its last color through sleep otherwise. If deep sleep cannot be arranged, light sleep until On.
static void sleep_now(void) {
    status_led_off(true);
    display_sleep(true);
    if (a11_keys_prepare_sleep()) { touch_sleep(); display_power_off(); a11_keys_deep_sleep(); }
}
static void wait_on(QueueHandle_t q) {
    a11_event_t ev;
    while (xQueueReceive(q, &ev, portMAX_DELAY) == pdTRUE) if (ev.down && ev.code == A11_KEY_ON) break;
    display_sleep(false);
    status_led_off(false);
}

void app_main(void) {
    launcher_guard_start();
    display_init();
    settings_init();
    int font_idx = settings_get("font", 0), theme_idx = settings_get("theme", 0);
    bright_idx = settings_get("bl", 5);
    if (bright_idx < 0 || bright_idx > 5) bright_idx = 5;
    int cols, rows;
    display_set_theme(themes_get(theme_idx % themes_count()));
    display_set_backlight(BRIGHT[bright_idx]);
    display_set_font(font_idx, &cols, &rows);
    esp_vfs_littlefs_conf_t lfs = {.base_path = "/store", .partition_label = "storage", .format_if_mount_failed = true, .dont_mount = false};
    if (esp_vfs_littlefs_register(&lfs) == ESP_OK) clipboard_init();
    sdcard_mount();
    QueueHandle_t q = xQueueCreate(32, sizeof(a11_event_t));
    a11_keys_start(q);
    QueueHandle_t tq = xQueueCreate(32, sizeof(touch_event_t));
    touch_start(tq);
    g_q = q; g_tq = tq;
    files_set_sound_handler(play_sound);
    files_set_menu_handler(run_menu);
    reader_set_files_handler(run_files);
    reader_set_camera_row(camera_text, camera_open);
    reader_set_share_row(share_open);
    reader_set_vault_handler(files_open_vault);
    bool camera = app_camera_wake() || app_camera_take_request();   // Ctrl held with On, here or from another program
    if (app_camera_resume()) camera = true;                          // On after Off in the Camera Folder: back to the same picture
    if (camera) reader_start_camera();
    app_idle_start(q, "libsleep", 0);   // sleep after the idle time of the menu, never by default
    status_led_start();   // the same battery glow as the other programs, and it goes dark with Off
    status_led_set_brightness(BRIGHT[bright_idx]);
    ESP_LOGI(TAG, "library ready");
    for (;;) {   // the reader is the home of the Library. The only ways out are Off and the menu item that goes back to the terminal.
        app_exit_t r = reader_app(q, tq);
        bright_idx = settings_get("bl", bright_idx);
        if (bright_idx < 0 || bright_idx > 5) bright_idx = 5;
        status_led_set_brightness(BRIGHT[bright_idx]);
        if (r == APP_SLEEP) { sleep_now(); wait_on(q); continue; }
        if (!app_switch("mode1")) { ESP_LOGW(TAG, "the terminal program is not installed"); vTaskDelay(pdMS_TO_TICKS(1500)); }
    }
}
