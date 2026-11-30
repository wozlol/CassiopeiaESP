// The picture viewer. JPEG goes through the hardware friendly decoder at the size the view needs. PNG goes through a small streaming decoder of
// our own that shrinks while it decodes, so a big PNG never needs its full size in memory. Either way the picture on screen is made from a
// decoded copy that is only as big as the current zoom needs, and a limit from the free memory sets how far a very large picture can zoom.
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include "app_imgview.h"
#include "board.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_vfs_fat.h"
#include "esp_timer.h"
#include "jpeg_decoder.h"
#include "miniz.h"
#include "settings.h"
#include "vault.h"
#include "rom/tjpgd.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "gif.h"
#include "jpeg_dc.h"
#include "jpeg_fast.h"
#include "stb_image.h"

static const char *TAG = "imgview";
#define SW BOARD_LCD_WIDTH
#define SH BOARD_LCD_HEIGHT
#define HID_ENTER 40
#define HID_SPACE 44
#define HID_MINUS 45
#define HID_EQUALS 46
#define HID_RIGHT 79
#define HID_LEFT 80
#define HID_DOWN 81
#define HID_UP 82
#define MAX_FILE (6 * 1024 * 1024)
#define MAX_STEPS 14
#define ZOOM_TOP 4.0f   // screen pixels per picture pixel at the last step

static char err_text[160] = "";
const char *imgview_error(void) { return err_text; }
static bool fail(const char *t) { snprintf(err_text, sizeof err_text, "%s", t); ESP_LOGW(TAG, "%s", t); return false; }

// ---------- a heart for favorites ----------
static const uint16_t HEART[8] = {0x0C6, 0x1EF, 0x1FF, 0x1FF, 0x0FE, 0x07C, 0x038, 0x010};   // 9 wide, 8 high, bit 8 is the left column
static bool heart_on;
void imgview_draw_heart(uint16_t *buf, int stride, int height, int x, int y, int scale) {
    for (int pass = 0; pass < 2; pass++) {   // a dark edge first so it shows on a bright picture, then the white heart on top
        int grow = pass == 0 ? 1 : 0;
        uint16_t colour = pass == 0 ? 0x0000 : 0xFFFF;
        for (int r = 0; r < 8; r++) for (int c = 0; c < 9; c++) if (HEART[r] & (0x100 >> c)) {
            int x0 = x + c * scale - grow, y0 = y + r * scale - grow, x1 = x + (c + 1) * scale + grow, y1 = y + (r + 1) * scale + grow;
            for (int py = y0; py < y1; py++) for (int px = x0; px < x1; px++) if (px >= 0 && px < stride && py >= 0 && py < height) buf[(size_t)py * stride + px] = colour;
        }
    }
}

// ---------- the camera's notes inside a JPEG: which way it was held, and a small preview ----------
static uint16_t rd16(const uint8_t *p, bool le) { return le ? (uint16_t)(p[0] | (p[1] << 8)) : (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t rd32(const uint8_t *p, bool le) { return le ? ((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)) : (((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]); }
// d is the start of a JPEG and n how much of it is here. Sets the orientation (1 to 8) and where the small preview is, from the start of d.
static void exif_scan(const uint8_t *d, size_t n, int *orient, size_t *toff, size_t *tlen) {
    *orient = 1; *toff = *tlen = 0;
    for (size_t i = 2; i + 4 <= n && d[i] == 0xFF;) {
        uint8_t m = d[i + 1];
        if (m == 0xDA || m == 0xD9) break;
        size_t sl = ((size_t)d[i + 2] << 8) | d[i + 3];
        if (m == 0xE1 && i + 16 <= n && !memcmp(d + i + 4, "Exif\0\0", 6)) {
            const uint8_t *T = d + i + 10;
            size_t avail = sl >= 8 ? sl - 8 : 0;
            if (i + 10 + avail > n) avail = n - i - 10;
            if (avail < 16) return;
            bool le = T[0] == 'I';
            if (!(T[0] == 'I' || T[0] == 'M')) return;
            uint32_t ifd = rd32(T + 4, le);
            for (int pass = 0; pass < 2 && ifd && ifd + 2 <= avail; pass++) {
                int cnt = rd16(T + ifd, le);
                if (ifd + 2 + (size_t)cnt * 12 + 4 > avail) return;
                uint32_t off = 0, len = 0;
                for (int e = 0; e < cnt; e++) {
                    const uint8_t *en = T + ifd + 2 + (size_t)e * 12;
                    uint16_t tag = rd16(en, le);
                    if (pass == 0 && tag == 0x0112) { int o = rd16(en + 8, le); if (o >= 1 && o <= 8) *orient = o; }
                    if (pass == 1 && tag == 0x0201) off = rd32(en + 8, le);
                    if (pass == 1 && tag == 0x0202) len = rd32(en + 8, le);
                }
                if (pass == 1 && off && len && (size_t)off + len <= avail) { *toff = i + 10 + off; *tlen = len; }
                ifd = rd32(T + ifd + 2 + (size_t)cnt * 12, le);   // the next list is the preview's
            }
            return;
        }
        i += 2 + sl;
    }
}
// Where a pixel of the picture as it should be seen comes from in the picture as it is stored. rw and rh are the stored size.
static inline void orient_map(int o, int ox, int oy, int rw, int rh, int *rx, int *ry) {
    switch (o) {
        case 2: *rx = rw - 1 - ox; *ry = oy; break;
        case 3: *rx = rw - 1 - ox; *ry = rh - 1 - oy; break;
        case 4: *rx = ox; *ry = rh - 1 - oy; break;
        case 5: *rx = oy; *ry = ox; break;
        case 6: *rx = oy; *ry = rh - 1 - ox; break;
        case 7: *rx = rw - 1 - oy; *ry = rh - 1 - ox; break;
        case 8: *rx = rw - 1 - oy; *ry = ox; break;
        default: *rx = ox; *ry = oy; break;
    }
}

// ---------- a small label painted over the screen while something takes time ----------
static const uint8_t GLYPH[][7] = {   // 5 wide, 7 high, one bit per column, left column is bit 4
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F},  // L
    {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E},  // o
    {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F},  // a
    {0x01,0x01,0x0F,0x11,0x11,0x11,0x0F},  // d
    {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E},  // i
    {0x00,0x00,0x16,0x19,0x11,0x11,0x11},  // n
    {0x00,0x0F,0x11,0x11,0x0F,0x01,0x0E},  // g
    {0x00,0x00,0x00,0x00,0x00,0x0C,0x0C},  // .
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E},  // 0
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E},  // 1
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F},  // 2
    {0x1E,0x01,0x01,0x0E,0x01,0x01,0x1E},  // 3
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02},  // 4
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E},  // 5
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E},  // 6
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08},  // 7
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E},  // 8
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C},  // 9
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03},  // %
    {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11},  // x
    {0x04,0x04,0x04,0x04,0x04,0x04,0x04},  // |
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08},  // >
    {0x01,0x01,0x02,0x04,0x08,0x10,0x10},  // /
    {0x00,0x00,0x0E,0x10,0x0E,0x01,0x1E},  // s
    {0x00,0x00,0x1A,0x15,0x15,0x15,0x15},  // m
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04},  // T
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F},  // _
    {0x00,0x0A,0x1F,0x1F,0x0E,0x04,0x00},  // a heart, written as ^
};
static int glyph_of(char c) {
    static const char SET[] = "Loading.0123456789%";   // the order of GLYPH above, digits are 8 to 17
    if (c == 'L') return 0;
    if (c == 'o') return 1;
    if (c == 'a') return 2;
    if (c == 'd') return 3;
    if (c == 'i') return 4;
    if (c == 'n') return 5;
    if (c == 'g') return 6;
    if (c == '.') return 7;
    if (c >= '0' && c <= '9') return 8 + (c - '0');
    (void)SET;
    if (c == '%') return 18;
    if (c == 'x') return 19;
    if (c == '|') return 20;
    if (c == '>') return 21;
    if (c == '/') return 22;
    if (c == 's') return 23;
    if (c == 'm') return 24;
    if (c == 'T') return 25;
    if (c == '_') return 26;
    if (c == '^') return 27;
    return -1;
}
static int64_t label_t;
static bool quiet_labels;   // no notes on the picture, for a change the person did not ask for with a key
void imgview_set_quiet(bool q) { quiet_labels = q; }
// A tiny hourglass in the lower left corner, shown instead of any word while a picture loads.
static void hourglass(void) {
    static const uint8_t HG[9] = {0x7F, 0x41, 0x22, 0x14, 0x08, 0x14, 0x2A, 0x5D, 0x7F};   // 7 wide, 9 high
    enum { SC = 2, PAD = 4, W = 7 * SC + 2 * PAD, H = 9 * SC + 2 * PAD };
    uint16_t *px = heap_caps_malloc((size_t)W * H * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!px) return;
    for (int i = 0; i < W * H; i++) px[i] = 0;
    for (int r = 0; r < 9; r++) for (int c = 0; c < 7; c++) if (HG[r] & (0x40 >> c))
        for (int dy = 0; dy < SC; dy++) for (int dx = 0; dx < SC; dx++) px[(PAD + r * SC + dy) * W + PAD + c * SC + dx] = 0xFFFF;
    display_raw(true);
    display_draw_pixels(6, SH - H - 6, W, H, px);
    free(px);
    label_t = esp_timer_get_time();
}
static void label(const char *txt) {
    if (quiet_labels) return;
    if (!strncmp(txt, "Loading", 7)) { hourglass(); return; }
    enum { SC = 3, GAP = 1, PAD = 8 };
    int n = (int)strlen(txt), cells = n < 12 ? 12 : n, lead = (cells - n) / 2;   // the box is never narrower than 12 letters, so a short note covers the edges of an earlier one
    int w = cells * (5 + GAP) * SC + 2 * PAD, h = 7 * SC + 2 * PAD;
    uint16_t *px = heap_caps_malloc((size_t)w * h * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!px) return;
    for (int i = 0; i < w * h; i++) px[i] = 0;
    for (int x = 0; x < w; x++) px[x] = px[(h - 1) * w + x] = 0xFFFF;   // a thin white frame
    for (int y = 0; y < h; y++) px[y * w] = px[y * w + w - 1] = 0xFFFF;
    for (int i = 0; i < n; i++) {
        int g = glyph_of(txt[i]);
        if (g < 0) continue;
        for (int r = 0; r < 7; r++) for (int c = 0; c < 5; c++) if (GLYPH[g][r] & (0x10 >> c))
            for (int dy = 0; dy < SC; dy++) for (int dx = 0; dx < SC; dx++) px[(PAD + r * SC + dy) * w + PAD + ((lead + i) * (5 + GAP) + c) * SC + dx] = 0xFFFF;
    }
    display_raw(true);
    display_draw_pixels((SW - w) / 2, SH - h - 10, w, h, px);
    free(px);
    label_t = esp_timer_get_time();
}
static void progress(int pct) {
    int64_t now = esp_timer_get_time();
    if (now - label_t < 150000) return;
    char t[24];
    snprintf(t, sizeof t, "Loading %d%%", pct);
    label(t);
}

// ---------- the picture and what is decoded from it ----------
typedef enum { K_JPEG, K_PNG, K_RAW, K_JFAST, K_GIF } kind_t;   // K_GIF: an animation, one frame at a time on a canvas
// the old line follows:   // K_RAW: already decoded in full by the general decoder. K_JFAST: a big baseline JPEG decoded by part from the card
typedef struct { uint16_t *px; int w, h, den; int x0, y0; bool shared; } raster_t;   // x0 and y0: where a decoded part starts in the stored picture, in stored pixels
static uint8_t *src; static uint32_t src_len; static kind_t kind;
static gif_t *gifd;                                       // the animation being played
static bool gif_playing = true, gif_animated;   // gif_animated: it has more than one frame
static int gif_speed = 2;                                 // an index into GIF_SPEEDS
static int gif_delay = 100;
static int64_t gif_next_us;
static const float GIF_SPEEDS[] = {0.25f, 0.5f, 1.0f, 2.0f, 4.0f};
static jf_t *jfast;   // the part by part decoder
static FILE *jfile;   // a baseline JPEG that is read from the card as it is decoded, so a big camera file never has to be held whole
static int fw, fh;                          // the whole picture
static raster_t R[2];                       // [0] a small copy for the whole picture view, [1] the finest copy that fits in memory
static float zs[MAX_STEPS]; static int nz, zi;   // the zoom steps and the one showing
static float cx = 0.5f, cy = 0.5f;          // the middle of the view, as a share of the whole picture
static int orient = 1, rawW, rawH;           // which way the camera was held, and the size of the picture as it is stored. fw and fh are the size as it is seen
static void apply_orient(void) { rawW = fw; rawH = fh; if (orient >= 5) { fw = rawH; fh = rawW; } }
static int raw_den = 1;                     // for a picture decoded in full by the general decoder this is 1, for the one eighth copy of a progressive JPEG it is 8
static int den_min = 1, den_over = 1;       // the finest shrink that fits in memory, and the shrink of the small copy
static bool is_open;
static bool keep_view; static float keep_z, keep_cx, keep_cy; static int keep_zi;   // for imgview_switch: the zoom and place to carry over
static int64_t render_end_us, render_ms;    // keys that piled up during a slow load are ignored for a moment after it

typedef struct pc_s pc_t;
static pc_t *cur;   // the cached picture on screen
static void rf_reset(void);
static void free_rasters(void) { for (int i = 0; i < 2; i++) { if (!R[i].shared) free(R[i].px); R[i].px = NULL; R[i].shared = false; R[i].w = R[i].h = R[i].den = 0; } }
static void free_all(void) { rf_reset(); free_rasters(); if (gifd) { gif_close(gifd); gifd = NULL; } free(src); src = NULL; src_len = 0; jfast = NULL; cur = NULL; if (jfile) { fclose(jfile); jfile = NULL; } }

