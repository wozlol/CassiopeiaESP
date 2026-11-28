// Mode 1 shell. A terminal that shows the tmux sessions of the paired computer. Without a session it echoes locally.
#include <stdio.h>
#include <string.h>
#include "a11_keys.h"
#include "touch.h"
#include "launcher_guard.h"
#include "status_led.h"
#include "display.h"
#include "sessions.h"
#include "ui.h"
#include "vterm.h"
#include "vtkeys.h"
#include "esp_timer.h"
#include "esp_task_wdt.h"
#include "app_camera.h"
#include "app_files.h"
#include "a11_font.h"
#include "esp_heap_caps.h"
#include "qr.h"
#include "share.h"
#include "vault.h"
#include "webadmin.h"

static QueueHandle_t key_q, touch_q;

static char recv_url[80];
static const char *receive_handler(bool on) {   // the vault takes files from the computer while its screen is up
    vault_set_receiving(on);
    if (!on) return NULL;
    char lines[4][48];
    int n = webadmin_addresses(lines);
    recv_url[0] = 0;
    for (int i = 0; i < n; i++) if (!strncmp(lines[i], "http://192.", 11) || !strncmp(lines[i], "http://10.", 10) || !strncmp(lines[i], "http://172.", 11)) { snprintf(recv_url, sizeof recv_url, "%s/vault", lines[i]); break; }
    return recv_url[0] ? recv_url : NULL;
}
static void fb_text(uint16_t *fb, int x, int y, const char *s, uint16_t color) {   // text in the 8 by 16 font, straight into the picture
    const a11_font_t *f = a11_font_get(1, false);
    for (; *s; s++, x += f->w) {
        const uint8_t *g = a11_font_glyph(f, (unsigned char)*s);
        if (!g) continue;
        for (int r = 0; r < f->h; r++) for (int c = 0; c < 8; c++) if (g[r] & (0x80 >> c) && x + c < 480 && y + r < 320) fb[(y + r) * 480 + x + c] = color;
    }
}
// Share hearts: the web tool serves the hearted pictures to a phone, and this screen shows the address as a QR code.
static int share_screen(void) {
    char lines[4][48], url[80] = "";
    int n = webadmin_addresses(lines);
    for (int i = 0; i < n; i++) if (!strncmp(lines[i], "http://192.", 11) || !strncmp(lines[i], "http://10.", 10) || !strncmp(lines[i], "http://172.", 11)) { snprintf(url, sizeof url, "%s/hearts", lines[i]); break; }
    int count = share_scan();
    uint16_t *fb = heap_caps_calloc(480 * 320, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!fb) return 1;
    fb_text(fb, 12, 8, "Share hearts", 0xFFFF);
    char b[48];
    snprintf(b, sizeof b, "%d hearted pictures", count);
    fb_text(fb, 12, 28, b, 0xFFFF);
    if (!url[0]) {
        fb_text(fb, 12, 60, "No address on the home Wi-Fi.", 0xFFFF);
        fb_text(fb, 12, 80, "Turn on Wi-Fi, then Web admin", 0xFFFF);
        fb_text(fb, 12, 100, "and its Home Wi-Fi switch.", 0xFFFF);
    } else {
        unsigned char m[QR_MAX_SIZE * QR_MAX_SIZE];
        int s = qr_encode(url, m), scale = 280 / (s + 8);
        for (int y = 0; y < (s + 8) * scale; y++) for (int x = 0; x < (s + 8) * scale; x++) {
            int mx = x / scale - 4, my = y / scale - 4;
            bool dark = mx >= 0 && my >= 0 && mx < s && my < s && m[my * s + mx];
            if (20 + y < 320 && 20 + x < 480) fb[(20 + y) * 480 + 330 - (s + 8) * scale + x] = dark ? 0x0000 : 0xFFFF;
        }
        for (int i = 0, y = 70; i < (int)strlen(url); i += 19, y += 18) { char part[24]; snprintf(part, sizeof part, "%.19s", url + i); fb_text(fb, 12, y, part, 0xFFFF); }
        fb_text(fb, 12, 250, "Phone on the same Wi-Fi.", 0xFFFF);
    }
    fb_text(fb, 12, 290, "Esc stops sharing", 0xFFFF);
    display_raw(true);
    display_draw_pixels(0, 0, 480, 320, fb);
    free(fb);
    share_set_active(url[0] != 0);
    int result = 1;
    for (;;) {
        esp_task_wdt_reset();
        a11_event_t ev;
        if (xQueueReceive(key_q, &ev, pdMS_TO_TICKS(200)) != pdTRUE || !ev.down) continue;
        if (ev.code == A11_KEY_OFF) { result = 2; break; }
        if (ev.code == 41 || ev.code == A11_HID_LEFT_GUI) break;
    }
    share_set_active(false);
    display_raw(false);
    return result;
}

