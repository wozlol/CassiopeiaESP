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
#include "esp_log.h"
#include "sdcard.h"
#include "esp_task_wdt.h"
#include "app_camera.h"
#include "app_files.h"
#include "a11_font.h"
#include "esp_heap_caps.h"
#include "brand.h"
#include "net.h"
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
// Text that wraps at spaces into a column maxc letters wide, 20 pixels a line. With fb NULL it only measures. Returns the y after the last line.
static int fb_wrap(uint16_t *fb, int x, int y, int maxc, const char *s, uint16_t color) {
    char line[64];
    if (maxc > 60) maxc = 60;
    if (maxc < 8) maxc = 8;
    while (*s) {
        while (*s == ' ') s++;
        if (!*s) break;
        int len = (int)strlen(s), n = len;
        if (len > maxc) { n = maxc; for (int k = maxc; k > 0; k--) if (s[k] == ' ') { n = k; break; } }
        memcpy(line, s, (size_t)n);
        line[n] = 0;
        if (fb) fb_text(fb, x, y, line, color);
        y += 20;
        s += n;
    }
    return y;
}
// Draws one screen of Share hearts: a QR code on the right and the text on the left, wrapped to fit the space the code leaves.
static void share_draw(const char *head, const char *l1, const char *l2, const char *l3, const char *code, const char *foot) {
    uint16_t *fb = heap_caps_calloc(480 * 320, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!fb) { ESP_LOGW("share", "no memory for the screen"); return; }
    ESP_LOGW("share", "drawing: %s", head);
    int qrw = 0;
    if (code) {
        unsigned char m[QR_MAX_SIZE * QR_MAX_SIZE];
        int s = qr_encode(code, m), scale = 280 / (s + 8);
        qrw = (s + 8) * scale;
        for (int y = 0; y < qrw; y++) for (int x = 0; x < qrw; x++) {
            int mx = x / scale - 4, my = y / scale - 4;
            bool dark = mx >= 0 && my >= 0 && mx < s && my < s && m[my * s + mx];
            if (20 + y < 320 && 20 + x < 480) fb[(20 + y) * 480 + 470 - qrw + x] = dark ? 0x0000 : 0xFFFF;
        }
    }
    int col = ((code ? 470 - qrw - 8 : 468) - 12) / 8;   // letters that fit left of the code
    int y = fb_wrap(fb, 12, 8, col, head, 0xFFFF) + 8;
    const char *const body[3] = {l1, l2, l3};
    for (int i = 0; i < 3; i++) if (body[i][0]) y = fb_wrap(fb, 12, y, col, body[i], 0xFFFF) + 4;
    int fy = 316 - (fb_wrap(NULL, 0, 0, col, foot, 0) / 20) * 20;   // the footer sits at the bottom, going up if it needs two lines
    fb_wrap(fb, 12, fy, col, foot, 0xFFFF);
    display_raw(true);
    display_draw_pixels(0, 0, 480, 320, fb);
    free(fb);
}
// Share hearts: the web tool serves the hearted pictures to a phone. On a Wi-Fi network both are on, the screen shows one QR code with the address.
// Without one the handheld makes its own network and shows two codes in a row: the first joins it, the second opens the page.
static int share_screen(void) {
    ESP_LOGW("share", "screen opened, card %s", sdcard_ok() ? "mounted" : "not mounted");
    if (!sdcard_ok()) sdcard_mount();
    share_draw("Share hearts", "Looking for hearts...", "", "", NULL, "Esc stops");
    int count = share_scan();
    ESP_LOGW("share", "%d hearted pictures", count);
    if (count == 0) {
        share_draw("Share hearts", "No hearted pictures yet.", "Heart some with Space,", "then share again.", NULL, "Esc goes back");
        for (;;) {
            a11_event_t ev;
            if (xQueueReceive(key_q, &ev, pdMS_TO_TICKS(300)) != pdTRUE || !ev.down) continue;
            display_raw(false);
            return ev.code == A11_KEY_OFF ? 2 : 1;
        }
    }
    char b[48], ssid[24] = "", pass[12] = "", url[80] = "", join[80] = "";
    bool own = net_state() != NET_CONNECTED || !net_ip()[0];   // no home or hotspot network, so its own
    int step = 0;
    share_set_active(true);
    webadmin_share_mode(true);
    snprintf(b, sizeof b, "%d hearted pictures", count);
    int result = 1;
    int last = 0;
    bool started = false;
    for (;;) {
        if (own && !started) {
            started = net_ap_start(BRAND_HOST, ssid, sizeof ssid, pass, sizeof pass);
            snprintf(url, sizeof url, "https://192.168.4.1/hearts");
            snprintf(join, sizeof join, "WIFI:T:WPA;S:%s;P:%s;;", ssid, pass);
            step = 0;
            last = 0;
        }
        if (own && step == 0 && net_ap_clients() > 0) { step = 1; last = 0; }   // a phone joined, on to the page
        if (!own) snprintf(url, sizeof url, "https://%s/hearts", net_ip());
        if (last == 0) {   // the screen is drawn again only when something changed
            last = 1;
            if (!own) share_draw("Share hearts", b, "The phone must be on the same Wi-Fi.", "Scan the code. If the phone warns, tap Show Details, then Visit this website.", url, "Esc stops   w own Wi-Fi");
            else if (!started) share_draw("Share hearts", b, "The Wi-Fi could not start.", "", NULL, "Esc stops");
            else if (step == 0) { char l[40]; snprintf(l, sizeof l, "Name %s", ssid); share_draw("1 of 2  Join the Wi-Fi", b, l, "Scan the code to join, or press Enter for step 2.", join, "Enter next   Esc stops"); }
            else share_draw("2 of 2  Open the page", b, "Scan the code. If the phone warns, tap Show Details, then Visit this website.", "", url, "Esc stops");
        }
        a11_event_t ev;
        if (xQueueReceive(key_q, &ev, pdMS_TO_TICKS(200)) != pdTRUE || !ev.down) continue;
        if (ev.code == A11_KEY_OFF) { result = 2; break; }
        if (ev.code == 41 || ev.code == A11_HID_LEFT_GUI) break;
        if (ev.code == 40 && own && step == 0) { step = 1; last = 0; }          // Enter: the second code
        if (a11_hid_to_char(ev.code, false, false) == 'w' && net_state() == NET_CONNECTED) {   // switch between the network it is on and its own
            own = !own; started = false; net_ap_stop(); step = 0; last = 0;
        }
    }
    net_ap_stop();
    webadmin_share_mode(false);
    share_set_active(false);
    display_raw(false);
    return result;
}

static app_exit_t menu_handler(void) { ui_menu_modal(key_q, touch_q); return APP_NONE; }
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
    files_set_menu_handler(menu_handler);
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