// ---------- the pictures kept ready ----------
// For each big camera picture that was looked at or is about to be: the decoder with its index and the small copy of the whole picture. Coming
// back to one, or flipping to the next, then needs no decoding. A task makes the ones next to the picture on screen while it is looked at.
struct pc_s { char path[260]; uint32_t key; volatile int unsaved; jf_t *jf; int w, h, orient; uint16_t *ov; int ovw, ovh; uint16_t *win; int winw, winh, wind, winx0, winy0; int64_t used; volatile int state; volatile int making; };   // state: 0 free, 1 being made, 2 ready. making: a task is on its small copy right now
#define PC_N 8
#define PC_MAX_OV (1536 * 1024)   // historical previews yield to metadata and the current picture
#define FG_RESERVE (3500 * 1024)
static pc_t pcs[PC_N];
static SemaphoreHandle_t pc_lock;
static void pc_init(void) { if (!pc_lock) pc_lock = xSemaphoreCreateRecursiveMutex(); }
static void pc_drop(pc_t *e) { if (e->jf) jf_close(e->jf); free(e->ov); free(e->win); memset(e, 0, sizeof *e); }
static pc_t *pc_find(const char *path) { for (int i = 0; i < PC_N; i++) if (pcs[i].state && !strcmp(pcs[i].path, path)) return &pcs[i]; return NULL; }
#define PC_MAX_WIN (2 * 1024 * 1024)
static size_t pc_win_bytes(void) { size_t n = 0; for (int i = 0; i < PC_N; i++) if (pcs[i].win) n += (size_t)pcs[i].winw * pcs[i].winh * 2; return n; }
static void pc_trim_win(void) {   // the saved parts of other pictures stay within their share of memory, the one on screen is kept
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    while (pc_win_bytes() > PC_MAX_WIN || heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) < FG_RESERVE) {
        pc_t *best = NULL;
        for (int i = 0; i < PC_N; i++) if (pcs[i].win && !pcs[i].making && &pcs[i] != cur && (!best || pcs[i].used < best->used)) best = &pcs[i];
        if (!best) break;
        free(best->win); best->win = NULL;
    }
    xSemaphoreGiveRecursive(pc_lock);
}
static size_t pc_bytes(void) { size_t n = 0; for (int i = 0; i < PC_N; i++) if (pcs[i].ov) n += (size_t)pcs[i].ovw * pcs[i].ovh * 2; return n; }
static pc_t *pc_slot(void) {   // a free place, or the one used least recently that is not on screen and not being made
    pc_t *best = NULL;
    for (int i = 0; i < PC_N; i++) {
        if (!pcs[i].state) return &pcs[i];
        if (pcs[i].state == 2 && !pcs[i].making && &pcs[i] != cur && (!best || pcs[i].used < best->used)) best = &pcs[i];
    }
    if (best) pc_drop(best);
    return best;
}
static void pc_trim(void) {   // keep the small copies within their share of memory
    while (pc_bytes() > PC_MAX_OV || heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) < FG_RESERVE) {
        pc_t *best = NULL;
        for (int i = 0; i < PC_N; i++) if (pcs[i].state == 2 && !pcs[i].making && pcs[i].ov && &pcs[i] != cur && (!best || pcs[i].used < best->used)) best = &pcs[i];
        if (!best) break;
        free(best->ov); best->ov = NULL;
    }
}
// Memory in the extra RAM. What is kept for speed gives way to the picture on screen: other pictures' zoomed parts, then their small copies, then whole entries,
// least recently used first, until one free piece of the wanted size exists. The picture on screen and anything being made are never touched.
static volatile int pre_gen, pre_n;
static volatile int fg_busy;   // the picture on screen is being decoded, work for other pictures waits
static volatile int ui_busy, ref_busy;   // the screen task is decoding, the sharpening task is decoding: fg_busy is either of them
static volatile int64_t last_fg_us;   // the last key, touch or open of the picture on screen
static TaskHandle_t pre_task;
static size_t psram_block(void) { return heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM); }
static bool make_room(size_t need) {
    if (psram_block() >= need) return true;
    pre_n = 0; pre_gen++;   // nothing new is started for other pictures meanwhile
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    bool ok = false;
    for (int pass = 0; pass < 3 && !ok; pass++) {
        for (;;) {
            pc_t *best = NULL;
            for (int i = 0; i < PC_N; i++) {
                if (pcs[i].state != 2 || pcs[i].making || &pcs[i] == cur) continue;
                if (pass == 0 && !pcs[i].win) continue;
                if (pass == 1 && !pcs[i].ov) continue;
                if (!best || pcs[i].used < best->used) best = &pcs[i];
            }
            if (!best) break;
            if (pass == 0) { free(best->win); best->win = NULL; }
            else if (pass == 1) { free(best->ov); best->ov = NULL; }
            else pc_drop(best);
            if (psram_block() >= need) { ok = true; break; }
        }
    }
    xSemaphoreGiveRecursive(pc_lock);
    ESP_LOGI(TAG, "made room for %u KB in the extra RAM: %s, largest free piece %u KB", (unsigned)(need / 1024), ok ? "yes" : "no", (unsigned)(psram_block() / 1024));
    return ok || psram_block() >= need;
}
// Work for other pictures gives way while the picture on screen is decoded and while less than FG_RESERVE is free in one piece.
static bool bg_wait(int gen) {
    while (gen == pre_gen && (fg_busy || psram_block() < FG_RESERVE)) vTaskDelay(pdMS_TO_TICKS(150));
    return gen == pre_gen;
}
// The quick copies on the card, the writes and the long decodes for the whole folder, wait until the person has not pressed anything for a moment.
static bool bg_wait_idle(int gen) {
    while (gen == pre_gen && (fg_busy || esp_timer_get_time() - last_fg_us < 1000000LL || psram_block() < FG_RESERVE)) vTaskDelay(pdMS_TO_TICKS(150));
    return gen == pre_gen;
}
static void exif_scan(const uint8_t *d, size_t n, int *orient, size_t *toff, size_t *tlen);
// Opens the picture's headers into the entry. False when it is not a big baseline JPEG.
static bool pc_open(pc_t *e, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t *head = heap_caps_malloc(131072, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t hn = head ? fread(head, 1, 131072, f) : 0;
    fclose(f);
    int o = 1;
    if (hn > 8 && head[0] == 0xFF && head[1] == 0xD8) { size_t to, tl; exif_scan(head, hn, &o, &to, &tl); } else { free(head); return false; }
    free(head);
    int w = 0, h = 0;
    jf_t *jf = jf_open_path(path, &w, &h);
    if (!jf || (long)w * h <= 2000000L) { if (jf) jf_close(jf); return false; }
    snprintf(e->path, sizeof e->path, "%s", path);
    e->jf = jf; e->w = w; e->h = h; e->orient = o;
    struct stat st;
    uint32_t k = 2166136261u;   // names the quick copy: the path, the size and the time of the file
    for (const char *c = path; *c; c++) k = (k ^ (uint8_t)*c) * 16777619u;
    if (stat(path, &st) == 0) { k = (k ^ (uint32_t)st.st_size) * 16777619u; k = (k ^ (uint32_t)st.st_mtime) * 16777619u; }
    e->key = k;
    return true;
}

// ---- quick copies on the card. The small copy of a picture and its index are kept in a folder of the card, so the next look at it, even after a
// restart, reads about 0.4 MB instead of reading and decoding the whole file.
#define QDIR "/sdcard/.cache"
#define QMAGIC 0x32515721u
typedef struct { uint32_t magic, key, ckn; uint16_t w, h, ovw, ovh, cks; } qhdr_t;
static int quick_mode(void) { int m = settings_get("quickcopy", 1); return m < 0 ? 0 : m > 2 ? 2 : m; }   // 0 none, 1 an eighth, 2 an eighth and a quarter
static bool quick_on(void) { return quick_mode() != 0; }
static bool vault_path(const char *p) { return !strncmp(p, "/sdcard/.vault/", 15); }   // a picture inside the vault: its copies are kept inside the vault
// The usual guard against filling a card: the free space is looked at once in a while, not at every write, the amount written since is counted off,
// and the copies stop when less than ten megabytes are left. A write that fails stops them for a minute.

// Vault caches stay encrypted and include the same thumbnail, first view/index and quarter copy as ordinary folders.
static bool quick_for(const char *path) { return (!strncmp(path, "/sdcard/.vault", 14) && (path[14] == 0 || path[14] == '/')) || quick_on(); }
static bool quarter_for(const char *path) { return vault_path(path) || quick_mode() == 2; }
// ---- Where the copies are kept. Next to the pictures on the card, in a hidden folder. For a picture inside the vault they are kept inside the
// vault, encrypted like the picture, under a folder name that starts with a dot so they never show in a list.
typedef struct cio { FILE *f; vf_t *v; uint64_t pos; char tmp[96], fin[80]; } cio_t;
static bool vault_name_of(const char *src, char kind, char *out, size_t cap) {
    const char *rel = src + 15;   // after /sdcard/.vault/
    const char *slash = strrchr(rel, '/');
    int n;
    if (slash) n = snprintf(out, cap, "%.*s/.cache/%s.%c", (int)(slash - rel), rel, slash + 1, kind);
    else n = snprintf(out, cap, ".cache/%s.%c", rel, kind);
    return n > 0 && (size_t)n < cap && n < 120;
}
static bool cio_exists(const char *src, uint32_t key, char kind) {
    if (vault_path(src)) { char vn[160]; return vault_name_of(src, kind, vn, sizeof vn) && vault_find(vn) >= 0; }
    char p[64]; struct stat st;
    snprintf(p, sizeof p, QDIR "/%08lx.%c", (unsigned long)key, kind);
    return stat(p, &st) == 0;
}
static cio_t *cio_ropen(const char *src, uint32_t key, char kind) {
    cio_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    if (vault_path(src)) {
        char vn[160];
        int i = vault_name_of(src, kind, vn, sizeof vn) ? vault_find(vn) : -1;
        c->v = i >= 0 ? vault_open(i) : NULL;
    } else {
        snprintf(c->fin, sizeof c->fin, QDIR "/%08lx.%c", (unsigned long)key, kind);
        c->f = fopen(c->fin, "rb");
    }
    if (!c->f && !c->v) { free(c); return NULL; }
    return c;
}
static size_t cio_fread(void *buf, size_t sz, size_t n, cio_t *c) {
    if (c->f) return fread(buf, sz, n, c->f);
    ssize_t g = vault_read(c->v, c->pos, buf, sz * n);
    if (g < 0) return 0;
    c->pos += (uint64_t)g;
    return (size_t)g / sz;
}
static void cio_rclose(cio_t *c) { if (c->f) fclose(c->f); else vault_close(c->v); free(c); }
static cio_t *cio_wopen(const char *src, uint32_t key, char kind) {
    cio_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    if (vault_path(src)) {
        char vn[160];
        c->v = vault_name_of(src, kind, vn, sizeof vn) ? vault_put_begin(vn) : NULL;
    } else {
        mkdir(QDIR, 0777);
        snprintf(c->fin, sizeof c->fin, QDIR "/%08lx.%c", (unsigned long)key, kind);
        snprintf(c->tmp, sizeof c->tmp, "%s.tmp", c->fin);
        c->f = fopen(c->tmp, "wb");
    }
    if (!c->f && !c->v) { free(c); return NULL; }
    return c;
}
static size_t cio_fwrite(const void *buf, size_t sz, size_t n, cio_t *c) {
    if (c->f) return fwrite(buf, sz, n, c->f);
    return vault_put_write(c->v, buf, sz * n) ? n : 0;
}
static bool cio_wclose(cio_t *c, bool ok) {
    if (c->f) {
        fclose(c->f);
        if (ok) { remove(c->fin); ok = rename(c->tmp, c->fin) == 0; } else remove(c->tmp);
    } else ok = vault_put_end(c->v, ok);
    free(c);
    return ok;
}
static int64_t room_checked_us, room_blocked_until;
static int64_t room_left = -1;
static bool cache_room(size_t need) {
    int64_t now = esp_timer_get_time();
    if (now < room_blocked_until) return false;
    if (room_left < 0 || now - room_checked_us > 30000000LL) {
        uint64_t total = 0, free_b = 0;
        room_checked_us = now;
        if (esp_vfs_fat_info("/sdcard", &total, &free_b) != ESP_OK) { room_blocked_until = now + 60000000LL; return false; }
        uint64_t reserve = 10ULL * 1024 * 1024;   // ten megabytes are always left alone
        room_left = free_b > reserve ? (int64_t)(free_b - reserve) : 0;
    }
    if (room_left < (int64_t)need) return false;
    room_left -= (int64_t)need;
    return true;
}
static void cache_failed(void) { room_blocked_until = esp_timer_get_time() + 60000000LL; }
// The quarter size copy of the whole picture, for zooms that are not past a quarter.
typedef struct { uint32_t magic, key; uint16_t w, h, rw, rh; } rhdr_t;
#define RMAGIC 0x31525721u
static bool r_exists(const pc_t *e) { return cio_exists(e->path, e->key, 'r'); }
static bool r_load(pc_t *e) {   // into the entry's saved part, as a whole picture at one quarter
    cio_t *f = cio_ropen(e->path, e->key, 'r');
    if (!f) return false;
    rhdr_t h;
    int rw = (e->w / 4) * 4, rh = (e->h / 4) * 4;
    bool ok = cio_fread(&h, sizeof h, 1, f) == 1 && h.magic == RMAGIC && h.key == e->key && h.w == e->w && h.h == e->h && h.rw == rw / 4 && h.rh == rh / 4;
    if (ok) {
        free(e->win); e->win = NULL;   // the caller detached its shared raster; do not hold two large windows
        make_room((size_t)(rw / 4) * (rh / 4) * 2 + 64 * 1024);
    }
    uint16_t *px = ok ? heap_caps_malloc((size_t)(rw / 4) * (rh / 4) * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) : NULL;
    ok = px && cio_fread(px, 2, (size_t)(rw / 4) * (rh / 4), f) == (size_t)(rw / 4) * (rh / 4);
    cio_rclose(f);
    if (!ok) { free(px); return false; }
    free(e->win);
    e->win = px; e->winw = rw / 4; e->winh = rh / 4; e->wind = 4; e->winx0 = e->winy0 = 0;
    return true;
}
static void r_make(pc_t *e) {   // decodes the whole picture at a quarter and keeps it on the card
    if (!quarter_for(e->path) || r_exists(e) || !cache_room((size_t)(e->w / 4) * (e->h / 4) * 2 + 64)) return;
    int rw = (e->w / 4) * 4, rh = (e->h / 4) * 4;
    uint16_t *px = heap_caps_malloc((size_t)(rw / 4) * (rh / 4) * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!px) return;
    if (jf_region_bg(e->jf, 4, 0, 0, rw, rh, px)) {
        cio_t *f = cio_wopen(e->path, e->key, 'r');
        if (f) {
            rhdr_t h = {RMAGIC, e->key, (uint16_t)e->w, (uint16_t)e->h, (uint16_t)(rw / 4), (uint16_t)(rh / 4)};
            size_t n = (size_t)(rw / 4) * (rh / 4);
            bool ok = cio_fwrite(&h, sizeof h, 1, f) == 1 && cio_fwrite(px, 2, n, f) == n;
            if (!cio_wclose(f, ok)) cache_failed();
        }
    }
    free(px);
}
static bool q_exists(const pc_t *e) { return cio_exists(e->path, e->key, 'q'); }
static bool q_load(pc_t *e, uint16_t **px_out) {
    cio_t *f = cio_ropen(e->path, e->key, 'q');
    if (!f) return false;
    size_t ovw = (size_t)(e->w / 8 * 8) / 8, ovh = (size_t)(e->h / 8 * 8) / 8, n = jf_index_count(e->jf), cks = jf_index_ck_size();
    qhdr_t h;
    bool ok = cio_fread(&h, sizeof h, 1, f) == 1 && h.magic == QMAGIC && h.key == e->key && h.w == e->w && h.h == e->h && h.ovw == ovw && h.ovh == ovh && h.ckn == n && h.cks == cks;
    uint16_t *px = NULL;
    void *ck = NULL;
    uint8_t *set = NULL;
    if (ok) {
        make_room(ovw * ovh * 2 + n * cks + n + 64 * 1024);
        px = heap_caps_malloc(ovw * ovh * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        ck = heap_caps_malloc(n * cks, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        set = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        ok = px && ck && set && cio_fread(px, 2, ovw * ovh, f) == ovw * ovh && cio_fread(ck, cks, n, f) == n && cio_fread(set, 1, n, f) == n;
    }
    cio_rclose(f);
    if (ok) ok = jf_index_import(e->jf, ck, set);
    free(ck); free(set);
    if (!ok) { free(px); return false; }
    *px_out = px;
    return true;
}
static void q_save(pc_t *e) {
    if (!quick_for(e->path) || !e->ov || !jf_indexed(e->jf)) return;
    if (!cache_room((size_t)e->ovw * e->ovh * 2 + 200000)) return;
    size_t n = jf_index_count(e->jf), cks = jf_index_ck_size();
    void *ck = heap_caps_malloc(n * cks, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *set = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool ok = ck && set && jf_index_export(e->jf, ck, set);
    cio_t *f = ok ? cio_wopen(e->path, e->key, 'q') : NULL;
    if (f) {
        qhdr_t h = {QMAGIC, e->key, (uint32_t)n, (uint16_t)e->w, (uint16_t)e->h, (uint16_t)e->ovw, (uint16_t)e->ovh, (uint16_t)cks};
        size_t ovn = (size_t)e->ovw * e->ovh;
        ok = cio_fwrite(&h, sizeof h, 1, f) == 1 && cio_fwrite(e->ov, 2, ovn, f) == ovn && cio_fwrite(ck, cks, n, f) == n && cio_fwrite(set, 1, n, f) == n;
        if (!cio_wclose(f, ok)) cache_failed();
    }
    free(ck); free(set);
}
static bool pc_make_ov(pc_t *e) {   // the whole picture at one eighth. This pass also makes the index
    for (;;) {   // only one task works on a picture at a time, a second one waits and then finds it done
        xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
        if (e->ov) { xSemaphoreGiveRecursive(pc_lock); return true; }
        if (!e->making) { e->making = 1; xSemaphoreGiveRecursive(pc_lock); break; }
        xSemaphoreGiveRecursive(pc_lock);
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    int rw = (e->w / 8) * 8, rh = (e->h / 8) * 8;
    int64_t t0 = esp_timer_get_time();
    uint16_t *px = NULL;
    bool from_card = quick_for(e->path) && q_load(e, &px);
    if (from_card) ESP_LOGI(TAG, "%s: small copy and index from the card in %lld ms", e->path, (long long)((esp_timer_get_time() - t0) / 1000));
    else px = heap_caps_malloc((size_t)(rw / 8) * (rh / 8) * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!px) { e->making = 0; return false; }
    if (!from_card) {
        bool got = xTaskGetCurrentTaskHandle() == pre_task ? jf_region_bg(e->jf, 8, 0, 0, rw, rh, px) : jf_region(e->jf, 8, 0, 0, rw, rh, px);
        if (!got) { free(px); e->making = 0; return false; }
        ESP_LOGI(TAG, "%s: whole picture at 1/8 and the index in %lld ms, %d ms of that reading the card", e->path, (long long)((esp_timer_get_time() - t0) / 1000), jf_io_ms(e->jf));
    }
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    e->ov = px; e->ovw = rw / 8; e->ovh = rh / 8;
    e->unsaved = !from_card || (quarter_for(e->path) && !r_exists(e));   // also fills the quarter copy for older caches
    e->making = 0;
    pc_trim();
    xSemaphoreGiveRecursive(pc_lock);
    return true;
}
// Finds or makes the entry for a path, and waits for it if another task is on it. NULL when it is not a big baseline JPEG.
static pc_t *pc_get(const char *path) {
    pc_init();
    for (;;) {
        xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
        pc_t *e = pc_find(path);
        if (e && e->state == 2) { e->used = esp_timer_get_time(); xSemaphoreGiveRecursive(pc_lock); return e; }
        if (!e) {
            e = pc_slot();
            if (!e) { xSemaphoreGiveRecursive(pc_lock); return NULL; }
            e->state = 1; snprintf(e->path, sizeof e->path, "%s", path);
            xSemaphoreGiveRecursive(pc_lock);
            bool ok = pc_open(e, path);
            xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
            if (!ok) { memset(e, 0, sizeof *e); xSemaphoreGiveRecursive(pc_lock); return NULL; }
            e->state = 2; e->used = esp_timer_get_time();
            xSemaphoreGiveRecursive(pc_lock);
            return e;
        }
        xSemaphoreGiveRecursive(pc_lock);
        vTaskDelay(pdMS_TO_TICKS(30));   // another task is making it
    }
}
static char pre_paths[4][260];
static char scan_dir[260], scan_cur[64];
static volatile int scanning;
static int name_cmp(const void *a, const void *b) { return strcasecmp((const char *)a, (const char *)b); }
static void save_unsaved(void) {   // quick copies of what the person looked at
    for (;;) {
        if (!bg_wait_idle(pre_gen)) return;
        pc_t *e = NULL;
        xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
        for (int i = 0; i < PC_N; i++) if (pcs[i].state == 2 && pcs[i].ov && pcs[i].unsaved && !pcs[i].making) { e = &pcs[i]; break; }
        if (e) { e->unsaved = 0; e->making = 1; }
        xSemaphoreGiveRecursive(pc_lock);
        if (!e) return;
        q_save(e);
        r_make(e);
        xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
        e->making = 0;
        xSemaphoreGiveRecursive(pc_lock);
    }
}
// With nothing else to do, makes quick copies for the other pictures of the folder, nearest first, going on the way the person is going.
static void scan_folder(int gen) {
    if (!quick_for(scan_dir) || !scan_dir[0]) return;
    int cap = 1024, n = 0;
    char (*names)[64] = heap_caps_malloc((size_t)cap * 64, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    DIR *d = opendir(scan_dir);
    if (!names || !d) { if (d) closedir(d); free(names); return; }
    struct dirent *de;
    while ((de = readdir(d)) && n < cap) {
        const char *x = strrchr(de->d_name, '.');
        if (de->d_name[0] == '.' || !x || strlen(de->d_name) >= 64 || (strcasecmp(x, ".jpg") && strcasecmp(x, ".jpeg"))) continue;
        snprintf(names[n++], 64, "%s", de->d_name);
    }
    closedir(d);
    qsort(names, (size_t)n, 64, name_cmp);
    int ci = 0;
    for (int i = 0; i < n; i++) if (!strcasecmp(names[i], scan_cur)) ci = i;
    scanning = 1;
    for (int step = 1; step < 2 * n && gen == pre_gen; step++) {
        int i = (step & 1) ? ci + (step + 1) / 2 : ci - step / 2;   // ahead, behind, further ahead, further behind
        if (i < 0 || i >= n) continue;
        if (!bg_wait_idle(gen)) break;
        pc_t *t = heap_caps_calloc(1, sizeof *t, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!t) break;
        char path[300];
        snprintf(path, sizeof path, "%s/%s", scan_dir, names[i]);
        xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
        pc_t *have = pc_find(path);
        xSemaphoreGiveRecursive(pc_lock);
        if (!have && pc_open(t, path)) {
            if (!q_exists(t) && pc_make_ov(t)) q_save(t);
            r_make(t);
        }
        pc_drop(t);
        free(t);
        vTaskDelay(pdMS_TO_TICKS(40));
    }
    scanning = 0;
    free(names);
}
static void preload_task(void *arg);
void imgview_scan_start(const char *dir, const char *current) {
    // starts making quick copies for the folder now, nearest the current picture first
    pc_init();
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    snprintf(scan_dir, sizeof scan_dir, "%s", dir);
    snprintf(scan_cur, sizeof scan_cur, "%s", current);
    pre_n = 0;
    pre_gen++;
    if (!pre_task) xTaskCreatePinnedToCore(preload_task, "imgpre", 6144, NULL, 1, &pre_task, 1);
    xSemaphoreGiveRecursive(pc_lock);
    if (pre_task) xTaskNotifyGive(pre_task);
}
void imgview_scan_dir(const char *dir, const char *current) {
    snprintf(scan_dir, sizeof scan_dir, "%s", dir);
    snprintf(scan_cur, sizeof scan_cur, "%s", current);
}
static void preload_task(void *arg) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        int gen;
        do {
            gen = pre_gen;
            for (int i = 0; i < pre_n && gen == pre_gen; i++) {
                char path[260];
                if (!bg_wait(gen)) break;   // waits here, before an entry is claimed: a picture someone wants to open must never wait on a held entry
                xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
                snprintf(path, sizeof path, "%.259s", pre_paths[i]);
                pc_t *e = pc_find(path);
                bool mine = false;
                if (!e) {
                    e = pc_slot();
                    if (e) { e->state = 1; snprintf(e->path, sizeof e->path, "%s", path); mine = true; }
                } else if (e->state != 2 || e->ov || e->making) e = NULL;   // there already, or another task is on it
                xSemaphoreGiveRecursive(pc_lock);
                if (!e) continue;
                if (mine && !pc_open(e, path)) { xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY); memset(e, 0, sizeof *e); xSemaphoreGiveRecursive(pc_lock); continue; }
                if (gen != pre_gen) { if (mine) { xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY); e->state = 2; xSemaphoreGiveRecursive(pc_lock); } continue; }
                pc_make_ov(e);
                xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
                e->state = 2; e->used = esp_timer_get_time() - 1000000;   // made ahead, so it is the first to go if room is needed
                xSemaphoreGiveRecursive(pc_lock);
            }
            save_unsaved();
            if (gen == pre_gen) scan_folder(gen);
        } while (gen != pre_gen);
    }
}
void imgview_preload(const char *const *paths, int n) {
    pc_init();
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    pre_n = n > 4 ? 4 : n;
    for (int i = 0; i < pre_n; i++) snprintf(pre_paths[i], sizeof pre_paths[i], "%s", paths[i]);
    pre_gen++;
    if (!pre_task) xTaskCreatePinnedToCore(preload_task, "imgpre", 6144, NULL, 1, &pre_task, 1);
    xSemaphoreGiveRecursive(pc_lock);
    if (pre_task) xTaskNotifyGive(pre_task);
}
void imgview_cache_free(void) {
    pc_init();
    pre_n = 0; pre_gen++;
    jf_cancel(true);   // what is being made for later stops at its next row, so leaving or turning off is not held up
    for (int i = 0; i < 100; i++) {   // let a picture that is being made finish
        bool busy = false;
        xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
        for (int k = 0; k < PC_N; k++) if (pcs[k].state == 1 || pcs[k].making) busy = true;
        if (scanning) busy = true;
        xSemaphoreGiveRecursive(pc_lock);
        if (!busy) break;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
    jf_cancel(false);
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    for (int k = 0; k < PC_N; k++) if (pcs[k].state == 2 && &pcs[k] != cur) pc_drop(&pcs[k]);
    xSemaphoreGiveRecursive(pc_lock);
}

// ---------- PNG ----------
static void progress(int pct);
typedef struct {
    uint32_t w, h;
    uint8_t depth, ctype, interlace, ch;
    uint8_t pal[256][3], palpha[256];
    int npal;
    bool has_trns; uint16_t trns_g, trns_rgb[3];
} png_t;
static uint32_t be32(const uint8_t *p) { return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]; }
static bool png_header(const uint8_t *d, size_t n, png_t *p) {
    static const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a};
    if (n < 33 || memcmp(d, sig, 8) || memcmp(d + 12, "IHDR", 4)) return false;
    memset(p, 0, sizeof *p);
    p->w = be32(d + 16); p->h = be32(d + 20); p->depth = d[24]; p->ctype = d[25]; p->interlace = d[28];
    p->ch = p->ctype == 0 ? 1 : p->ctype == 2 ? 3 : p->ctype == 3 ? 1 : p->ctype == 4 ? 2 : 4;
    for (size_t o = 33; o + 12 <= n;) {   // palette and transparency chunks come before the data
        uint32_t cl = be32(d + o);
        const uint8_t *ty = d + o + 4, *cd = d + o + 8;
        if (o + 12 + cl > n) break;
        if (!memcmp(ty, "PLTE", 4)) { p->npal = (int)(cl / 3) > 256 ? 256 : (int)(cl / 3); for (int i = 0; i < p->npal; i++) memcpy(p->pal[i], cd + 3 * i, 3); }
        else if (!memcmp(ty, "tRNS", 4)) {
            p->has_trns = true;
            if (p->ctype == 3) for (uint32_t i = 0; i < cl && i < 256; i++) p->palpha[i] = cd[i];
            else if (p->ctype == 0 && cl >= 2) p->trns_g = (uint16_t)((cd[0] << 8) | cd[1]);
            else if (p->ctype == 2 && cl >= 6) for (int i = 0; i < 3; i++) p->trns_rgb[i] = (uint16_t)((cd[2 * i] << 8) | cd[2 * i + 1]);
        } else if (!memcmp(ty, "IDAT", 4)) break;
        o += 12 + cl;
    }
    if (p->ctype == 3) for (int i = 0; i < 256; i++) if (!p->has_trns) p->palpha[i] = 255;
    return p->w > 0 && p->h > 0 && p->w <= 30000 && p->h <= 30000;
}
static inline uint8_t paeth(int a, int b, int c) {
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    return (uint8_t)(pa <= pb && pa <= pc ? a : pb <= pc ? b : c);
}
// Decodes row by row and shrinks by an integer on the way. Returns a new buffer of ceil(w/den) by ceil(h/den), panel ordered RGB565.
static uint16_t *png_decode(const uint8_t *d, size_t n, const png_t *p, int den, int *ow, int *oh) {
    int w = (int)p->w, h = (int)p->h;
    int ocw = (w + den - 1) / den, och = (h + den - 1) / den;
    size_t stride = ((size_t)w * p->ch * p->depth + 7) / 8;
    int bpp = (p->ch * p->depth + 7) / 8;
    uint16_t *out = heap_caps_malloc((size_t)ocw * och * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *line = heap_caps_calloc(1, stride + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *prev = heap_caps_calloc(1, stride + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *dict = heap_caps_malloc(TINFL_LZ_DICT_SIZE, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint32_t *sum = heap_caps_calloc((size_t)ocw * 3, 4, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    tinfl_decompressor *inf = heap_caps_malloc(sizeof *inf, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool ok = out && line && prev && dict && sum && inf;
    if (!ok) { fail("Not enough memory for that picture."); goto done; }
    tinfl_init(inf);
    size_t lpos = 0, dict_ofs = 0;
    int y = 0;
    // the next piece of compressed data: the chunks named IDAT, one after the other
    size_t chunk_o = 33, in_left = 0; const uint8_t *in_p = NULL;
    bool done_inflate = false;
    while (y < h && !done_inflate) {
        if (in_left == 0) {   // find the next IDAT chunk
            in_p = NULL;
            while (chunk_o + 12 <= n) {
                uint32_t cl = be32(d + chunk_o);
                if (chunk_o + 12 + cl > n) break;
                bool idat = !memcmp(d + chunk_o + 4, "IDAT", 4);
                size_t at = chunk_o + 8;
                chunk_o += 12 + cl;
                if (idat && cl) { in_p = d + at; in_left = cl; break; }
            }
        }
        bool more = in_p != NULL;
        size_t in_n = in_left, out_n = TINFL_LZ_DICT_SIZE - dict_ofs;
        int flags = (more ? TINFL_FLAG_HAS_MORE_INPUT : 0) | TINFL_FLAG_PARSE_ZLIB_HEADER;   // PNG data is zlib wrapped
        if (!in_p) in_n = 0;
        tinfl_status st = tinfl_decompress(inf, in_p, &in_n, dict, dict + dict_ofs, &out_n, flags);
        if (in_p) { in_p += in_n; in_left -= in_n; }
        if (st < TINFL_STATUS_DONE) { ok = false; fail("That PNG is damaged."); goto done; }
        // the new bytes, fed to the row builder
        const uint8_t *s = dict + dict_ofs;
        size_t left = out_n;
        while (left && y < h) {
            size_t take = stride + 1 - lpos;
            if (take > left) take = left;
            memcpy(line + lpos, s, take);
            lpos += take; s += take; left -= take;
            if (lpos < stride + 1) break;
            lpos = 0;
            // undo the row filter
            uint8_t ft = line[0];
            uint8_t *cur = line + 1, *up = prev + 1;
            for (size_t i = 0; i < stride; i++) {
                int a = i >= (size_t)bpp ? cur[i - bpp] : 0, b = up[i], c = i >= (size_t)bpp ? up[i - bpp] : 0;
                int v = cur[i];
                switch (ft) { case 1: v += a; break; case 2: v += b; break; case 3: v += (a + b) / 2; break; case 4: v += paeth(a, b, c); break; default: break; }
                cur[i] = (uint8_t)v;
            }
            // to colors, added into the block of the shrunk row
            uint32_t *sp = sum + 0;
            for (int x = 0; x < w; x++) {
                int r, g, bl, al = 255;
                if (p->depth == 8 || p->depth == 16) {
                    int st2 = p->depth == 8 ? 1 : 2;
                    const uint8_t *px = cur + (size_t)x * p->ch * st2;
                    switch (p->ctype) {
                        case 0: r = g = bl = px[0]; if (p->has_trns && (uint16_t)(st2 == 1 ? px[0] : (px[0] << 8) | px[1]) == p->trns_g) al = 0; break;
                        case 2: r = px[0]; g = px[st2]; bl = px[2 * st2];
                            if (p->has_trns && (st2 == 1 ? (px[0] == p->trns_rgb[0] && px[1] == p->trns_rgb[1] && px[2] == p->trns_rgb[2]) : (((px[0] << 8) | px[1]) == p->trns_rgb[0] && ((px[2] << 8) | px[3]) == p->trns_rgb[1] && ((px[4] << 8) | px[5]) == p->trns_rgb[2]))) al = 0;
                            break;
                        case 3: { int ix = px[0]; r = p->pal[ix][0]; g = p->pal[ix][1]; bl = p->pal[ix][2]; al = p->palpha[ix]; break; }
                        case 4: r = g = bl = px[0]; al = px[st2]; break;
                        default: r = px[0]; g = px[st2]; bl = px[2 * st2]; al = px[3 * st2]; break;
                    }
                } else {   // 1, 2 and 4 bit gray or palette
                    int perbyte = 8 / p->depth, idx = x / perbyte, sh = 8 - p->depth * (x % perbyte + 1);
                    int v = (cur[idx] >> sh) & ((1 << p->depth) - 1);
                    if (p->ctype == 3) { r = p->pal[v][0]; g = p->pal[v][1]; bl = p->pal[v][2]; al = p->palpha[v]; }
                    else { r = g = bl = v * 255 / ((1 << p->depth) - 1); if (p->has_trns && v == p->trns_g) al = 0; }
                }
                if (al < 255) { r = (r * al + 128 * (255 - al)) / 255; g = (g * al + 128 * (255 - al)) / 255; bl = (bl * al + 128 * (255 - al)) / 255; }   // see through parts show as mid gray
                uint32_t *q = sp + (size_t)(x / den) * 3;
                q[0] += (uint32_t)r; q[1] += (uint32_t)g; q[2] += (uint32_t)bl;
            }
            if ((y % den) == den - 1 || y == h - 1) {
                int rows = (y % den) + 1;
                uint16_t *orow = out + (size_t)(y / den) * ocw;
                for (int ox = 0; ox < ocw; ox++) {
                    int cols = w - ox * den < den ? w - ox * den : den;
                    uint32_t cnt = (uint32_t)(rows * cols);
                    uint32_t *q = sum + (size_t)ox * 3;
                    uint32_t R = q[0] / cnt, G = q[1] / cnt, B = q[2] / cnt;
                    uint16_t v = (uint16_t)(((R & 0xF8) << 8) | ((G & 0xFC) << 3) | (B >> 3));
                    orow[ox] = (uint16_t)((v >> 8) | (v << 8));
                    q[0] = q[1] = q[2] = 0;
                }
            }
            memcpy(prev, line, stride + 1);
            y++;
            if ((y & 31) == 0) progress(y * 100 / h);
        }
        dict_ofs = (dict_ofs + out_n) & (TINFL_LZ_DICT_SIZE - 1);
        if (st == TINFL_STATUS_DONE) done_inflate = true;
        if (!more && st == TINFL_STATUS_NEEDS_MORE_INPUT) break;
    }
    if (y < h) { ok = false; fail("That PNG ends too early."); }
done:
    free(line); free(prev); free(dict); free(sum); free(inf);
    if (!ok) { free(out); return NULL; }
    *ow = ocw; *oh = och;
    return out;
}

// ---------- decoding to the size the view needs ----------
// ---------- JPEG read as it goes ----------
typedef struct { FILE *f; const uint8_t *mem; size_t len, pos; uint16_t *out; int ow, oh; } jsx_t;
static UINT jsx_in(JDEC *jd, BYTE *buf, UINT n) {
    jsx_t *c = (jsx_t *)jd->device;
    if (c->f) {
        if (buf) return (UINT)fread(buf, 1, n, c->f);
        return fseek(c->f, (long)n, SEEK_CUR) == 0 ? n : 0;
    }
    UINT left = c->len > c->pos ? (UINT)(c->len - c->pos) : 0;
    if (n > left) n = left;
    if (buf) memcpy(buf, c->mem + c->pos, n);
    c->pos += n;
    return n;
}
static UINT jsx_out(JDEC *jd, void *bitmap, JRECT *rc) {
    jsx_t *c = (jsx_t *)jd->device;
    const uint8_t *in = (const uint8_t *)bitmap;   // red, green, blue, three bytes a pixel
    for (int y = rc->top; y <= rc->bottom; y++) for (int x = rc->left; x <= rc->right; x++, in += 3) {
        if (x >= c->ow || y >= c->oh) continue;
        uint16_t v = (uint16_t)(((in[0] & 0xF8) << 8) | ((in[1] & 0xFC) << 3) | (in[2] >> 3));
        c->out[(size_t)y * c->ow + x] = (uint16_t)((v >> 8) | (v << 8));
    }
    return 1;
}
// Decodes a baseline JPEG from the open file, or from memory when there is no file, shrunk by den (1, 2, 4 or 8).
static bool jpeg_stream(FILE *f, const uint8_t *mem, size_t len, int den, uint16_t **px, int *ow, int *oh) {
    uint8_t *work = heap_caps_malloc(4096, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!work) return false;
    jsx_t c = {.f = f, .mem = mem, .len = len};
    if (f) rewind(f);
    JDEC jd;
    JRESULT r = jd_prepare(&jd, jsx_in, work, 4096, &c);
    if (r != JDR_OK) { free(work); ESP_LOGW(TAG, "jpeg prepare error %d", (int)r); return false; }
    int scale = den == 1 ? 0 : den == 2 ? 1 : den == 4 ? 2 : 3;
    c.ow = (int)jd.width / den; c.oh = (int)jd.height / den;
    if (c.ow < 1 || c.oh < 1) { free(work); return false; }
    c.out = heap_caps_calloc((size_t)c.ow * c.oh, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!c.out) { free(work); ESP_LOGW(TAG, "jpeg %ux%u at 1/%d needs %u bytes, free block %u", (unsigned)jd.width, (unsigned)jd.height, den, (unsigned)((size_t)c.ow * c.oh * 2), (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM)); return false; }
    r = jd_decomp(&jd, jsx_out, (BYTE)scale);
    free(work);
    if (r != JDR_OK) { free(c.out); ESP_LOGW(TAG, "jpeg decode error %d", (int)r); return false; }
    *px = c.out; *ow = c.ow; *oh = c.oh;
    return true;
}

static const int DENS[] = {1, 2, 4, 8, 16, 32};
static bool decode_into(raster_t *r, int den) {
    if (r->px && r->den == den) return true;
    free(r->px); r->px = NULL;
    if (kind == K_JPEG) {
        if (den > 8) return fail("That picture is too large to show.");
        int ow = 0, oh = 0;
        if (!jpeg_stream(jfile, src, src_len, den, &r->px, &ow, &oh)) return fail(r->px ? "That JPEG could not be decoded." : "That JPEG could not be decoded, or it needs more memory than there is.");
        r->w = ow; r->h = oh; r->den = den;
        ESP_LOGI(TAG, "jpeg at 1/%d: %dx%d", den, ow, oh);
        return true;
    }
    png_t p;
    if (!png_header(src, src_len, &p)) return fail("That PNG could not be read.");
    int ow = 0, oh = 0;
    r->px = png_decode(src, src_len, &p, den, &ow, &oh);
    if (!r->px) return false;
    r->w = ow; r->h = oh; r->den = den;
    return true;
}

// ---------- the general decoder, for what the others cannot read ----------
// The picture is decoded whole, so it has to fit in memory with room to spare. A progressive JPEG needs about 8 bytes per pixel while it decodes.
static bool open_general(size_t budget, bool progressive) {
    int w = 0, h = 0, c = 0;
    if (!stbi_info_from_memory(src, (int)src_len, &w, &h, &c)) return fail("That picture type is not supported.");
    size_t per = progressive ? 8 : 4;
    ESP_LOGI(TAG, "general decoder: %dx%d, needs about %u bytes, budget %u", w, h, (unsigned)((size_t)w * h * per), (unsigned)budget);
    if ((size_t)w * h * per > budget) {
        char t[160];
        snprintf(t, sizeof t, "%d x %d is %.1f megapixels. This kind of picture opens up to about %.1f megapixels here, the file size does not matter, the pixel count does.", w, h, (double)w * h / 1e6, (double)budget / per / 1e6);
        return fail(t);
    }
    uint8_t *rgb = stbi_load_from_memory(src, (int)src_len, &w, &h, &c, 3);
    if (!rgb) return fail("That picture could not be decoded.");
    uint16_t *o = (uint16_t *)rgb;   // converted in place, each output pixel is behind the three bytes it came from
    for (size_t i = 0; i < (size_t)w * h; i++) {
        uint16_t v = (uint16_t)(((rgb[3 * i] & 0xF8) << 8) | ((rgb[3 * i + 1] & 0xFC) << 3) | (rgb[3 * i + 2] >> 3));
        o[i] = (uint16_t)((v >> 8) | (v << 8));
    }
    uint16_t *small = heap_caps_realloc(rgb, (size_t)w * h * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    free(src); src = NULL; src_len = 0;   // the compressed file is not needed any more
    free_rasters();
    R[1].px = small ? small : o;
    R[1].w = fw = w; R[1].h = fh = h; R[1].den = 1;
    kind = K_RAW; raw_den = 1;
    return true;
}

// A progressive JPEG too big to decode whole: its first scan is a copy at one eighth of the size, and that is read on its own.
static bool open_dc(void) {
    int ow = 0, oh = 0, w = 0, h = 0;
    char e[96] = "";
    uint16_t *px = jpegdc_decode(src, src_len, &ow, &oh, &w, &h, e, sizeof e);
    if (!px) return fail(e[0] ? e : "That JPEG could not be read.");
    free_rasters();
    R[1].px = px; R[1].w = ow; R[1].h = oh; R[1].den = 8;
    fw = w; fh = h;
    free(src); src = NULL; src_len = 0;
    kind = K_RAW; raw_den = 8;
    ESP_LOGI(TAG, "progressive JPEG %dx%d opened from its first scan, %dx%d", w, h, ow, oh);
    return true;
}

// ---------- zoom steps ----------
static int den_ideal(float z) {   // the biggest shrink that still has a decoded pixel for each screen pixel
    float limit = kind == K_JFAST ? 2.0f : 1.0f;   // a big camera picture may be stretched up to twice from the small copy, which makes the first zoom steps instant
    int d = 1;
    for (int i = 0; i < 6; i++) if (z * DENS[i] <= limit) d = DENS[i];
    return d;
}
static void build_steps(size_t budget) {
    den_min = 32;   // the smallest shrink whose decoded copy fits in memory
    if (kind == K_RAW || kind == K_GIF) { den_min = raw_den; }
    else if (kind == K_JFAST) { den_min = 1; }   // a part is decoded at full size when it is needed
    else for (int i = 0; i < 6; i++) {
        size_t bytes = (size_t)((fw + DENS[i] - 1) / DENS[i]) * (size_t)((fh + DENS[i] - 1) / DENS[i]) * 2;
        if (bytes <= budget) { den_min = DENS[i]; break; }
    }
    if (kind == K_JPEG && den_min > 8) den_min = 8;   // the JPEG decoder shrinks by 8 at most
    float zfit = fminf((float)SW / fw, (float)SH / fh);
    float zmax = ZOOM_TOP / den_min;                  // a very large picture cannot show every one of its pixels, this is how far it can go
    nz = 0;
    float s0 = zfit < 1.0f ? zfit : 1.0f;             // the whole picture, small pictures are not blown up yet
    zs[nz++] = s0;
    float z = s0;
    if (zfit > s0 * 1.05f) { z = zfit; zs[nz++] = z; }   // first zoom: full width or height
    while (nz < MAX_STEPS - 1 && z * 1.05f < zmax) {
        z = z * 2.0f;
        if (z > zmax) z = zmax;
        zs[nz++] = z;
    }
    zi = 0;
    den_over = den_ideal(zs[0]);
    if (den_over < den_min) den_over = den_min;
}

// ---------- progressive zoom ----------
// A zoom shows the best copy already in memory at once, stretched, and a task makes the sharp part for this step. When it is ready it is put on screen,
// the picture never waits and nothing is thrown away on the card. Zooming back out uses the sharper part it already has.
typedef struct { pc_t *e; uint32_t key; int dt, lx, ly, hx, hy, rawW, rawH, gen; float vmax; } rf_req_t;
static struct {
    rf_req_t q;                 // the latest part that is wanted
    bool want, running;
    int gen;
    uint16_t *px; pc_t *pe; int pdt, px0, py0, pw, ph;   // a finished part waiting to be taken by the screen
    pc_t *fail_e; int fail_dt, fail_lx, fail_ly, fail_hx, fail_hy;   // a part that could not be made, not asked for again at the same place
} RF;
static volatile int ref_abort;
static TaskHandle_t ref_task;
static void rf_reset(void) {
    pc_init();
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    RF.want = false; ref_abort = 1;
    free(RF.px); RF.px = NULL; RF.pe = NULL; RF.fail_e = NULL;
    xSemaphoreGiveRecursive(pc_lock);
}
static bool win_geom(int dt, int lx, int ly, int hx, int hy, float vmax, int rawW_, int rawH_, int attempt, int *ox0, int *oy0, int *oww, int *ohh) {
    int mx = (int)(vmax * 0.4f);   // room around
    if (attempt == 1) mx /= 4; else if (attempt == 2) mx = 0;
    long area_cap = 1500000L * dt * dt;     // at most about 1.5 million decoded pixels
    for (;;) {
        long wx = (long)(hx - lx + 1) + 2L * mx, wy = (long)(hy - ly + 1) + 2L * mx;
        if (wx * wy <= area_cap || mx == 0) break;
        mx /= 2;
    }
    int x0 = (lx - mx) & ~15, y0 = (ly - mx) & ~15;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    int x1 = (hx + mx + 16) & ~15, y1 = (hy + mx + 16) & ~15;
    if (x1 > rawW_) x1 = rawW_;
    if (y1 > rawH_) y1 = rawH_;
    int ww = ((x1 - x0) / dt) * dt, hh = ((y1 - y0) / dt) * dt;
    if (ww < dt || hh < dt) return false;
    *ox0 = x0; *oy0 = y0; *oww = ww; *ohh = hh;
    return true;
}
static void ref_task_fn(void *arg) {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        for (;;) {
            xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
            if (!RF.want) { xSemaphoreGiveRecursive(pc_lock); break; }
            rf_req_t q = RF.q;
            RF.want = false;
            if (q.e->state != 2 || !q.e->jf || q.e->key != q.key) { xSemaphoreGiveRecursive(pc_lock); continue; }   // the picture was let go meanwhile
            RF.running = true; ref_abort = 0; q.e->making = 1; ref_busy = 1; fg_busy = 1;
            xSemaphoreGiveRecursive(pc_lock);
            uint16_t *px = NULL;
            int x0 = 0, y0 = 0, ww = 0, hh = 0;
            bool ok = false;
            for (int attempt = 0; attempt < 3 && !ok && !ref_abort; attempt++) {
                if (!win_geom(q.dt, q.lx, q.ly, q.hx, q.hy, q.vmax, q.rawW, q.rawH, attempt, &x0, &y0, &ww, &hh)) break;
                size_t bytes = (size_t)(ww / q.dt) * (hh / q.dt) * 2;
                make_room(bytes + 64 * 1024);
                px = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
                if (!px) { ESP_LOGW(TAG, "sharp part %dx%d at 1/%d needs %u KB, largest free piece %u KB, try %d", ww, hh, q.dt, (unsigned)(bytes / 1024), (unsigned)(psram_block() / 1024), attempt + 1); continue; }
                int64_t td = esp_timer_get_time();
                ok = jf_region_stop(q.e->jf, q.dt, x0, y0, ww, hh, px, &ref_abort);
                ESP_LOGI(TAG, "sharp part %dx%d at 1/%d decoded in %lld ms%s", ww, hh, q.dt, (long long)((esp_timer_get_time() - td) / 1000), ok ? "" : ", stopped or failed");
                if (!ok) { free(px); px = NULL; }
            }
            xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
            q.e->making = 0; RF.running = false; ref_busy = 0; fg_busy = ui_busy;
            if (ok && q.gen == RF.gen) { free(RF.px); RF.px = px; RF.pe = q.e; RF.pdt = q.dt; RF.px0 = x0; RF.py0 = y0; RF.pw = ww / q.dt; RF.ph = hh / q.dt; }
            else {
                free(px);
                if (!ok && !ref_abort && q.gen == RF.gen) { RF.fail_e = q.e; RF.fail_dt = q.dt; RF.fail_lx = q.lx; RF.fail_ly = q.ly; RF.fail_hx = q.hx; RF.fail_hy = q.hy; }
            }
            xSemaphoreGiveRecursive(pc_lock);
        }
    }
}
static void rf_request(pc_t *e, int dt, int lx, int ly, int hx, int hy, float vmax) {
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    bool failed = RF.fail_e == e && RF.fail_dt == dt && RF.fail_lx == lx && RF.fail_ly == ly && RF.fail_hx == hx && RF.fail_hy == hy;
    rf_req_t *q = &RF.q;
    bool same = (RF.want || RF.running) && q->e == e && q->dt == dt && q->lx == lx && q->ly == ly && q->hx == hx && q->hy == hy;
    if (!failed && !same) {
        q->e = e; q->key = e->key; q->dt = dt; q->lx = lx; q->ly = ly; q->hx = hx; q->hy = hy; q->rawW = rawW; q->rawH = rawH; q->vmax = vmax; q->gen = ++RF.gen;
        RF.want = true;
        if (RF.running) ref_abort = 1;   // the part being made is for a place no longer wanted
    }
    xSemaphoreGiveRecursive(pc_lock);
    if (failed || same) return;
    if (!ref_task) xTaskCreatePinnedToCore(ref_task_fn, "imgref", 5120, NULL, 2, &ref_task, 1);
    if (ref_task) xTaskNotifyGive(ref_task);
}
static bool covers_r(const raster_t *r, int lx, int ly, int hx, int hy) {
    return r->px && lx >= r->x0 && ly >= r->y0 && hx < r->x0 + r->w * r->den && hy < r->y0 + r->h * r->den;
}
// Puts a finished part in place of the one on screen, the entry keeps it so coming back to this picture at this zoom shows it at once.
static void adopt_window(raster_t *r, uint16_t *px, int dt, int x0, int y0, int w, int h) {
    if (r->px && !r->shared) free(r->px);
    free(cur->win);
    r->px = px; r->w = w; r->h = h; r->den = dt; r->x0 = x0; r->y0 = y0; r->shared = true;
    cur->win = px; cur->winw = w; cur->winh = h; cur->wind = dt; cur->winx0 = x0; cur->winy0 = y0;
    pc_trim_win();
}
// The finished sharp part, if it is the one wanted now. One that is not is let go.
static bool rf_take(int dt, int lx, int ly, int hx, int hy) {
    bool ok = false;
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    if (RF.px) {
        ok = RF.pe == cur && RF.pdt == dt && lx >= RF.px0 && ly >= RF.py0 && hx < RF.px0 + RF.pw * dt && hy < RF.py0 + RF.ph * dt;
        if (ok) { adopt_window(&R[1], RF.px, dt, RF.px0, RF.py0, RF.pw, RF.ph); RF.px = NULL; RF.pe = NULL; }
        else { free(RF.px); RF.px = NULL; RF.pe = NULL; }
    }
    xSemaphoreGiveRecursive(pc_lock);
    return ok;
}
// The best copy in memory for a view whose sharp part is not made yet: the part on screen from a coarser step, the saved part, or the small copy of the whole picture.
static raster_t *rf_fallback(int dt, int lx, int ly, int hx, int hy) {
    raster_t *r = &R[1];
    if (r->px && r->den > dt && covers_r(r, lx, ly, hx, hy)) return r;
    if (cur->win && cur->wind > dt && lx >= cur->winx0 && ly >= cur->winy0 && hx < cur->winx0 + cur->winw * cur->wind && hy < cur->winy0 + cur->winh * cur->wind) {
        if (r->px && !r->shared) free(r->px);
        r->px = cur->win; r->w = cur->winw; r->h = cur->winh; r->den = cur->wind; r->x0 = cur->winx0; r->y0 = cur->winy0; r->shared = true;
        return r;
    }
    if (cur->ov) {
        raster_t *o = &R[0];
        if (!o->px) { o->px = cur->ov; o->w = cur->ovw; o->h = cur->ovh; o->den = 8; o->x0 = o->y0 = 0; o->shared = true; }
        return o;
    }
    return NULL;
}

// The decoded copy to draw the zoom z from, decoded now if it is not there yet.
static raster_t *copy_for_inner(float z, float vx, float vy, float vw, float vh) {
    if (kind == K_RAW || kind == K_GIF) return &R[1];
    if (kind == K_JFAST) {   // vx, vy, vw, vh: the part of the picture on screen, as it is seen
        int dt = den_ideal(z);
        if (dt >= 8) {   // the small copy of the whole picture, decoded from block averages alone, it lives in the cache
            raster_t *r = &R[0];
            if (!r->px) {
                if (!cur->ov) {
                    label("Loading...");
                    make_room((size_t)(cur->w / 8) * (cur->h / 8) * 2 + 64 * 1024);
                    if (!pc_make_ov(cur)) { fail("That JPEG could not be decoded."); return NULL; }
                }
                r->px = cur->ov; r->w = cur->ovw; r->h = cur->ovh; r->den = 8; r->x0 = r->y0 = 0; r->shared = true;
            }
            return r;
        }
        if (dt < 1) dt = 1;
        // the part wanted, in stored pixels: the view's corners turned back, with room around it so that moving a little needs no new decode
        int ax, ay, bx, by;
        orient_map(orient, (int)vx < 0 ? 0 : (int)vx, (int)vy < 0 ? 0 : (int)vy, rawW, rawH, &ax, &ay);
        int ex = (int)(vx + vw) - 1, ey = (int)(vy + vh) - 1;
        if (ex >= fw) ex = fw - 1;
        if (ey >= fh) ey = fh - 1;
        orient_map(orient, ex, ey, rawW, rawH, &bx, &by);
        int lx = ax < bx ? ax : bx, hx = ax < bx ? bx : ax, ly = ay < by ? ay : by, hy = ay < by ? by : ay;
        raster_t *r = &R[1];
        bool have = r->px && r->den <= dt && lx >= r->x0 && ly >= r->y0 && hx < r->x0 + r->w * r->den && hy < r->y0 + r->h * r->den;   // as sharp as wanted or sharper
        if (have) return r;
        if (rf_take(dt, lx, ly, hx, hy)) return r;
        if (cur->win && cur->wind == dt && lx >= cur->winx0 && ly >= cur->winy0 && hx < cur->winx0 + cur->winw * dt && hy < cur->winy0 + cur->winh * dt) {   // made on an earlier visit
            if (r->px && !r->shared) free(r->px);
            r->px = cur->win; r->w = cur->winw; r->h = cur->winh; r->den = dt; r->x0 = cur->winx0; r->y0 = cur->winy0; r->shared = true;
            ESP_LOGI(TAG, "part %dx%d at 1/%d from the saved one", cur->winw * dt, cur->winh * dt, dt);
            return r;
        }
        if (dt == 4 && quarter_for(cur->path) && r->px && r->px == cur->win) { r->px = NULL; r->shared = false; }   // r_load replaces the saved part
        if (dt == 4 && quarter_for(cur->path) && r_load(cur) && lx >= 0 && ly >= 0 && hx < cur->winw * 4 && hy < cur->winh * 4) {   // the quarter size copy from the card
            if (r->px && !r->shared) free(r->px);
            r->px = cur->win; r->w = cur->winw; r->h = cur->winh; r->den = 4; r->x0 = r->y0 = 0; r->shared = true;
            ESP_LOGI(TAG, "quarter size copy from the card");
            return r;
        }
        {   // shown at once from what is in memory, the sharp part comes from the task
            raster_t *fb = rf_fallback(dt, lx, ly, hx, hy);
            if (fb) { rf_request(cur, dt, lx, ly, hx, hy, fmaxf(vw, vh)); return fb; }
        }
        // Nothing in memory to show yet: three tries, each with less room around the wanted part: the whole margin, a quarter of it, none. A short memory makes the part smaller, it does not end the picture.
        int ww = 0, hh = 0, x0 = 0, y0 = 0;
        bool okd = false, had_mem = false;
        const char *why = "";
        for (int attempt = 0; attempt < 3 && !okd; attempt++) {
            int mx = (int)(fmaxf(vw, vh) * 0.4f);   // room around
            if (attempt == 1) mx /= 4; else if (attempt == 2) mx = 0;
            long area_cap = 1500000L * dt * dt;     // at most about 1.5 million decoded pixels
            for (;;) {
                long wx = (long)(hx - lx + 1) + 2L * mx, wy = (long)(hy - ly + 1) + 2L * mx;
                if (wx * wy <= area_cap || mx == 0) break;
                mx /= 2;
            }
            x0 = (lx - mx) & ~15; y0 = (ly - mx) & ~15;
            if (x0 < 0) x0 = 0;
            if (y0 < 0) y0 = 0;
            int x1 = (hx + mx + 16) & ~15, y1 = (hy + mx + 16) & ~15;
            if (x1 > rawW) x1 = rawW;
            if (y1 > rawH) y1 = rawH;
            ww = ((x1 - x0) / dt) * dt; hh = ((y1 - y0) / dt) * dt;
            if (ww < dt || hh < dt) return NULL;
            if (r->px) { if (!r->shared) free(r->px); else if (r->px == cur->win) { free(cur->win); cur->win = NULL; } r->px = NULL; r->shared = false; }
            size_t bytes = (size_t)(ww / dt) * (hh / dt) * 2;
            label("Loading...");
            make_room(bytes + 64 * 1024);
            r->px = heap_caps_malloc(bytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!r->px) { why = "no memory"; ESP_LOGW(TAG, "part %dx%d at 1/%d needs %u KB, largest free piece %u KB, try %d", ww, hh, dt, (unsigned)(bytes / 1024), (unsigned)(psram_block() / 1024), attempt + 1); continue; }
            had_mem = true;
            int64_t td = esp_timer_get_time();
            okd = jf_region(jfast, dt, x0, y0, ww, hh, r->px);
            if (okd && !jf_indexed(jfast)) ESP_LOGI(TAG, "no index yet, that part was found by reading from the start");
            ESP_LOGI(TAG, "part %dx%d at 1/%d decoded in %lld ms%s", ww, hh, dt, (long long)((esp_timer_get_time() - td) / 1000), okd ? "" : ", FAILED");
            if (!okd) { why = jf_last_fail(); ESP_LOGW(TAG, "part decode failed, try %d: %s", attempt + 1, why); free(r->px); r->px = NULL; }
        }
        if (!okd) { fail(had_mem ? "That part of the picture could not be read, try again." : "Not enough memory for that part of the picture."); return NULL; }
        r->w = ww / dt; r->h = hh / dt; r->den = dt; r->x0 = x0; r->y0 = y0;
        free(cur->win);   // the entry keeps this part, so coming back to this picture at this zoom shows it at once
        cur->win = r->px; cur->winw = r->w; cur->winh = r->h; cur->wind = dt; cur->winx0 = x0; cur->winy0 = y0;
        r->shared = true;
        pc_trim_win();
        return r;
    }
    int dt = den_ideal(z);
    if (dt < den_min) dt = den_min;
    raster_t *r = (den_over != den_min && dt >= den_over) ? &R[0] : &R[1];
    int want = r == &R[0] ? den_over : den_min;
    if (!r->px || r->den != want) {
        if (!decode_into(r, want)) return NULL;
    }
    return r;
}
static raster_t *copy_for(float z, float vx, float vy, float vw, float vh) {
    ui_busy = 1; fg_busy = 1;   // work for other pictures stops and waits while this one is made
    last_fg_us = esp_timer_get_time();
    raster_t *r = copy_for_inner(z, vx, vy, vw, vh);
    ui_busy = 0; fg_busy = ref_busy;
    return r;
}

static bool render(void) {
    int64_t t0 = esp_timer_get_time();
    float z = zs[zi];
    raster_t *r = NULL;
    {   // a label first when the decode has to happen
        int dt = den_ideal(z); if (dt < den_min) dt = den_min;
        bool over = kind != K_RAW && kind != K_GIF && den_over != den_min && dt >= den_over;
        raster_t *want = over ? &R[0] : &R[1];
        if (kind != K_RAW && kind != K_GIF && kind != K_JFAST && !want->px) { label(kind == K_PNG ? "Loading 0%" : "Loading..."); }
    }
    float viewW = SW / z, viewH = SH / z;   // how much of the picture the screen shows, in picture pixels
    float cxF = cx * fw, cyF = cy * fh;
    if (viewW >= fw) cxF = fw / 2.0f; else { if (cxF < viewW / 2) cxF = viewW / 2; if (cxF > fw - viewW / 2) cxF = fw - viewW / 2; }
    if (viewH >= fh) cyF = fh / 2.0f; else { if (cyF < viewH / 2) cyF = viewH / 2; if (cyF > fh - viewH / 2) cyF = fh - viewH / 2; }
    cx = cxF / fw; cy = cyF / fh;
    r = copy_for(z, cxF - viewW / 2, cyF - viewH / 2, viewW, viewH);
    if (!r) return false;
    int rxo = r->x0 / r->den, ryo = r->y0 / r->den;   // where the decoded part starts, in its own pixels
    uint16_t *screen = heap_caps_calloc((size_t)SW * SH, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!screen) return fail("Not enough memory for that picture.");
    float span = 1.0f / (z * r->den);                                // decoded pixels under one screen pixel
    int k = span > 1.02f ? (int)ceilf(span) : 1;                    // more than one: they are averaged
    int32_t step = (int32_t)(65536.0f * span);
    int32_t fx0 = (int32_t)(((cxF - viewW / 2) / r->den - rxo) * 65536.0f);
    int32_t fy0 = (int32_t)(((cyF - viewH / 2) / r->den - ryo) * 65536.0f);
    if (orient != 1) {   // a photo that was held sideways or upside down: each screen pixel is looked up through the turn
        float ox0 = cxF - viewW / 2, oy0 = cyF - viewH / 2, inv = 1.0f / z;
        for (int y = 0; y < SH; y++) {
            int oy = (int)(oy0 + y * inv);
            if (oy < 0 || oy >= fh) continue;
            uint16_t *o = screen + (size_t)y * SW;
            for (int x = 0; x < SW; x++) {
                int ox = (int)(ox0 + x * inv);
                if (ox < 0 || ox >= fw) continue;
                int rx, ry;
                orient_map(orient, ox, oy, rawW, rawH, &rx, &ry);
                rx = rx / r->den - rxo; ry = ry / r->den - ryo;
                if (rx < 0 || rx >= r->w || ry < 0 || ry >= r->h) continue;
                if (k == 1) { o[x] = r->px[(size_t)ry * r->w + rx]; continue; }
                uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
                for (int yy = 0; yy < k && ry + yy < r->h; yy++) for (int xx = 0; xx < k && rx + xx < r->w; xx++) {
                    uint16_t p = r->px[(size_t)(ry + yy) * r->w + rx + xx];
                    p = (uint16_t)((p >> 8) | (p << 8));
                    sr += (p >> 11) & 31; sg += (p >> 5) & 63; sb += p & 31; cnt++;
                }
                uint16_t v = (uint16_t)(((sr / cnt) << 11) | ((sg / cnt) << 5) | (sb / cnt));
                o[x] = (uint16_t)((v >> 8) | (v << 8));
            }
        }
    } else
    for (int y = 0; y < SH; y++) {
        int32_t sy = (fy0 + y * step) >> 16;
        if (sy < 0 || sy >= r->h) continue;
        uint16_t *o = screen + (size_t)y * SW;
        int32_t fx = fx0;
        if (k == 1) {
            const uint16_t *row = r->px + (size_t)sy * r->w;
            for (int x = 0; x < SW; x++, fx += step) { int32_t sx = fx >> 16; if (sx >= 0 && sx < r->w) o[x] = row[sx]; }
        } else {
            for (int x = 0; x < SW; x++, fx += step) {
                int32_t sx = fx >> 16;
                if (sx < 0 || sx >= r->w) continue;
                uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
                for (int yy = 0; yy < k && sy + yy < r->h; yy++) {
                    const uint16_t *row = r->px + (size_t)(sy + yy) * r->w;
                    for (int xx = 0; xx < k && sx + xx < r->w; xx++) {
                        uint16_t p = row[sx + xx];
                        p = (uint16_t)((p >> 8) | (p << 8));
                        sr += (p >> 11) & 31; sg += (p >> 5) & 63; sb += p & 31; cnt++;
                    }
                }
                uint16_t v = (uint16_t)(((sr / cnt) << 11) | ((sg / cnt) << 5) | (sb / cnt));
                o[x] = (uint16_t)((v >> 8) | (v << 8));
            }
        }
    }
    if (heart_on) imgview_draw_heart(screen, SW, SH, SW - 9 * 3 - 14, 14, 3);
    display_raw(true);
    display_draw_pixels(0, 0, SW, SH, screen);
    free(screen);
    render_end_us = esp_timer_get_time();
    render_ms = (render_end_us - t0) / 1000;
    ESP_LOGI(TAG, "shown at %.2fx from 1/%d copy, %lld ms", z, r->den, (long long)render_ms);
    return true;
}
static void zoom_to(int idx, float nx, float ny) {
    if (idx < 0) idx = 0;
    if (idx >= nz) idx = nz - 1;
    zi = idx;
    if (nx >= 0) { cx = nx; cy = ny; }
    render();
}
static void pan(int dxs, int dys) {   // in screen pixels
    float z = zs[zi];
    cx += dxs / z / fw; cy += dys / z / fh;
    render();
}
// Presses and taps that piled up while a slow load was going are not meant as new ones.
static bool piled_up(void) { return kind != K_GIF && render_ms > 150 && esp_timer_get_time() - render_end_us < 400000; }

// ---------- thumbnails ----------
// Cuts the middle of a decoded picture, turned the way the camera was held, to fill tw by th. rw and rh are the stored size of the whole picture,
// rr is a copy of it shrunk by rr.den.
static uint16_t *cover_crop(const raster_t *rr, int rw, int rh, int o, int tw, int th) {
    int dw = o >= 5 ? rh : rw, dh = o >= 5 ? rw : rh;   // the size as it is seen
    uint16_t *out = heap_caps_malloc((size_t)tw * th * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!out) return NULL;
    float cover = fmaxf((float)tw / dw, (float)th / dh);
    float ww = tw / cover, hh = th / cover;              // the part that is kept, in picture pixels
    float x0 = (dw - ww) / 2, y0 = (dh - hh) / 2;
    for (int y = 0; y < th; y++) {
        for (int x = 0; x < tw; x++) {
            // the box of seen pixels under this thumbnail pixel, turned back to stored pixels
            int ax = (int)(x0 + x / cover), ay = (int)(y0 + y / cover);
            int bx = (int)(x0 + (x + 1) / cover), by = (int)(y0 + (y + 1) / cover);
            if (bx <= ax) bx = ax + 1;
            if (by <= ay) by = ay + 1;
            int r0x, r0y, r1x, r1y;
            orient_map(o, ax, ay, rw, rh, &r0x, &r0y);
            orient_map(o, bx - 1, by - 1, rw, rh, &r1x, &r1y);
            int lx = (r0x < r1x ? r0x : r1x) / rr->den, hx = (r0x < r1x ? r1x : r0x) / rr->den;
            int ly = (r0y < r1y ? r0y : r1y) / rr->den, hy = (r0y < r1y ? r1y : r0y) / rr->den;
            uint32_t sr = 0, sg = 0, sb = 0, cnt = 0;
            for (int yy = ly; yy <= hy && yy < rr->h; yy++) for (int xx = lx; xx <= hx && xx < rr->w; xx++) {
                uint16_t p = rr->px[(size_t)yy * rr->w + xx];
                p = (uint16_t)((p >> 8) | (p << 8));
                sr += (p >> 11) & 31; sg += (p >> 5) & 63; sb += p & 31; cnt++;
            }
            uint16_t v = cnt ? (uint16_t)(((sr / cnt) << 11) | ((sg / cnt) << 5) | (sb / cnt)) : 0;
            out[(size_t)y * tw + x] = (uint16_t)((v >> 8) | (v << 8));
        }
    }
    return out;
}

static uint16_t *thumb_make(const char *path, int tw, int th) {
    if (is_open) return NULL;
    free_all();
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0) return NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    // the first part of the file is enough for a camera JPEG: it has a small preview of its own and says which way it was held
    size_t headn = (size_t)st.st_size < 131072 ? (size_t)st.st_size : 131072;
    uint8_t *head = heap_caps_malloc(headn, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!head || fread(head, 1, headn, f) != headn) { free(head); fclose(f); return NULL; }
    int o = 1;
    size_t toff = 0, tlen = 0;
    bool is_jpg = headn > 8 && head[0] == 0xFF && head[1] == 0xD8;
    if (is_jpg) exif_scan(head, headn, &o, &toff, &tlen);
    uint16_t *out = NULL;
    if (is_jpg && toff && tlen && toff + tlen <= headn) {   // the quick way
        esp_jpeg_image_cfg_t cfg = {.indata = head + toff, .indata_size = (uint32_t)tlen, .out_format = JPEG_IMAGE_FORMAT_RGB565, .out_scale = JPEG_IMAGE_SCALE_0, .flags = {.swap_color_bytes = 1}};
        esp_jpeg_image_output_t info;
        if (esp_jpeg_get_image_info(&cfg, &info) == ESP_OK && info.width > 0 && info.height > 0 && info.width <= 1024 && info.height <= 1024) {
            raster_t t = {0};
            t.px = heap_caps_malloc((size_t)info.width * info.height * 2 + 64, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (t.px) {
                cfg.outbuf = (uint8_t *)t.px; cfg.outbuf_size = (uint32_t)info.width * info.height * 2 + 64;
                int rw = info.width, rh = info.height;
                if (esp_jpeg_decode(&cfg, &info) == ESP_OK) {
                    t.w = rw; t.h = rh; t.den = 1;
                    // the preview is stored in the same turn as the picture
                    out = cover_crop(&t, rw, rh, o, tw, th);
                }
                free(t.px);
            }
        }
    }
    bool hprog = false;
    int hw = 0, hh = 0;
    if (is_jpg) for (size_t i = 2; i + 9 < headn;) {   // the size, and whether it is progressive
        if (head[i] != 0xFF) { i++; continue; }
        uint8_t m = head[i + 1];
        if (m == 0xFF) { i++; continue; }
        if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
        size_t sl = ((size_t)head[i + 2] << 8) | head[i + 3];
        if (m == 0xC2 || m == 0xC6 || m == 0xCA) hprog = true;
        if (m == 0xC0 || m == 0xC1 || m == 0xC2) { hh = (head[i + 5] << 8) | head[i + 6]; hw = (head[i + 7] << 8) | head[i + 8]; break; }
        i += 2 + sl;
    }
    free(head);
    if (out) { fclose(f); return out; }
    if (is_jpg && !hprog && hw > 0 && hh > 0) {   // no preview in it: a plain JPEG is decoded small from the card, whatever its size
        setvbuf(f, NULL, _IOFBF, 16384);
        int dw = o >= 5 ? hh : hw, dh = o >= 5 ? hw : hh;
        float cover = fmaxf((float)tw / dw, (float)th / dh);
        int den = 1;
        for (int i = 0; i < 4; i++) if (cover * DENS[i] <= 1.0f) den = DENS[i];
        uint16_t *px = NULL;
        int ow = 0, oh = 0;
        int jw = 0, jh = 0;
        jf_t *jt = jf_open_path(path, &jw, &jh);   // the part by part decoder: a thumbnail needs only block averages, it is several times quicker than the plain one
        if (jt && jw == hw && jh == hh) {
            int dn = 8;
            while (dn > 1 && cover * dn > 1.0f) dn /= 2;
            int rw = (jw / dn) * dn, rh = (jh / dn) * dn;
            px = heap_caps_malloc((size_t)(rw / dn) * (rh / dn) * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (px && jf_region(jt, dn, 0, 0, rw, rh, px)) { ow = rw / dn; oh = rh / dn; den = dn; } else { free(px); px = NULL; }
        }
        if (jt) jf_close(jt);
        if (!px) { setvbuf(f, NULL, _IOFBF, 16384); rewind(f); }
        if (px || jpeg_stream(f, NULL, 0, den, &px, &ow, &oh)) {
            raster_t rr = {.px = px, .w = ow, .h = oh, .den = den};
            out = cover_crop(&rr, hw, hh, o, tw, th);
            free(px);
        }
        fclose(f);
        return out;
    }
    // a progressive JPEG, PNG, BMP or GIF: the whole file is decoded small
    fclose(f);
    if (st.st_size > MAX_FILE) return NULL;
    src = heap_caps_malloc((size_t)st.st_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!src) return NULL;
    f = fopen(path, "rb");
    bool ok = f && fread(src, 1, (size_t)st.st_size, f) == (size_t)st.st_size;
    if (f) fclose(f);
    if (!ok) { free_all(); return NULL; }
    src_len = (uint32_t)st.st_size;
    raster_t rr = {0};
    bool general = false, progressive = false;
    fw = fh = 0;
    if (src_len > 8 && ((src[0] == 'B' && src[1] == 'M') || !memcmp(src, "GIF8", 4))) { general = true; o = 1; }
    else if (src_len > 8 && src[0] == 0xFF && src[1] == 0xD8) {
        kind = K_JPEG;
        for (uint32_t i = 2; i + 9 < src_len;) {
            if (src[i] != 0xFF) { i++; continue; }
            uint8_t m = src[i + 1];
            if (m == 0xFF) { i++; continue; }
            if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
            uint32_t sl = ((uint32_t)src[i + 2] << 8) | src[i + 3];
            if (m == 0xC2 || m == 0xC6 || m == 0xCA) progressive = true;
            if (m == 0xC0 || m == 0xC1 || m == 0xC2) { fh = (src[i + 5] << 8) | src[i + 6]; fw = (src[i + 7] << 8) | src[i + 8]; break; }
            i += 2 + sl;
        }
        if (fw < 1 || fh < 1) { free_all(); return NULL; }
    } else {
        o = 1;
        png_t p;
        if (!png_header(src, src_len, &p) || p.interlace) { free_all(); return NULL; }
        if (p.depth != 1 && p.depth != 2 && p.depth != 4 && p.depth != 8 && p.depth != 16) { free_all(); return NULL; }
        kind = K_PNG; fw = (int)p.w; fh = (int)p.h;
    }
    if (general) {
        if (!open_general(3 * 1024 * 1024, false)) { free_all(); return NULL; }   // BMP and GIF are small, the one that is too big gets no thumbnail
        rr = R[1]; R[1].px = NULL;
        rr.den = 1;
    } else if (progressive) {
        int ow = 0, oh = 0, w = 0, h = 0;
        char e[64];
        rr.px = jpegdc_decode(src, src_len, &ow, &oh, &w, &h, e, sizeof e);
        if (!rr.px) { free_all(); return NULL; }
        rr.w = ow; rr.h = oh; rr.den = 8; fw = w; fh = h;
    } else {
        int dw = o >= 5 ? fh : fw, dh = o >= 5 ? fw : fh;
        float cover = fmaxf((float)tw / dw, (float)th / dh);
        int den = 1;
        for (int i = 0; i < 6; i++) if (cover * DENS[i] <= 1.0f && !(kind == K_JPEG && DENS[i] > 8)) den = DENS[i];
        if (!decode_into(&rr, den)) { free_all(); return NULL; }
    }
    out = cover_crop(&rr, fw, fh, o, tw, th);
    free(rr.px);
    free_all();
    return out;
}

// ---------- the public side ----------
void imgview_set_heart(bool on) { heart_on = on; if (is_open) render(); }
void imgview_close(void) { free_all(); display_raw(false); is_open = false; }
bool imgview_active(void) { return is_open; }

// The last part of opening: the zoom steps, the first picture on screen, and a second try with the general decoder when the quick one cannot read it.
static bool finish_open(size_t budget) {
    apply_orient();
    build_steps(budget);
    cx = cy = 0.5f;
    if (keep_view) {   // flipped from another picture: the same zoom and place
        if (keep_zi > 0) { int best = 0; for (int i = 1; i < nz; i++) if (fabsf(logf(zs[i] / keep_z)) < fabsf(logf(zs[best] / keep_z))) best = i; zi = best; }
        cx = keep_cx; cy = keep_cy;
    }
    if (!render()) {
        if (kind == K_JFAST) {   // the part by part decoder could not do this one: the plain one is tried
            { pc_t *dead = cur; free_rasters(); jfast = NULL; cur = NULL; if (dead) { xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY); pc_drop(dead); xSemaphoreGiveRecursive(pc_lock); } }
            kind = K_JPEG; fw = rawW; fh = rawH;
            apply_orient(); build_steps(budget); cx = cy = 0.5f;
            if (render()) { is_open = true; return true; }
        }
        if (kind == K_JPEG && !src && jfile) {   // read from the card so far: for the second try it has to be in memory
            fseek(jfile, 0, SEEK_END);
            long n = ftell(jfile);
            rewind(jfile);
            if (n > 0 && n <= MAX_FILE && (src = heap_caps_malloc((size_t)n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT)) != NULL) {
                if (fread(src, 1, (size_t)n, jfile) == (size_t)n) src_len = (uint32_t)n; else { free(src); src = NULL; }
            }
            fclose(jfile); jfile = NULL;
        }
        if (kind == K_JPEG && src) {   // the quick decoder could not do this one, the general one is tried
            free_rasters();
            if (open_general(budget, false)) { apply_orient(); build_steps(budget); cx = cy = 0.5f; if (render()) { is_open = true; return true; } }
        }
        free_all(); display_raw(false);
        return false;
    }
    is_open = true;
    return true;
}

bool imgview_open(uint8_t *data, uint32_t len) {
    free_all();
    err_text[0] = 0;
    is_open = false;
    src = data; src_len = len;
    orient = 1; heart_on = false;
    if (len > 8 && data[0] == 0xFF && data[1] == 0xD8) { size_t to, tl; exif_scan(data, len < 262144 ? len : 262144, &orient, &to, &tl); }
    bool progressive = false;
    size_t freeb = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
    size_t budget = freeb > 1500000 ? freeb - 1500000 : 0;   // room is kept for the screen copy and the decoder
    if (budget > 6 * 1024 * 1024) budget = 6 * 1024 * 1024;
    label("Loading...");
    if (len > 8 && !memcmp(data, "GIF8", 4)) {   // a GIF is played frame by frame
        int gw = 0, gh = 0, dl = 100;
        gifd = gif_open(data, len, &gw, &gh);
        if (!gifd || !gif_next(gifd, &dl)) { free_all(); display_raw(false); fail("That GIF could not be read."); return false; }
        kind = K_GIF; fw = gw; fh = gh; raw_den = 1;
        free_rasters();
        R[1].px = gif_canvas(gifd); R[1].w = gw; R[1].h = gh; R[1].den = 1; R[1].x0 = R[1].y0 = 0; R[1].shared = true;
        gif_delay = dl;
        gif_animated = gif_playing = gif_more(gifd);   // a still GIF is not played
        gif_next_us = esp_timer_get_time() + (int64_t)(dl * 1000 / GIF_SPEEDS[gif_speed]);
    } else if (len > 8 && data[0] == 'B' && data[1] == 'M') {   // BMP
        if (!open_general(budget, false)) { free_all(); display_raw(false); return false; }
    } else if (len > 8 && data[0] == 0xFF && data[1] == 0xD8) {
        kind = K_JPEG;
        fw = fh = 0;
        for (uint32_t i = 2; i + 9 < len;) {   // the size, and whether it is progressive
            if (data[i] != 0xFF) { i++; continue; }
            uint8_t m = data[i + 1];
            if (m == 0xFF) { i++; continue; }
            if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
            uint32_t sl = ((uint32_t)data[i + 2] << 8) | data[i + 3];
            if (m == 0xC2 || m == 0xC6 || m == 0xCA) progressive = true;
            if (m == 0xC0 || m == 0xC1 || m == 0xC2) { fh = (data[i + 5] << 8) | data[i + 6]; fw = (data[i + 7] << 8) | data[i + 8]; break; }
            i += 2 + sl;
        }
        ESP_LOGI(TAG, "JPEG %dx%d%s, file %u bytes, free block %u, budget %u", fw, fh, progressive ? " progressive" : "", (unsigned)len, (unsigned)freeb, (unsigned)budget);
        if (fw < 1 || fh < 1) { free_all(); display_raw(false); fail("That JPEG could not be read."); return false; }
        if (progressive) {
            bool ok = (size_t)fw * fh * 8 <= budget ? open_general(budget, true) : open_dc();   // whole when it fits, the one eighth copy when it does not
            if (!ok) { free_all(); display_raw(false); return false; }
        }
    } else {
        png_t p;
        if (!png_header(data, len, &p)) { free_all(); display_raw(false); fail("That is not a JPEG, PNG, BMP or GIF picture."); return false; }
        if (p.interlace) { free_all(); display_raw(false); fail("Interlaced PNG is not supported yet."); return false; }
        if (p.depth != 1 && p.depth != 2 && p.depth != 4 && p.depth != 8 && p.depth != 16) { free_all(); display_raw(false); fail("That PNG type is not supported."); return false; }
        kind = K_PNG; fw = (int)p.w; fh = (int)p.h;
        ESP_LOGI(TAG, "PNG %dx%d, file %u bytes, free block %u, budget %u", fw, fh, (unsigned)len, (unsigned)freeb, (unsigned)budget);
    }
    return finish_open(budget);
}

static bool imgview_file_inner(const char *path) {
    label("Loading...");   // at once, before any of the slow work, so a key press always gets an answer
    struct stat st;
    if (stat(path, &st) != 0 || st.st_size <= 0) { fail("That file could not be found."); return false; }
    FILE *f = fopen(path, "rb");
    if (!f) { fail("That file could not be read."); return false; }
    // a baseline JPEG is decoded from the card as it is read, so it can be as big as the camera makes it
    uint8_t *head = heap_caps_malloc(131072, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    size_t hn = head ? fread(head, 1, 131072, f) : 0;
    if (hn > 8 && head[0] == 0xFF && head[1] == 0xD8) {
        bool prog = false;
        int w = 0, h = 0;
        for (size_t i = 2; i + 9 < hn;) {
            if (head[i] != 0xFF) { i++; continue; }
            uint8_t m = head[i + 1];
            if (m == 0xFF) { i++; continue; }
            if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
            size_t sl = ((size_t)head[i + 2] << 8) | head[i + 3];
            if (m == 0xC2 || m == 0xC6 || m == 0xCA) prog = true;
            if (m == 0xC0 || m == 0xC1 || m == 0xC2) { h = (head[i + 5] << 8) | head[i + 6]; w = (head[i + 7] << 8) | head[i + 8]; break; }
            i += 2 + sl;
        }
        if (!prog && w > 0 && h > 0) {
            free_all();
            err_text[0] = 0;
            is_open = false;
            orient = 1; heart_on = false;
            size_t to, tl;
            exif_scan(head, hn, &orient, &to, &tl);
            free(head);
            setvbuf(f, NULL, _IOFBF, 16384);
            jfile = f; kind = K_JPEG; fw = w; fh = h;
            if ((long)w * h > 2000000L) {   // a big picture is decoded by part, only what is on screen is turned into pixels
                pc_t *e = pc_get(path);
                if (e && e->w == w && e->h == h) { cur = e; jfast = e->jf; kind = K_JFAST; orient = e->orient; }
            }
            size_t freeb = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM);
            size_t budget = freeb > 1500000 ? freeb - 1500000 : 0;
            if (budget > 6 * 1024 * 1024) budget = 6 * 1024 * 1024;
            ESP_LOGI(TAG, "JPEG %dx%d from the card, file %ld bytes, free block %u, budget %u", w, h, (long)st.st_size, (unsigned)freeb, (unsigned)budget);
            label("Loading...");
            return finish_open(budget);
        }
    }
    free(head);
    fclose(f);
    if (st.st_size > MAX_FILE) { fail("That picture file is over 6 MB, and only plain JPEG files can be bigger."); return false; }
    uint8_t *d = heap_caps_malloc((size_t)st.st_size, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!d) { fail("Not enough memory for that picture."); return false; }
    f = fopen(path, "rb");
    bool ok = f && fread(d, 1, (size_t)st.st_size, f) == (size_t)st.st_size;
    if (f) fclose(f);
    if (!ok) { free(d); fail("That file could not be read."); return false; }
    return imgview_open(d, (uint32_t)st.st_size);
}

bool imgview_file(const char *path) {
    last_fg_us = esp_timer_get_time();
    jf_set_fg_flag(&fg_busy);
    ui_busy = 1; fg_busy = 1;   // work for other pictures stops while this one opens
    free_all(); is_open = false;   // release the old frame before allocating for the next one
    pc_init();
    pc_trim_win();
    make_room(FG_RESERVE);   // cached history gives way before a slideshow/browse step allocates
    bool ok = imgview_file_inner(path);
    ui_busy = 0; fg_busy = ref_busy;
    return ok;
}

iv_action_t imgview_key(uint16_t code) {
    last_fg_us = esp_timer_get_time();
    bool close_key = !(code == HID_ENTER || code == HID_EQUALS || code == HID_MINUS || code == HID_RIGHT || code == HID_LEFT || code == HID_UP || code == HID_DOWN || code == HID_SPACE);
    if (code == HID_SPACE) return IV_HEART;   // Space hearts the picture, the caller keeps the list of favorites
    if (!close_key && piled_up()) return IV_NONE;
    if (code == HID_ENTER) zoom_to((zi + 1) % nz, -1, -1);                         // each Enter zooms in one step, after the last it shows the whole picture again
    else if (code == HID_EQUALS) zoom_to(zi + 1, -1, -1);                          // plus: one step in
    else if (code == HID_MINUS) zoom_to(zi - 1, -1, -1);                           // minus: one step out
    else if (zi > 0 && (code == HID_RIGHT || code == HID_LEFT || code == HID_UP || code == HID_DOWN))   // zoomed in: the arrows move the view
        pan(code == HID_RIGHT ? SW / 3 : code == HID_LEFT ? -SW / 3 : 0, code == HID_DOWN ? SH / 3 : code == HID_UP ? -SH / 3 : 0);
    else if (code == HID_RIGHT || code == HID_DOWN) return IV_NEXT;   // the whole picture is showing: the next picture
    else if (code == HID_LEFT || code == HID_UP) return IV_PREV;
    else return IV_CLOSE;
    return IV_NONE;
}

static bool tap_out;   // set by imgview_touch2 when Ctrl is down: a tap zooms out
iv_action_t imgview_touch(touch_event_t te) {
    last_fg_us = esp_timer_get_time();
    static int ix, iy;
    static float cx0, cy0;          // where the view was when the finger came down
    static int64_t it0;
    static bool moved, pending;
    int64_t tn = esp_timer_get_time();
    if (te.type == TOUCH_DOWN) { ix = te.x; iy = te.y; cx0 = cx; cy0 = cy; it0 = tn; moved = false; pending = false; }
    else if (te.type == TOUCH_MOVE) {
        if (abs(te.x - ix) > 14 || abs(te.y - iy) > 14) moved = true;
        if (moved && zi > 0) {   // the picture stays under the finger, however many moves were skipped while a redraw ran
            float z = zs[zi];
            cx = cx0 - (te.x - ix) / z / fw;
            cy = cy0 - (te.y - iy) / z / fh;
            if (esp_timer_get_time() - render_end_us > 40000) { render(); pending = false; } else pending = true;
        }
    } else if (te.type == TOUCH_UP && moved && pending) { render(); pending = false; }
    else if (te.type == TOUCH_UP && !moved) {
        if (tn - it0 > 700000) return IV_CLOSE;   // holding a finger down closes the picture
        if (piled_up()) return IV_NONE;
        if (tap_out) zoom_to(zi > 0 ? zi - 1 : 0, -1, -1);   // Ctrl and a tap: one step out
        else if (zi + 1 < nz) {   // a tap zooms in one step on the spot touched
            float z = zs[zi];
            float px = cx * fw + (ix - SW / 2) / z, py = cy * fh + (iy - SH / 2) / z;
            zoom_to(zi + 1, px / fw, py / fh);
        } else zoom_to(0, 0.5f, 0.5f);   // after the last step it starts over with the whole picture
    }
    return IV_NONE;
}

static bool stashed;   // a view put aside by imgview_stash, to be used by the next imgview_switch
void imgview_stash(void) { if (is_open) { keep_z = zs[zi]; keep_cx = cx; keep_cy = cy; keep_zi = zi; stashed = true; } }
bool imgview_switch(const char *path) {
    if (is_open) imgview_stash();
    keep_view = stashed;
    stashed = false;
    bool ok = imgview_file(path);
    keep_view = false;
    return ok;
}

void imgview_forget(const char *path) {
    pc_init();
    xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
    pc_t *e = pc_find(path);
    if (e && e->state == 2 && !e->making && e != cur) pc_drop(e);
    xSemaphoreGiveRecursive(pc_lock);
}

void imgview_note(const char *t) { label(t); }
void imgview_redraw(void) { if (is_open) render(); }
bool imgview_animating(void) { return is_open && kind == K_GIF && gif_playing; }
// Called often while a picture is open. Shows the next frame of an animation when it is time. True when the screen changed.
bool imgview_tick(void) {
    if (is_open && kind == K_JFAST) {   // a sharper part was finished by the task: draw it
        bool ready;
        xSemaphoreTakeRecursive(pc_lock, portMAX_DELAY);
        ready = RF.px && RF.pe == cur;
        xSemaphoreGiveRecursive(pc_lock);
        if (ready) { render(); return true; }
    }
    if (!is_open || kind != K_GIF || !gif_playing) return false;
    int64_t now = esp_timer_get_time();
    if (now < gif_next_us) return false;
    int dl = gif_delay;
    if (!gif_next(gifd, &dl)) return false;
    gif_delay = dl;
    render();
    int64_t step = (int64_t)(dl * 1000 / GIF_SPEEDS[gif_speed]);
    gif_next_us += step;
    if (gif_next_us < esp_timer_get_time() - 1000000) gif_next_us = esp_timer_get_time() + step;   // far behind: do not rush to catch up
    return true;
}
static void gif_show(int idx) {   // a frame by number, the animation stops there
    int dl = 100;
    if (idx < 0) { int t = gif_total(gifd); idx = t > 0 ? t - 1 : 0; }
    if (!gif_seek(gifd, idx, &dl)) return;
    gif_playing = false;
    render();
    char b[24];
    snprintf(b, sizeof b, "%d", gif_frame_no(gifd));
    imgview_note(b);
}

// Keys where the arrows flip through pictures. Ctrl and an arrow moves the view, Alt and Up or Down zooms, Ctrl and Backspace asks to delete.
iv_action_t imgview_key2(uint16_t code, bool ctrl, bool alt) {
    bool arrow = code == HID_RIGHT || code == HID_LEFT || code == HID_UP || code == HID_DOWN;
    if (kind == K_GIF) {   // for an animation: Space plays and pauses, Ctrl and Up or Down change the speed, Ctrl and Left or Right go a frame
        if (code == HID_SPACE) {
            if (gif_animated) { gif_playing = !gif_playing; if (gif_playing) gif_next_us = esp_timer_get_time(); imgview_note(gif_playing ? ">" : "||"); }
            return IV_NONE;
        }
        if (ctrl && (code == HID_UP || code == HID_DOWN)) {
            if (code == HID_UP && gif_speed < 4) gif_speed++;
            if (code == HID_DOWN && gif_speed > 0) gif_speed--;
            char b[16];
            snprintf(b, sizeof b, GIF_SPEEDS[gif_speed] < 1.0f ? "x%.2f" : "x%.0f", GIF_SPEEDS[gif_speed]);
            imgview_note(b);
            return IV_NONE;
        }
        if (ctrl && (code == HID_LEFT || code == HID_RIGHT)) {
            int cur = gif_frame_no(gifd) - 1;
            gif_show(code == HID_RIGHT ? cur + 1 : cur - 1);
            return IV_NONE;
        }
    }
    if (code == HID_SPACE) return IV_HEART;
    if (ctrl && code == 42) return IV_DELETE;   // Ctrl and Backspace
    if (code == 42) return IV_CLOSE;
    if (alt && (code == HID_UP || code == HID_DOWN)) { if (piled_up()) return IV_NONE; zoom_to(zi + (code == HID_UP ? 1 : -1), -1, -1); return IV_NONE; }
    if (ctrl && arrow) {
        if (zi > 0 && !piled_up()) { pan(code == HID_RIGHT ? SW / 2 : code == HID_LEFT ? -SW / 2 : 0, code == HID_DOWN ? SH / 2 : code == HID_UP ? -SH / 2 : 0); }
        return IV_NONE;
    }
    if (arrow) return (code == HID_RIGHT || code == HID_DOWN) ? IV_NEXT : IV_PREV;
    return imgview_key(code);
}

iv_action_t imgview_touch2(touch_event_t te, bool ctrl) {
    static bool was_ctrl;
    if (te.type == TOUCH_DOWN) was_ctrl = ctrl;
    tap_out = was_ctrl;
    iv_action_t a = imgview_touch(te);
    tap_out = false;
    return a;
}

// The little thumbnails are kept on the card too, one small file each, so they are made once.
static uint32_t file_key(const char *path) {
    uint32_t k = 2166136261u;
    for (const char *c = path; *c; c++) k = (k ^ (uint8_t)*c) * 16777619u;
    struct stat st;
    if (stat(path, &st) == 0) { k = (k ^ (uint32_t)st.st_size) * 16777619u; k = (k ^ (uint32_t)st.st_mtime) * 16777619u; }
    return k;
}
uint16_t *imgview_thumb(const char *path, int tw, int th) {
    uint32_t key = file_key(path);
    size_t n = (size_t)tw * th;
    bool keep = quick_for(path);
    if (keep) {
        cio_t *f = cio_ropen(path, key, 'b');
        if (f) {
            uint32_t hd[2];
            uint16_t *px = heap_caps_malloc(n * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            bool ok = px && cio_fread(hd, 4, 2, f) == 2 && hd[0] == (((uint32_t)tw << 16) | (uint32_t)th) && hd[1] == key && cio_fread(px, 2, n, f) == n;
            cio_rclose(f);
            if (ok) return px;
            free(px);
        }
    }
    uint16_t *px = thumb_make(path, tw, th);
    if (px && keep && cache_room(n * 2 + 8)) {
        cio_t *f = cio_wopen(path, key, 'b');
        if (f) {
            uint32_t hd[2] = {((uint32_t)tw << 16) | (uint32_t)th, key};
            bool ok = cio_fwrite(hd, 4, 2, f) == 2 && cio_fwrite(px, 2, n, f) == n;
            if (!cio_wclose(f, ok)) cache_failed();
        }
    }
    return px;
}

// ---------- the picture cache on the card ----------
// How much the quick copies and thumbnails in the hidden .cache folder take. A big folder can take a while to count, so counting stops after
// about half a second and says it was not finished. Copies inside the vault are not counted.
size_t imgview_cache_bytes(bool *complete) {
    size_t total = 0;
    bool done = true;
    DIR *d = opendir(QDIR);
    if (d) {
        int64_t t0 = esp_timer_get_time();
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.') continue;
            char p[96];
            struct stat st;
            snprintf(p, sizeof p, QDIR "/%.60s", de->d_name);
            if (stat(p, &st) == 0) total += (size_t)st.st_size;
            if (esp_timer_get_time() - t0 > 500000) { done = false; break; }
        }
        closedir(d);
    }
    if (complete) *complete = done;
    return total;
}
// Takes away every quick copy and thumbnail on the card and what is held for other pictures in memory. They are made again when pictures are looked at.
int imgview_cache_purge(size_t *freed) {
    imgview_cache_free();
    int n = 0;
    size_t bytes = 0;
    DIR *d = opendir(QDIR);
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) != NULL) {
            if (de->d_name[0] == '.') continue;
            char p[96];
            struct stat st;
            snprintf(p, sizeof p, QDIR "/%.60s", de->d_name);
            if (stat(p, &st) == 0) bytes += (size_t)st.st_size;
            if (remove(p) == 0) n++;
        }
        closedir(d);
    }
    room_left = -1;   // the space on the card is looked at again
    if (freed) *freed = bytes;
    return n;
}