static int run_app(int which) {   // 2 is the file manager, 3 is Share hearts. The reader and media are in the Library program
    esp_task_wdt_delete(NULL);
    if (which == 3) { int r = share_screen(); esp_task_wdt_add(NULL); return r; }
    app_exit_t r = files_app(key_q, touch_q);
    esp_task_wdt_add(NULL);
    return r == APP_SLEEP ? 2 : 1;
}

static void session_send(const char *data, size_t len) {
    if (sess_send(data, len)) return;
    // No session, echo locally. A carriage return becomes a new line and prompt.
    for (size_t i = 0; i < len; i++) {
        if (data[i] == '\r') vterm_write("\r\n$ ", 4);
        else if (data[i] == 0x7f || data[i] == '\b') vterm_write("\b \b", 3);
        else vterm_write(&data[i], 1);
    }
}

static void terminal_start(int cols, int rows) {
    vterm_init(cols, rows);
    sess_state_t st = sess_state();
    if (st == SESS_CONNECTING || st == SESS_ACTIVE) return;   // the computer paints this screen
    char b[220];
    snprintf(b, sizeof b, "\x1b[2J\x1b[H\x1b[1mCassiopeiaESP\x1b[0m mode1  %dx%d\r\nGUI menu, then Wi-Fi, Computer and Sessions.\r\nCtrl+GUI clipboard, Ctrl - and Ctrl = font, Alt+H history.\r\n$ ", cols, rows);
    vterm_write(b, strlen(b));
}

void app_main(void) {
    launcher_guard_start();
    display_init();
    files_set_receive_handler(receive_handler);
    ui_callbacks_t cbs = {.send = session_send, .terminal_reset = terminal_start, .run_app = run_app};
    int cols, rows;
    ui_init(&cbs, &cols, &rows);
    terminal_start(cols, rows);
    QueueHandle_t q = key_q = xQueueCreate(32, sizeof(a11_event_t));
    a11_keys_start(q);   // before ui_ready, it reads which keys woke the device from Off
    if (app_camera_wake()) app_camera_request();   // Ctrl and On goes to the Library and the camera folder, before any PIN screen
    ui_ready();
    status_led_start();
    QueueHandle_t tq = touch_q = xQueueCreate(32, sizeof(touch_event_t));
    touch_start(tq);
    int64_t last_tick = 0;
    esp_task_wdt_add(NULL);   // if this loop ever stops for 6 seconds the device prints where it was and restarts
    for (;;) {
        esp_task_wdt_reset();
        touch_event_t te;
        while (xQueueReceive(tq, &te, 0) == pdTRUE) ui_touch(te);
        a11_event_t ev;
        bool got = xQueueReceive(q, &ev, pdMS_TO_TICKS(20)) == pdTRUE;
        if (!got || esp_timer_get_time() - last_tick > 100000) { ui_tick(); last_tick = esp_timer_get_time(); }
        if (!got) continue;
        if (ui_handle(&ev) || !ev.down) continue;
        vtkey_t vk = vtkeys_from_hid(ev.code);
        if (vk != VTKEY_NONE) {
            uint8_t buf[VTKEYS_MAX_LEN];
            size_t n = vtkeys_encode(vk, (ui_shift() ? VTMOD_SHIFT : 0) | (ui_ctrl() ? VTMOD_CTRL : 0), vterm_app_cursor_keys(), buf, sizeof buf);
            if (n) { status_led_user_key(false); session_send((const char *)buf, n); }
            continue;
        }
        char c = a11_hid_to_char(ev.code, ui_shift(), ui_caps());
        if (ui_ctrl() && c >= 'a' && c <= 'z') c -= 96;
        if (c == '\n') c = '\r';
        if (c == '\b') c = 0x7f;
        if (c) { status_led_user_key(c == '\r'); session_send(&c, 1); }
    }
}
