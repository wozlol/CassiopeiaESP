// The cyberdeck side of Mammal Moshing: screen, keys, SD card, brightness, sleep and the return to Mode 1.
// Everything else is in the other mm_ files, which also run on a computer for testing (see host/).
#include <stdio.h>
#include <sys/stat.h>
#include "app_bright.h"
#include "a11_keys.h"
#include "status_led.h"
#include "app_switch.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "launcher_guard.h"
#include "mm.h"
#include "sdcard.h"
#include "settings.h"

static const char *TAG = "mammal";
_Static_assert(sizeof(Cell) == sizeof(terminal_cell_t), "Cell must match terminal_cell_t");

int plat_cols = 60, plat_rows = 20, plat_font = 1;
static terminal_cell_t *front;
static Cell *back;
#define MAXCELLS (100 * 40)

static const int BRIGHT[] = {10, 25, 40, 60, 80, 100};
static int bright_idx = 5;
// Same as the other programs: the brightness key steps up, with Ctrl it steps down, and it goes round at both ends.
static void apply_brightness(int idx) {
    bright_idx = idx < 0 ? 5 : idx > 5 ? 0 : idx;
    app_bright_apply(bright_idx);
    status_led_set_brightness(1);   // this program holds the LED at the dimmest level whatever the screen is
}
void plat_bright(int step) { apply_brightness(bright_idx + step); }

void *plat_alloc(size_t n) {
    void *p = heap_caps_calloc(1, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!p) p = heap_caps_calloc(1, n, MALLOC_CAP_8BIT);
    return p;
}
bool plat_down(uint16_t hid) { return a11_keys_down(hid); }
uint32_t plat_seed(void) { return esp_random() ^ (uint32_t)esp_timer_get_time(); }
int plat_font_count(void) { return 3; }
void plat_log(const char *s) { ESP_LOGI(TAG, "%s", s); }

const char *plat_save_dir(void) {
    static char path[40];
    static int64_t last_try;
    if (!sdcard_ok()) {
        int64_t now = esp_timer_get_time();
        if (now - last_try < 3000000) return NULL;   // a card put in later is found, but looking takes a moment so not on every call
        last_try = now;
        if (!sdcard_mount()) return NULL;
    }
    snprintf(path, sizeof path, "%s/mammalmoshing", SDCARD_MOUNT);
    return path;
}

void plat_set_font(int idx) {
    if (idx < 0) idx = 0;
    if (idx > 2) idx = 2;
    int cols, rows;
    display_set_font(idx, &cols, &rows);
    plat_cols = cols; plat_rows = rows; plat_font = idx;
    settings_set("mm_font", idx);
    if (front) {
        memset(front, 0, sizeof(terminal_cell_t) * (size_t)cols * (size_t)rows);
        display_set_text_buffer(front, cols, rows);
    }
}

void plat_present(const Cell *c) {
    int n = plat_cols * plat_rows;
    terminal_cell_t *d = front;
    for (int i = 0; i < n; i++) {
        uint16_t fg = c[i].fg, bg = c[i].bg;
        if (fg == DISPLAY_DEFAULT_FG || fg == DISPLAY_DEFAULT_BG) fg = 0;   // those two values mean "use the theme" to the screen
        if (bg == DISPLAY_DEFAULT_FG || bg == DISPLAY_DEFAULT_BG) bg = 0;
        d[i].cp = c[i].cp ? c[i].cp : ' '; d[i].fg_color = fg; d[i].bg_color = bg; d[i].attrs = c[i].at;
    }
}

void plat_quit(void) {
    if (!app_switch("mode1")) launcher_guard_go_loader();
}
bool plat_launch(const char *project) { return app_switch(project); }
void plat_power_off(void) {
    mm_flush();
    display_sleep(true);
    if (!a11_keys_prepare_sleep()) { display_sleep(false); return; }
    status_led_off(true);
    status_led_override(false, 0, 0, 0);   // the back light goes dark first, it keeps its last color through sleep otherwise
    display_power_off();
    a11_keys_deep_sleep();
}

void app_main(void) {
    esp_reset_reason_t why = esp_reset_reason();
    ESP_LOGI(TAG, "reset reason %d", (int)why);
    launcher_guard_start();
    display_init();
    status_led_start();   // battery glow, held at the dimmest level whatever the screen brightness is
    status_led_set_brightness(1);
    settings_init();
    int bi = settings_get("bl", 5);
    bright_idx = bi < 0 || bi > 5 ? 5 : bi;
    display_set_backlight(BRIGHT[bright_idx]);
    front = heap_caps_calloc(MAXCELLS, sizeof(terminal_cell_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    back = heap_caps_calloc(MAXCELLS, sizeof(Cell), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!front || !back) { ESP_LOGE(TAG, "no memory for the screen"); launcher_guard_go_loader(); return; }
    plat_set_font(settings_get("mm_font", 1));
    display_set_cursor(0, 0, CURSOR_NONE);
    QueueHandle_t q = xQueueCreate(32, sizeof(a11_event_t));
    a11_keys_start(q);
    sdcard_mount();
    mm_init();
    ESP_LOGI(TAG, "ready, grid %dx%d, card %s", plat_cols, plat_rows, sdcard_ok() ? "yes" : "no");
    int64_t last = esp_timer_get_time(), fps_t = last;
    int frames = 0;
    for (;;) {
        a11_event_t ev;
        while (xQueueReceive(q, &ev, 0) == pdTRUE) {
            if (ev.down && ev.code == A11_KEY_OFF) { plat_power_off(); continue; }
            if (ev.down && app_bright_wake(&bright_idx, ev.code)) { status_led_set_brightness(1); continue; }   // with the backlight off the first key only turns it on
            if (ev.down && ev.code == A11_KEY_BACKLIGHT) { mm_chord(); app_bright_button(&bright_idx, a11_keys_down(A11_HID_LEFT_CTRL)); status_led_set_brightness(1); continue; }
            if (ev.code >= 0x100) continue;
            if (ev.code == A11_HID_ESCAPE && a11_keys_down(A11_HID_LEFT_GUI)) continue;   // GUI and Esc held goes to the loader, handled elsewhere
            mm_key(ev.code, ev.down);
        }
        int64_t now = esp_timer_get_time();
        float dt = (now - last) / 1e6f;
        last = now;
        mm_update(dt);
        mm_render(back);
        plat_present(back);
        frames++;
        if (now - fps_t > 10000000) { ESP_LOGI(TAG, "fps %.1f, free heap %u", frames * 1e6f / (now - fps_t), (unsigned)esp_get_free_heap_size()); frames = 0; fps_t = now; }
        vTaskDelay(pdMS_TO_TICKS(22));
    }
}
