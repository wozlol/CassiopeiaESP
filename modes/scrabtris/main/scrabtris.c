// Scrabtris, a slow falling-block game for the cyberdeck. Pieces are 1 to 6 blocks, every block carries a letter,
// words from the Scrabble style word list clear like lines do, and the whole game sits in a landscape that is made
// new each level: a climate, a season, a moon in a different phase, a sky that slowly turns through dawn, day, dusk and night.
// The rules run in their own task at 100 times a second so keys answer at once. The picture is drawn as pixels, and only the
// parts that changed are sent to the screen. The scenery is drawn into a cache a little at a time, so it never slows the play.
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "a11_font.h"

#ifndef HOST
#include "a11_keys.h"
#include "app_switch.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "launcher_guard.h"
#include "settings.h"
static const char *TAG = "scrabtris";
extern const uint8_t words_start[] asm("_binary_words_bin_start");
static SemaphoreHandle_t gmx;
#define LOCK() xSemaphoreTake(gmx, portMAX_DELAY)
#define UNLOCK() xSemaphoreGive(gmx)
#else
static int32_t settings_get(const char *k, int32_t d) { (void)k; return d; }
static void settings_set(const char *k, int32_t v) { (void)k; (void)v; }
#define LOCK()
#define UNLOCK()
#endif

#define SW 480
#define SH 320
#define BH 16               // rows per band
#define NBANDS (SH / BH)
#define CELL 20
#define BROWS 15
#define MAXW 14
#define MINW 4
#define BOARD_Y0 14
#define PI_F 3.14159265f
#define LOCK_DELAY 0.5f
#define SOFT_DROP 0.075f
#define DAS_DELAY 0.16f
#define ARR_RATE 0.05f
#define NHUE 16
#define NSTARS 130
#define NFLY 3
#define NPART 240
#define NCLOUD 5
#define NWX 12

// HID usages used by the game
#define K_X 27
#define K_Z 29
#define K_P 19
#define K_ENTER 40
#define K_ESC 41
#define K_SPACE 44
#define K_RIGHT 79
#define K_LEFT 80
#define K_DOWN 81
#define K_UP 82

// ---------- small helpers
static uint32_t rng = 2463534242u;
static inline uint32_t rnd32(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static inline float frand(void) { return (rnd32() & 0xFFFFFF) / 16777216.0f; }
static inline float frange(float a, float b) { return a + (b - a) * frand(); }
static inline int irange(int a, int b) { return a + (int)(rnd32() % (uint32_t)(b - a + 1)); }
static inline float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static inline float smooth01(float t) { t = clampf(t, 0, 1); return t * t * (3 - 2 * t); }

static uint32_t hash2(uint32_t a, uint32_t b) {
    uint32_t h = a * 374761393u + b * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
static float lat(int i, uint32_t seed) { return (hash2((uint32_t)i, seed) & 0xFFFF) / 32767.5f - 1.0f; }
static float vnoise(float x, uint32_t seed) {
    int i = (int)floorf(x);
    float f = smooth01(x - i);
    return lat(i, seed) * (1 - f) + lat(i + 1, seed) * f;
}
static float vnoise2(float x, float y, uint32_t seed) {
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float fx = smooth01(x - ix), fy = smooth01(y - iy);
    float a = lat(ix + iy * 57, seed), b = lat(ix + 1 + iy * 57, seed), c = lat(ix + (iy + 1) * 57, seed), d = lat(ix + 1 + (iy + 1) * 57, seed);
    return lerpf(lerpf(a, b, fx), lerpf(c, d, fx), fy);
}
static float fbm(float x, int oct, float gain, uint32_t seed, bool ridged) {
    float s = 0, a = 1, n = 0;
    for (int o = 0; o < oct; o++) {
        float v = vnoise(x, seed + (uint32_t)o * 131u);
        if (ridged) v = 1 - 2 * fabsf(v);
        s += v * a; n += a; a *= gain; x *= 2.03f;
    }
    return s / n;
}

// ---------- pixels
static inline uint16_t rgb(int r, int g, int b) {
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}
static inline uint16_t blend565(uint16_t d, uint16_t s, int a) {   // a is 0 to 32, 32 is all s
    uint32_t dd = (d | ((uint32_t)d << 16)) & 0x07E0F81Fu, ss = (s | ((uint32_t)s << 16)) & 0x07E0F81Fu;
    uint32_t r = ((((ss - dd) * (uint32_t)a) >> 5) + dd) & 0x07E0F81Fu;
    return (uint16_t)(r | (r >> 16));
}
static inline uint16_t add565(uint16_t d, int r, int g, int b) {   // adds light, r g b are 0 to 255
    int R = (d >> 11) + (r >> 3), G = ((d >> 5) & 63) + (g >> 2), B = (d & 31) + (b >> 3);
    if (R > 31) R = 31;
    if (G > 63) G = 63;
    if (B > 31) B = 31;
    return (uint16_t)((R << 11) | (G << 5) | B);
}
static const uint8_t BAYER[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
static inline uint16_t rgb_dither(int r, int g, int b, int t) {
    int R = (r + (t >> 1)) >> 3, G = (g + (t >> 2)) >> 2, B = (b + (t >> 1)) >> 3;
    if (R > 31) R = 31;
    if (G > 63) G = 63;
    if (B > 31) B = 31;
    return (uint16_t)((R << 11) | (G << 5) | B);
}

// ---------- the band being drawn, and the part of it that is wanted
static uint16_t *bb;
static int band_y0, band_y1;
static int clip_x0 = 0, clip_x1 = SW;
#define PIX(x, y) bb[((y) - band_y0) * SW + (x)]
static inline bool in_clip(int x) { return x >= clip_x0 && x < clip_x1; }

static void draw_glyph(const a11_font_t *f, int cp, int x, int y, uint16_t col, int a) {
    if (x + f->w <= clip_x0 || x >= clip_x1) return;
    const uint8_t *g = a11_font_glyph(f, (uint16_t)cp);
    if (!g) return;
    for (int r = 0; r < f->h; r++) {
        int yy = y + r;
        if (yy < band_y0 || yy >= band_y1) continue;
        const uint8_t *row = g + r * f->row_bytes;
        for (int c = 0; c < f->w; c++) {
            if (!(row[c >> 3] & (0x80 >> (c & 7)))) continue;
            int xx = x + c;
            if (!in_clip(xx)) continue;
            uint16_t *p = &PIX(xx, yy);
            *p = a >= 32 ? col : blend565(*p, col, a);
        }
    }
}
static int text_w(const a11_font_t *f, const char *s) { return (int)strlen(s) * f->w; }
static void draw_text(const a11_font_t *f, int x, int y, const char *s, uint16_t col, int a) {
    if (y + f->h <= band_y0 || y >= band_y1) return;
    for (int i = 0; s[i]; i++) draw_glyph(f, (unsigned char)s[i], x + i * f->w, y, col, a);
}
static void draw_text_center(const a11_font_t *f, int cx, int y, const char *s, uint16_t col, int a) { draw_text(f, cx - text_w(f, s) / 2, y, s, col, a); }
// Text with a dark edge so it reads on cloth and on sky.
static void draw_text_sh(const a11_font_t *f, int x, int y, const char *s, uint16_t col, int a) {
    draw_text(f, x + 1, y + 1, s, 0, a * 22 / 32);
    draw_text(f, x, y, s, col, a);
}
static void draw_text_center_sh(const a11_font_t *f, int cx, int y, const char *s, uint16_t col, int a) { draw_text_sh(f, cx - text_w(f, s) / 2, y, s, col, a); }
static void shade_rect(int x, int y, int w, int h, uint16_t col, int a) {   // a is 0 to 32
    int xa = x < clip_x0 ? clip_x0 : x, xb = x + w > clip_x1 ? clip_x1 : x + w;
    for (int yy = y < band_y0 ? band_y0 : y; yy < y + h && yy < band_y1; yy++)
        for (int xx = xa; xx < xb; xx++) { uint16_t *p = &PIX(xx, yy); *p = blend565(*p, col, a); }
}

// ---------- the word list, packed by tools/gen_words.py
static uint32_t dict_cnt[9];
static const uint8_t *dict_tab[9];
static void dict_init(const uint8_t *b) {
    uint32_t off = 24;
    for (int n = 3; n <= 8; n++) {
        const uint8_t *q = b + 4 * (n - 3);
        dict_cnt[n] = q[0] | (q[1] << 8) | (q[2] << 16) | ((uint32_t)q[3] << 24);
        dict_tab[n] = b + off;
        off += dict_cnt[n] * 5;
    }
}
static inline uint64_t dict_rec(int n, uint32_t i) {
    const uint8_t *p = dict_tab[n] + (size_t)i * 5;
    return ((uint64_t)p[0] << 32) | ((uint64_t)p[1] << 24) | ((uint64_t)p[2] << 16) | ((uint64_t)p[3] << 8) | p[4];
}
static bool is_word(const uint8_t *letters, int n) {   // letters are 'A' to 'Z'
    if (n < 3 || n > 8 || !dict_cnt[n]) return false;
    uint64_t key = 0;
    for (int i = 0; i < n; i++) key = (key << 5) | (uint64_t)(letters[i] - 'A' + 1);
    int32_t lo = 0, hi = (int32_t)dict_cnt[n] - 1;
    while (lo <= hi) {
        int32_t mid = (lo + hi) / 2;
        uint64_t v = dict_rec(n, (uint32_t)mid);
        if (v == key) return true;
        if (v < key) lo = mid + 1; else hi = mid - 1;
    }
    return false;
}
static bool random_word(int n, uint8_t *out) {
    if (n < 3 || n > 8 || !dict_cnt[n]) return false;
    uint64_t v = dict_rec(n, rnd32() % dict_cnt[n]);
    for (int i = 0; i < n; i++) out[i] = (uint8_t)('A' + ((v >> (5 * (n - 1 - i))) & 31) - 1);
    return true;
}
static const uint8_t LETTER_W[26] = {9, 2, 2, 4, 12, 2, 3, 2, 9, 1, 1, 4, 2, 6, 8, 2, 1, 6, 4, 6, 4, 2, 2, 1, 2, 1};   // Scrabble tile counts
static uint8_t pick_letter(void) {
    int t = irange(0, 97), i = 0;
    for (; i < 26; i++) { t -= LETTER_W[i]; if (t < 0) break; }
    return (uint8_t)('A' + (i > 25 ? 4 : i));
}

// ---------- pieces: every one sided shape of 1 to 6 blocks, each with its four turns
typedef struct { int8_t x, y; } Pt;
typedef struct { uint8_t n; Pt c[4][6]; uint8_t w[4], h[4]; } Shape;
static Pt fixed_sh[7][220][6];
static int nfixed[7];
static Shape shapes[96];
static int nshapes;
static int by_size[7][64], nby[7];

static void norm_sort(Pt *s, int n) {
    int mx = 99, my = 99;
    for (int i = 0; i < n; i++) { if (s[i].x < mx) mx = s[i].x; if (s[i].y < my) my = s[i].y; }
    for (int i = 0; i < n; i++) { s[i].x = (int8_t)(s[i].x - mx); s[i].y = (int8_t)(s[i].y - my); }
    for (int i = 1; i < n; i++) {
        Pt k = s[i];
        int j = i - 1;
        while (j >= 0 && (s[j].y > k.y || (s[j].y == k.y && s[j].x > k.x))) { s[j + 1] = s[j]; j--; }
        s[j + 1] = k;
    }
}
static void shapes_init(void) {
    fixed_sh[1][0][0] = (Pt){0, 0};
    nfixed[1] = 1;
    static const int8_t D[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int n = 2; n <= 6; n++) {
        for (int s = 0; s < nfixed[n - 1]; s++) {
            for (int i = 0; i < n - 1; i++) {
                for (int d = 0; d < 4; d++) {
                    Pt p = {(int8_t)(fixed_sh[n - 1][s][i].x + D[d][0]), (int8_t)(fixed_sh[n - 1][s][i].y + D[d][1])};
                    bool in = false;
                    for (int k = 0; k < n - 1; k++) if (fixed_sh[n - 1][s][k].x == p.x && fixed_sh[n - 1][s][k].y == p.y) in = true;
                    if (in) continue;
                    Pt t[6];
                    memcpy(t, fixed_sh[n - 1][s], sizeof(Pt) * (n - 1));
                    t[n - 1] = p;
                    norm_sort(t, n);
                    bool dup = false;
                    for (int k = 0; k < nfixed[n] && !dup; k++) dup = memcmp(fixed_sh[n][k], t, sizeof(Pt) * n) == 0;
                    if (!dup && nfixed[n] < 220) memcpy(fixed_sh[n][nfixed[n]++], t, sizeof(Pt) * n);
                }
            }
        }
    }
    nshapes = 0;
    for (int n = 1; n <= 6; n++) {
        for (int s = 0; s < nfixed[n]; s++) {
            Pt cur[6];
            memcpy(cur, fixed_sh[n][s], sizeof(Pt) * n);
            bool keep = true;
            for (int r = 0; r < 3 && keep; r++) {
                for (int i = 0; i < n; i++) { Pt q = cur[i]; cur[i].x = (int8_t)-q.y; cur[i].y = q.x; }
                Pt t[6];
                memcpy(t, cur, sizeof t);
                norm_sort(t, n);
                if (memcmp(t, fixed_sh[n][s], sizeof(Pt) * n) < 0) keep = false;
            }
            if (!keep) continue;
            Shape *sh = &shapes[nshapes];
            sh->n = (uint8_t)n;
            memcpy(sh->c[0], fixed_sh[n][s], sizeof(Pt) * n);
            for (int r = 1; r < 4; r++) {   // the same block keeps its index through every turn, so its letter turns with it
                for (int i = 0; i < n; i++) { Pt q = sh->c[r - 1][i]; sh->c[r][i].x = (int8_t)-q.y; sh->c[r][i].y = q.x; }
                int mx = 99, my = 99;
                for (int i = 0; i < n; i++) { if (sh->c[r][i].x < mx) mx = sh->c[r][i].x; if (sh->c[r][i].y < my) my = sh->c[r][i].y; }
                for (int i = 0; i < n; i++) { sh->c[r][i].x = (int8_t)(sh->c[r][i].x - mx); sh->c[r][i].y = (int8_t)(sh->c[r][i].y - my); }
            }
            for (int r = 0; r < 4; r++) {
                int w = 0, h = 0;
                for (int i = 0; i < n; i++) { if (sh->c[r][i].x + 1 > w) w = sh->c[r][i].x + 1; if (sh->c[r][i].y + 1 > h) h = sh->c[r][i].y + 1; }
                sh->w[r] = (uint8_t)w; sh->h[r] = (uint8_t)h;
            }
            by_size[n][nby[n]++] = nshapes;
            nshapes++;
        }
    }
}

typedef struct { uint8_t shape, rot; int8_t px, py; uint8_t letters[6]; uint8_t hue; bool bomb; } Piece;
typedef struct { uint8_t ch, hue; float off, vel, flash; } Cell;

// ---------- game state, owned by the rules task
enum { ST_TITLE, ST_PLAY, ST_PAUSE, ST_OVER, ST_MENU };
enum { PH_DROP, PH_FLASH, PH_SETTLE, PH_WAIT };
static int state = ST_TITLE, phase = PH_WAIT;
static int bw = 4;                        // board width in cells, 4 to 14
static int bw_next = 4;                   // chosen in the menu, used by the next game
static int word_idx = 2;                  // 0 off, then 3, 4 and 5 letters or more
static const int WORD_MIN[4] = {0, 3, 4, 5};
static int speed_idx = 4;                 // how much the fall speeds up each level, 0 not at all up to 4 normal
static const float SPEED_STEP[5] = {1.0f, 0.985f, 0.97f, 0.94f, 0.88f};   // how much shorter each level makes the wait for a row to fall, nothing is faster than Normal
static const char *SPEED_NAME[5] = {"Off", "Very slow", "Slow", "Gentle", "Normal"};
static int min_blocks = 1, max_blocks = 6;   // the smallest and the biggest piece that falls, in blocks
static int bomb_idx = 2;                      // 0 none, 1 rare, 2 normal, 3 often
static int spell_idx = 1;                     // pieces that arrive already spelling a word: 0 none, 1 sometimes, 2 often
static int ghost_on = 1;                      // the landing hint
// Every setting in one list, shown on the title screen and in the Esc menu.
enum { O_WIDTH, O_WORDS, O_SPEED, O_MIN, O_MAX, O_BOMBS, O_SPELL, O_GHOST, NOPT };
static const char *const NM_WORDS[4] = {"Off", "3 letters+", "4 letters+", "5 letters+"};
static const char *const NM_BOMBS[4] = {"None", "Rare", "Normal", "Often"};
static const char *const NM_SPELL[3] = {"None", "Sometimes", "Often"};
static const char *const NM_ONOFF[2] = {"Off", "On"};
typedef struct { const char *label, *key; int *val; int lo, hi, def; const char *const *names; } OptDef;
static const OptDef OPTS[NOPT] = {
    {"Width", "df_w", &bw_next, 4, 14, 4, NULL},
    {"Words", "df_wl", &word_idx, 0, 3, 2, NM_WORDS},
    {"Speed up", "df_sq", &speed_idx, 0, 4, 4, SPEED_NAME},
    {"Min blocks", "df_mn", &min_blocks, 1, 6, 1, NULL},
    {"Max blocks", "df_mx", &max_blocks, 1, 6, 6, NULL},
    {"Bombs", "df_bo", &bomb_idx, 0, 3, 2, NM_BOMBS},
    {"Word pieces", "df_sw", &spell_idx, 0, 2, 1, NM_SPELL},
    {"Landing hint", "df_gh", &ghost_on, 0, 1, 1, NM_ONOFF},
};
static int menu_sel, menu_from;
static Cell board[BROWS][MAXW];
static bool mark[BROWS][MAXW];
static Piece cur, nextq[3];
static float fall_t, lock_t, phase_t;
static int lock_resets, since_bomb;
static int level = 1, lines_total, words_total, cleared_events;
static int32_t score, hiscore;
static int chain;
static int bx0, by0, bx1, by1;           // board rectangle in pixels
static int move_dir;                      // -1 left, 1 right, 0 none, the key that was pressed last
static bool held_left, held_right, held_down, soft_block;
static float das_t;
static int irs_pending;                   // a turn pressed between pieces, done as the next one appears
static float slide_x, rot_flash;          // for showing a move: the piece slides in, a turn flashes
static float fx_l, fx_r, fx_d;            // key lights on the frame, 1 is just pressed
static bool fx_l_bad, fx_r_bad;           // the move was blocked
static char banner[12];
static float banner_t, banner_life;
static int banner_pts;
static char lvl_text[48];
static float lvl_t;
static bool lvl_pending;
static float row_flash[BROWS];
static int pending_bomb_x, pending_bomb_y, bomb_r;
static uint8_t word_buf[12][9];
static int word_n;
static float over_t;

// ---------- scene: the sky, the landscape, the moon, the stars
typedef struct { float h; uint8_t top[3], mid[3], hor[3]; float stars, amb, moon; } Key;
static const Key KEYS[] = {
    {0.0f, {4, 6, 20}, {8, 10, 30}, {18, 20, 46}, 1.0f, 0.30f, 1.0f},
    {4.0f, {8, 10, 32}, {22, 22, 56}, {52, 38, 76}, 0.9f, 0.34f, 1.0f},
    {5.5f, {22, 28, 72}, {110, 70, 112}, {232, 124, 92}, 0.3f, 0.50f, 0.9f},
    {7.0f, {40, 70, 120}, {110, 130, 150}, {222, 172, 132}, 0.0f, 0.70f, 0.5f},
    {12.0f, {36, 80, 130}, {80, 130, 160}, {140, 180, 190}, 0.0f, 0.80f, 0.35f},
    {17.0f, {50, 70, 120}, {150, 120, 120}, {240, 160, 90}, 0.0f, 0.72f, 0.4f},
    {18.5f, {36, 32, 90}, {120, 60, 110}, {250, 110, 70}, 0.15f, 0.55f, 0.7f},
    {19.5f, {16, 18, 64}, {54, 40, 98}, {120, 60, 110}, 0.65f, 0.42f, 1.0f},
    {21.0f, {6, 8, 28}, {12, 14, 40}, {30, 24, 60}, 1.0f, 0.32f, 1.0f},
    {24.0f, {4, 6, 20}, {8, 10, 30}, {18, 20, 46}, 1.0f, 0.30f, 1.0f},
};
#define NKEYS ((int)(sizeof KEYS / sizeof KEYS[0]))
static float hours;                      // time of day, 0 to 24
static float sk_top[3], sk_mid[3], sk_hor[3], sk_stars, sk_amb, sk_moon;
static int season;                       // 0 spring, 1 summer, 2 autumn, 3 winter
static const char *SEASON_NAME[] = {"Spring", "Summer", "Autumn", "Winter"};
static const float SEASON_HOR[4][3] = {{1.04f, 0.98f, 1.06f}, {1.0f, 1.0f, 0.96f}, {1.1f, 0.96f, 0.84f}, {0.9f, 0.98f, 1.16f}};   // how the horizon light leans
static const float SEASON_TINT[4][3] = {{0.9f, 1.2f, 0.95f}, {0.8f, 1.15f, 0.8f}, {1.45f, 0.95f, 0.6f}, {0.95f, 1.05f, 1.35f}};   // ground color

static void sky_update(void) {
    int k = 0;
    while (k < NKEYS - 2 && hours >= KEYS[k + 1].h) k++;
    float t = smooth01((hours - KEYS[k].h) / (KEYS[k + 1].h - KEYS[k].h));
    const Key *a = &KEYS[k], *b = &KEYS[k + 1];
    for (int i = 0; i < 3; i++) {
        sk_top[i] = lerpf(a->top[i], b->top[i], t) * 0.85f;
        sk_mid[i] = lerpf(a->mid[i], b->mid[i], t) * 0.85f;
        sk_hor[i] = lerpf(a->hor[i], b->hor[i], t) * 0.85f * SEASON_HOR[season][i];
    }
    sk_stars = lerpf(a->stars, b->stars, t);
    sk_amb = lerpf(a->amb, b->amb, t);
    sk_moon = lerpf(a->moon, b->moon, t);
}

#define NLAYER 5
static uint8_t *scene_map;              // 0 is sky, else layer id times 8 plus shade, 56 a lit window, 57 snow, 58 lava
static int16_t ridge_top[NLAYER][SW];
static int nlayer, biome, water_y, aurora_on, scene_seed;
static float tint[3];
static int fly_variant, nfly;
static char scene_name[32];
static float moon_phase, moon_u;
static int moon_R;
static uint8_t moon_spr[57 * 57];
static struct { float x, y, b, ph, sp; uint8_t tint; } stars[NSTARS];
static struct { float x, y, sp; float ox[4], oy[4], rx[4], ry[4]; float dens; } clouds[NCLOUD];
static int ncloud;
static float aur_ph, aur_hue, aur_c[SW], aur_k[SW];
static float shoot_x, shoot_y, shoot_vx, shoot_vy, shoot_t, shoot_wait;
static float scene_fade = 1.0f;
static int scene_state;                 // 0 steady, 1 fading out, 2 fading in
static float frame_ms_ema;               // how long a frame takes to draw, kept by the main loop
static bool bg_all_dirty = true;        // the scenery cache must be drawn again, all of it
static bool snowcap_on, rim_snow;
// weather, only a few drops, flakes or leaves at a time
typedef struct { float x, y, vx, vy, age, life, ph; } Wx;
static Wx wx[NWX];
static int wx_kind, wx_max;             // 0 none, 1 flakes, 2 drops, 3 leaves
static float wx_timer, wx_on_t, wx_off_t;
static bool wx_on;
static int quality;                     // 0 everything, 1 to 3 the background gives way so the play keeps its speed
// cloth colors for the frames, from the season
static uint8_t cloth_base[3], cloth_a[3], cloth_b[3];
static int fab_panel, fab_ribbon;

// map writing for the landscape drawing
static inline void mset(int x, int y, int v) { if (x >= 0 && x < SW && y >= 0 && y < SH) scene_map[y * SW + x] = (uint8_t)v; }
static void mline(int x0, int y0, int x1, int y1, int v) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, e = dx + dy;
    for (int n = 0; n < 600; n++) {
        mset(x0, y0, v);
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * e;
        if (e2 >= dy) { e += dy; x0 += sx; }
        if (e2 <= dx) { e += dx; y0 += sy; }
    }
}
static void mdisc(int cx, int cy, int r, int v) {
    for (int y = -r; y <= r; y++) for (int x = -r; x <= r; x++) if (x * x + y * y <= r * r + r / 2) mset(cx + x, cy + y, v);
}
enum { TR_NONE, TR_PINE, TR_DECID, TR_PALM, TR_ACACIA, TR_CACTUS };
static void draw_pine(int x, int yb, int h, int v) {
    for (int yy = 0; yy < h; yy++) {
        float f = (float)yy / h;
        int tier = (int)(f * 4), y = yb - h + yy;
        float f4 = f * 4 - tier;
        int hw = (int)((h * 0.34f) * ((tier + f4 * 0.85f) / 4.0f) + 0.6f);
        for (int xx = x - hw; xx <= x + hw; xx++) mset(xx, y, v);
    }
    for (int yy = yb; yy < yb + 3; yy++) mset(x, yy, v);
}
static void draw_decid(int x, int yb, int h, int v) {
    mline(x, yb + 2, x, yb - h * 4 / 10, v);
    mdisc(x, yb - h * 6 / 10, h * 3 / 10 + 1, v);
    mdisc(x + h / 5, yb - h * 5 / 10, h / 5 + 1, v);
    mdisc(x - h / 5, yb - h * 5 / 10, h / 5 + 1, v);
}
static void draw_palm(int x, int yb, int h, int v) {
    int lean = (irange(0, 1) ? 1 : -1) * (h / 3);
    int tx = x, ty = yb;
    for (int i = 0; i <= 10; i++) {
        float t = i / 10.0f;
        int px = x + (int)(lean * t * t), py = yb - (int)(h * t);
        mline(tx, ty, px, py, v);
        mline(tx + 1, ty, px + 1, py, v);
        tx = px; ty = py;
    }
    for (int f = 0; f < 7; f++) {
        float a = -2.7f + f * 0.37f, len = h * 0.6f;
        int ox = tx, oy = ty;
        for (int i = 1; i <= 8; i++) {
            float t = i / 8.0f;
            int px = tx + (int)(cosf(a) * t * len), py = ty + (int)(sinf(a) * t * len * 0.5f + t * t * len * 0.7f);
            mline(ox, oy, px, py, v);
            ox = px; oy = py;
        }
    }
}
static void draw_acacia(int x, int yb, int h, int v) {
    int lean = irange(-2, 2);
    mline(x, yb + 2, x + lean, yb - h * 6 / 10, v);
    mline(x + 1, yb + 2, x + lean + 1, yb - h * 6 / 10, v);
    int cy = yb - h * 6 / 10, rx = h * 6 / 10 + 2, ry = h / 6 + 1;
    for (int yy = -ry; yy <= ry; yy++) for (int xx = -rx; xx <= rx; xx++) if (xx * xx * ry * ry + yy * yy * rx * rx <= rx * rx * ry * ry) mset(x + lean + xx, cy + yy - (xx * xx) / (rx * 2), v);
}
static void draw_cactus(int x, int yb, int h, int v) {
    for (int y = 0; y < h; y++) { mset(x, yb - y, v); mset(x + 1, yb - y, v); mset(x - 1, yb - y, v); }
    int ah = h / 3 + 1;
    for (int i = 0; i < 5; i++) { mset(x - 2 - i, yb - h / 2, v); mset(x - 2 - i, yb - h / 2 - 1, v); }
    for (int y = 0; y < ah; y++) { mset(x - 6, yb - h / 2 - y, v); mset(x - 7, yb - h / 2 - y, v); }
    for (int i = 0; i < 5; i++) { mset(x + 2 + i, yb - h / 3, v); mset(x + 2 + i, yb - h / 3 - 1, v); }
    for (int y = 0; y < ah - 1; y++) { mset(x + 6, yb - h / 3 - y, v); mset(x + 7, yb - h / 3 - y, v); }
}
static void draw_cabin(int x, int yb, int v) {
    for (int yy = 0; yy < 8; yy++) for (int xx = 0; xx < 13; xx++) mset(x + xx, yb - 8 + yy, v);
    for (int yy = 0; yy < 6; yy++) for (int xx = -yy * 2 + 6; xx <= 6 + yy * 2; xx++) mset(x + xx, yb - 14 + yy, v);
    for (int yy = 0; yy < 3; yy++) for (int xx = 0; xx < 3; xx++) mset(x + 3 + xx, yb - 6 + yy, 56);
    for (int yy = 0; yy < 4; yy++) mset(x + 11, yb - 18 + yy, v);
}

static void gen_moon(void) {
    int R = moon_R, N = 2 * R + 1;
    float k = cosf(2 * PI_F * moon_phase);
    memset(moon_spr, 0, sizeof moon_spr);
    for (int dy = -R; dy <= R; dy++) for (int dx = -R; dx <= R; dx++) {
        float d = sqrtf((float)(dx * dx + dy * dy));
        float edge = clampf(R + 0.5f - d, 0, 1);
        if (edge <= 0) continue;
        float nx = dx / (float)R, ny = dy / (float)R;
        float chord = sqrtf(fmaxf(0, 1 - ny * ny));
        float lo, hi;
        if (moon_phase < 0.5f) { lo = k * chord; hi = chord; } else { lo = -chord; hi = -k * chord; }
        float lit = clampf((nx - lo) / 0.10f, 0, 1) * clampf((hi - nx) / 0.10f, 0, 1);
        float tex = 0.78f + 0.22f * (0.5f + 0.5f * (vnoise2(dx * 0.22f + 40, dy * 0.22f, 7) * 0.7f + vnoise2(dx * 0.6f, dy * 0.6f + 9, 11) * 0.3f));
        float v = (0.07f + 0.93f * lit) * tex * edge;
        moon_spr[(dy + R) * N + (dx + R)] = (uint8_t)clampf(v * 255, 0, 255);
    }
}

// The climates. Each one is a way to build the hills, what grows on them and what the water does.
typedef struct { const char *name; int nl; float far_amp, near_amp, far_f, near_f; int oct, ridged_to, steps, water, tree, tstep, cabin, snow; float tint[3]; } Biome;
static const Biome BIOMES[10] = {
    {"alpine", 5, 70, 24, .010f, .022f, 5, 3, 0, 0, TR_PINE, 14, 1, 1, {16, 26, 40}},
    {"meadow", 4, 34, 16, .006f, .014f, 3, 0, 0, 0, TR_DECID, 24, 1, 0, {20, 30, 34}},
    {"desert", 4, 30, 18, .004f, .009f, 2, 0, 0, 0, TR_CACTUS, 34, 0, 0, {44, 28, 26}},
    {"mesa", 4, 46, 20, .008f, .016f, 3, 0, 1, 0, TR_CACTUS, 52, 0, 0, {40, 24, 32}},
    {"lakeland", 4, 40, 14, .008f, .020f, 4, 2, 0, 1, TR_PINE, 14, 1, 0, {14, 28, 38}},
    {"boreal forest", 4, 36, 20, .007f, .016f, 4, 0, 0, 0, TR_PINE, 6, 1, 0, {16, 32, 30}},
    {"tundra", 4, 24, 10, .005f, .012f, 3, 0, 0, 0, TR_PINE, 64, 0, 0, {26, 32, 42}},
    {"lagoon", 4, 26, 12, .008f, .018f, 3, 0, 0, 1, TR_PALM, 18, 0, 0, {12, 34, 36}},
    {"savanna", 3, 14, 8, .004f, .010f, 2, 0, 0, 0, TR_ACACIA, 36, 0, 0, {40, 32, 20}},
    {"volcano", 5, 66, 22, .009f, .020f, 5, 3, 0, 0, TR_PINE, 18, 0, 1, {34, 22, 24}},
};
static void plant(int type, int x, int yb, int h, int v) {
    switch (type) {
        case TR_PINE: draw_pine(x, yb, h, v); break;
        case TR_DECID: draw_decid(x, yb, h, v); break;
        case TR_PALM: draw_palm(x, yb, h, v); break;
        case TR_ACACIA: draw_acacia(x, yb, h, v); break;
        case TR_CACTUS: draw_cactus(x, yb, h, v); break;
        default: break;
    }
}

static int dbg_biome = -1, dbg_season = -1;   // the computer test can ask for a climate and a season
static void gen_scene(uint32_t seed) {
    scene_seed = (int)seed;
    rng ^= seed * 2654435761u;
    static const int BW[10] = {12, 12, 9, 9, 12, 12, 9, 9, 8, 8};
    int t = irange(0, 99), bi = 0;
    for (; bi < 9; bi++) { t -= BW[bi]; if (t < 0) break; }
    biome = dbg_biome >= 0 ? dbg_biome : bi;
    season = irange(0, 3);
    if (dbg_season >= 0) season = dbg_season;
    const Biome *B = &BIOMES[biome];
    nlayer = B->nl;
    aurora_on = irange(0, 99) < (biome == 6 || (season == 3 && biome != 2) ? 42 : 20);
    ncloud = irange(0, 99) < 25 ? 0 : irange(2, NCLOUD);
    fly_variant = season == 1 ? 1 : season == 2 ? 1 : irange(0, 2);
    nfly = irange(0, NFLY);
    for (int i = 0; i < 3; i++) tint[i] = B->tint[i] * frange(0.85f, 1.2f) * SEASON_TINT[season][i];
    snowcap_on = B->snow && (season == 3 || biome == 0 || biome == 9);
    rim_snow = season == 3 && biome != 2 && biome != 7;
    snprintf(scene_name, sizeof scene_name, "%s %s", SEASON_NAME[season], B->name);
    memset(scene_map, 0, (size_t)SW * SH);
    float hz = frange(140, 170);
    float nearoff = frange(70, 100);
    water_y = B->water ? (int)(hz + frange(48, 70)) : SH + 1;
    int cone_x = irange(150, 330);
    for (int k = 0; k < nlayer; k++) {
        float d = nlayer > 1 ? (float)k / (nlayer - 1) : 1;   // 0 far, 1 near
        float base = B->water ? lerpf(hz, hz + 40, d) : lerpf(hz, hz + nearoff, d);
        float amp = lerpf(B->far_amp, B->near_amp, d), freq = lerpf(B->far_f, B->near_f, d);
        bool ridged = k < B->ridged_to;
        float off = frange(0, 900);
        uint32_t ns = (uint32_t)(seed * 31 + k * 977);
        float peak_y = base - 50;
        for (int x = 0; x < SW; x++) {
            float n = fbm(x * freq + off, B->oct, 0.5f, ns, ridged);
            if (B->steps) { float q = n * 3.2f; float fl = floorf(q); n = (fl + smooth01((q - fl) * 3.0f)) / 3.2f; }   // flat topped steps
            float tp = base - n * amp;
            if (biome == 9 && k == 1) tp = fminf(tp, peak_y + fabsf((float)(x - cone_x)) * 0.85f);   // the volcano cone
            if (B->water && k == nlayer - 1) tp = fminf(tp, water_y - 2.0f);
            ridge_top[k][x] = (int16_t)clampf(tp, 12, SH - 8);
        }
        int id = k + 1;
        for (int x = 0; x < SW; x++) {
            int top = ridge_top[k][x];
            int endy = B->water ? (water_y < SH ? water_y : SH) : SH;
            for (int y = top; y < endy; y++) {
                int dep = y - top;
                int shade = dep < 2 ? 0 : dep < 6 ? 1 : dep < 14 ? 2 + (dep - 6) / 3 : 7;
                scene_map[y * SW + x] = (uint8_t)((id << 3) | shade);
            }
        }
        if (snowcap_on && k < 3) {   // snow on the highest ground
            int lo = SH, hi = 0;
            for (int x = 0; x < SW; x++) { if (ridge_top[k][x] < lo) lo = ridge_top[k][x]; if (ridge_top[k][x] > hi) hi = ridge_top[k][x]; }
            int line = lo + (hi - lo) * 4 / 10;
            for (int x = 0; x < SW; x++) {
                int top = ridge_top[k][x];
                if (top > line) continue;
                int depth = 3 + (line - top) / 3 + (int)(vnoise(x * 0.3f, 21) * 2);
                for (int y = top; y < top + depth && y < water_y; y++) if ((scene_map[y * SW + x] >> 3) == id) scene_map[y * SW + x] = 57;
            }
        }
        if (biome == 9 && k == 1) {   // lava at the top and one slow run down the side
            int top = ridge_top[k][cone_x];
            for (int x = cone_x - 5; x <= cone_x + 5; x++) for (int y = ridge_top[k][x]; y < ridge_top[k][x] + 3; y++) mset(x, y, 58);
            int lx = cone_x + 2;
            for (int y = top; y < top + 26; y++) { lx += irange(0, 1); mset(lx, y, 58); mset(lx + 1, y, 58); }
        }
        bool trees = B->tree != TR_NONE && (k >= nlayer - 2) && !(biome == 7 && k < nlayer - 1);
        if (trees) {
            int step = B->tstep;
            for (int x = irange(0, step); x < SW; x += step + irange(0, step)) {
                int top = ridge_top[k][x];
                if (B->water && top >= water_y - 3) continue;
                int h = (int)(lerpf(12, 30, d) * frange(0.7f, 1.3f));
                if (B->tree == TR_PINE && biome == 5 && k == nlayer - 1) h += 8;
                if (B->tree == TR_PINE && biome == 6) h = h * 6 / 10;
                if (B->tree == TR_CACTUS) h = h * 7 / 10;
                plant(B->tree, x, top + 2, h, (id << 3) | 3);
            }
        }
        if (k == nlayer - 1 && B->cabin && irange(0, 99) < 32) {   // a small cabin with one lit window
            int cx = irange(40, SW - 60);
            if (ridge_top[k][cx] < water_y - 6) draw_cabin(cx, ridge_top[k][cx] + 2, (id << 3) | 3);
        }
    }
    if (water_y < SH) {   // the water, with the land standing in it upside down and darker
        for (int y = water_y; y < SH; y++) {
            int my = 2 * water_y - y - 1;
            for (int x = 0; x < SW; x++) {
                int s = (y - water_y) * 4 / (SH - water_y);
                uint8_t m = my >= 0 ? scene_map[my * SW + x] : 0;
                scene_map[y * SW + x] = (uint8_t)((6 << 3) | (m && (m >> 3) != 7 ? 4 + (s > 3 ? 3 : s) : (s > 3 ? 3 : s)));
            }
        }
    }
    // stars
    for (int i = 0; i < NSTARS; i++) {
        stars[i].x = frange(0, SW); stars[i].y = frange(0, 215);
        float m = frand();
        stars[i].b = 55 + m * m * m * 200;
        stars[i].ph = frange(0, 6.28f); stars[i].sp = frange(0.4f, 1.6f);
        stars[i].tint = (uint8_t)irange(0, 2);
    }
    // clouds
    for (int i = 0; i < ncloud; i++) {
        clouds[i].x = frange(-60, SW); clouds[i].y = frange(30, 150); clouds[i].sp = frange(1.5f, 5.0f);
        float sc = frange(0.7f, 1.5f);
        for (int j = 0; j < 4; j++) {
            clouds[i].ox[j] = (j - 1.5f) * 22 * sc + frange(-6, 6); clouds[i].oy[j] = frange(-4, 4);
            clouds[i].rx[j] = frange(24, 40) * sc; clouds[i].ry[j] = frange(7, 13) * sc;
        }
        clouds[i].dens = frange(0.22f, 0.42f);
    }
    aur_hue = frange(0, 1); aur_ph = frange(0, 20);
    moon_R = irange(16, 27);
    moon_phase = fmodf(moon_phase + 0.1875f, 1.0f);
    moon_u = frange(0.06f, 0.55f);
    gen_moon();
    shoot_wait = frange(8, 25); shoot_t = 0;
    // a little weather, never heavy: a few flakes, drops or leaves now and then
    int w = irange(0, 99);
    wx_kind = 0;
    if (biome != 2 && biome != 3) {
        if (season == 3) wx_kind = w < 70 ? 1 : 0;
        else if (season == 0) wx_kind = w < 45 ? 2 : 0;
        else if (season == 2) wx_kind = w < 55 ? 3 : w < 70 ? 2 : 0;
        else wx_kind = w < 20 ? 2 : 0;
    }
    if (biome == 7 && wx_kind == 0 && irange(0, 99) < 30) wx_kind = 2;
    wx_max = irange(3, 9);
    memset(wx, 0, sizeof wx);
    wx_on = false; wx_on_t = 0; wx_off_t = frange(4, 20); wx_timer = 1;
    // cloth for the frames, from the season
    static const uint8_t CB[4][3] = {{30, 40, 46}, {22, 38, 46}, {46, 32, 28}, {28, 34, 52}};
    static const uint8_t CA[4][3] = {{232, 160, 190}, {240, 200, 110}, {214, 120, 56}, {190, 215, 245}};
    static const uint8_t CC[4][3] = {{150, 210, 150}, {90, 200, 190}, {230, 180, 80}, {120, 150, 210}};
    for (int i = 0; i < 3; i++) { cloth_base[i] = CB[season][i]; cloth_a[i] = CA[season][i]; cloth_b[i] = CC[season][i]; }
    fab_panel = irange(0, 6);
    do fab_ribbon = irange(0, 6); while (fab_ribbon == fab_panel);
    bg_all_dirty = true;
}

static void new_day_time(void) {
    static const float START[] = {0.5f, 3.5f, 5.2f, 6.5f, 9.0f, 17.2f, 18.3f, 19.4f, 20.8f, 22.5f};
    hours = START[irange(0, 9)] + frange(-0.4f, 0.4f);
    if (hours < 0) hours += 24;
}

static const float FLYC[3][3][3] = {   // per variant, three colors that mix: warm green, gold, cool
    {{200, 255, 110}, {255, 214, 100}, {150, 255, 190}},
    {{255, 200, 90}, {255, 150, 80}, {255, 235, 150}},
    {{130, 255, 215}, {150, 205, 255}, {200, 150, 255}}};

// ---------- the light in the scene each frame (the scenery cache is drawn with this)
static uint16_t lut[64];                // map value to color, layers and water
static uint16_t skyrow[SH][4];
static float moon_vis, star_vis;
static int moon_cx, moon_cy;

static void scene_prepare(float t) {
    sky_update();
    star_vis = sk_stars;
    float arc = sinf(PI_F * clampf(moon_u, 0, 1));
    moon_cx = (int)(40 + clampf(moon_u, 0, 1) * (SW - 80));
    moon_cy = (int)(160 - arc * 112);
    moon_vis = moon_u > 0 && moon_u < 1 ? sk_moon * smooth01(moon_u * 12) * smooth01((1 - moon_u) * 12) : 0;
    for (int y = 0; y < SH; y++) {   // sky gradient, with a dither so the dark colors do not band
        float v = y / 250.0f;
        float c[3];
        for (int i = 0; i < 3; i++) c[i] = v < 0.5f ? lerpf(sk_top[i], sk_mid[i], v * 2) : lerpf(sk_mid[i], sk_hor[i], clampf((v - 0.5f) * 2, 0, 1));
        for (int x = 0; x < 4; x++) skyrow[y][x] = rgb_dither((int)c[0], (int)c[1], (int)c[2], BAYER[y & 3][x]);
    }
    float light = sk_amb;
    for (int id = 1; id <= nlayer; id++) {
        float d = nlayer > 1 ? 1.0f - (float)(id - 1) / (nlayer - 1) : 0;   // 1 far, 0 near
        float haze = 0.16f + 0.55f * d;
        for (int s = 0; s < 8; s++) {
            float col[3];
            for (int i = 0; i < 3; i++) {
                float base = tint[i] * (0.3f + 0.7f * d) * (0.6f + 0.8f * light);
                float fog = sk_hor[i] * 0.78f;
                float c = lerpf(base, fog, haze);
                if (s < 2) { c += sk_hor[i] * 0.28f * (1 - s * 0.55f) * (1 - 0.6f * (1 - d)); if (rim_snow) c += 60 * light * (1 - s * 0.5f); }
                else c *= 1.0f - 0.035f * (s - 2);
                col[i] = c;
            }
            lut[(id << 3) | s] = rgb((int)col[0], (int)col[1], (int)col[2]);
        }
    }
    for (int s = 0; s < 8; s++) {   // water, the first four are open water, the last four are where the land stands in it
        float col[3];
        for (int i = 0; i < 3; i++) {
            float open = lerpf(sk_hor[i] * 0.62f, tint[i] * 0.5f + sk_top[i] * 0.2f, clampf(s / 3.0f, 0, 1));
            float refl = lerpf(tint[i] * 0.55f, tint[i] * 0.2f, clampf((s - 4) / 3.0f, 0, 1));
            col[i] = s < 4 ? open : lerpf(refl, open, 0.25f);
        }
        lut[(6 << 3) | s] = rgb((int)col[0], (int)col[1], (int)col[2]);
    }
    float flick = 0.8f + 0.2f * sinf(t * 7.0f) * sinf(t * 2.3f + 1);
    lut[56] = rgb((int)(255 * flick), (int)(196 * flick), (int)(104 * flick));
    lut[57] = rgb((int)(40 + 170 * light + sk_hor[0] * 0.25f), (int)(46 + 170 * light + sk_hor[1] * 0.25f), (int)(66 + 160 * light + sk_hor[2] * 0.25f));
    lut[58] = rgb((int)(230 + 25 * flick), (int)(90 + 40 * flick), 30);
    if (aurora_on && star_vis > 0.55f) {
        for (int x = 0; x < SW; x++) {
            aur_c[x] = 70 + 28 * sinf(x * 0.011f + aur_ph * 0.13f) + 14 * sinf(x * 0.031f - aur_ph * 0.21f);
            aur_k[x] = (0.55f + 0.45f * sinf(x * 0.27f + aur_ph * 0.5f + sinf(x * 0.05f) * 3)) * (0.6f + 0.4f * sinf(x * 0.017f + aur_ph * 0.07f + 2));
        }
    }
}

// ---------- fireflies, sparks and effects
typedef struct { float x, y, vx, vy, age, life, ph; uint8_t kind, r, g, b; } Part;
static Part parts[NPART];
static struct { float x, y, ang, ph, rate, spd; uint8_t col; } flies[NFLY];
static float fly_excite;
static uint8_t glow[15][15];
static struct { float x, y, r, speed, age, life; } rings[4];

static void glow_init(void) {
    for (int y = 0; y < 15; y++) for (int x = 0; x < 15; x++) {
        float r2 = (float)((x - 7) * (x - 7) + (y - 7) * (y - 7));
        glow[y][x] = (uint8_t)clampf(255 * (0.9f * expf(-r2 / 7.0f) + 0.35f * expf(-r2 / 26.0f)), 0, 255);
    }
}
static void flies_reset(void) {
    for (int i = 0; i < NFLY; i++) {
        flies[i].x = frange(0, SW); flies[i].y = frange(150, 305); flies[i].ang = frange(0, 6.28f);
        flies[i].ph = frange(0, 6.28f); flies[i].rate = frange(0.9f, 1.7f); flies[i].spd = frange(8, 22);
        flies[i].col = (uint8_t)irange(0, 2);
    }
}
static void part_add(float x, float y, float vx, float vy, float life, int kind, int r, int g, int b) {
    for (int i = 0; i < NPART; i++) if (parts[i].life <= 0) {
        parts[i] = (Part){x, y, vx, vy, 0, life, frange(0, 6.28f), (uint8_t)kind, (uint8_t)r, (uint8_t)g, (uint8_t)b};
        return;
    }
}
// Sixteen block colors. Light ones carry dark letters, deep ones carry white letters, chosen from how bright the color is.
static const uint8_t HUES[NHUE][3] = {
    {255, 122, 112}, {255, 164, 84}, {255, 210, 86}, {216, 234, 96}, {128, 226, 104}, {78, 214, 150}, {70, 208, 218}, {92, 166, 255},
    {112, 120, 245}, {172, 124, 250}, {230, 118, 232}, {255, 128, 182}, {214, 62, 92}, {196, 186, 160}, {206, 228, 248}, {52, 150, 120}};
static inline bool hue_dark_text(int h) { return (HUES[h][0] * 30 + HUES[h][1] * 59 + HUES[h][2] * 11) / 100 > 138; }

static void sim_effects(float dt) {
    int nf = quality == 0 ? nfly : quality == 1 ? (nfly > 1 ? 1 : nfly) : 0;
    for (int i = 0; i < nf; i++) {
        float mood = fly_excite;
        flies[i].ang += (vnoise(flies[i].x * 0.01f + i * 7.3f + flies[i].ph, 5) * 2.2f) * dt * (1 + mood);
        float sp = flies[i].spd * (1 + mood * 0.8f);
        flies[i].x += cosf(flies[i].ang) * sp * dt;
        flies[i].y += sinf(flies[i].ang) * sp * dt - 1.5f * dt;
        flies[i].ph += flies[i].rate * dt * (1 + mood * 0.6f);
        if (flies[i].x < -10) flies[i].x += SW + 20;
        if (flies[i].x > SW + 10) flies[i].x -= SW + 20;
        if (flies[i].y < 130) flies[i].ang = 1.2f; else if (flies[i].y > 312) flies[i].ang = -1.2f;
    }
    for (int i = 0; i < NPART; i++) {
        Part *p = &parts[i];
        if (p->life <= 0) continue;
        p->age += dt;
        if (p->age >= p->life) { p->life = 0; continue; }
        p->x += p->vx * dt; p->y += p->vy * dt;
        if (p->kind == 0) { p->vy += 40 * dt; p->vx *= 1 - 1.5f * dt; }
        else { p->vx += vnoise(p->age * 0.9f + p->ph, 9) * 14 * dt; p->vy -= 4 * dt; }
    }
    for (int i = 0; i < 4; i++) if (rings[i].life > 0) { rings[i].age += dt; rings[i].r += rings[i].speed * dt; if (rings[i].age >= rings[i].life) rings[i].life = 0; }
    if (fly_excite > 0) fly_excite = fmaxf(0, fly_excite - dt * 0.28f);
    for (int y = 0; y < BROWS; y++) if (row_flash[y] > 0) row_flash[y] = fmaxf(0, row_flash[y] - dt * 2.4f);
    // weather comes in short spells with long quiet between
    if (quality > 0) for (int i = 0; i < NWX; i++) wx[i].life = 0;   // no weather while the background is giving way
    if (wx_kind && quality == 0) {
        if (wx_on) { wx_on_t -= dt; if (wx_on_t <= 0) { wx_on = false; wx_off_t = frange(30, 110); } }
        else { wx_off_t -= dt; if (wx_off_t <= 0) { wx_on = true; wx_on_t = frange(15, 45); } }
        wx_timer -= dt;
        if (wx_on && wx_timer <= 0) {
            wx_timer = wx_kind == 2 ? frange(0.5f, 1.6f) : frange(0.9f, 2.6f);
            for (int i = 0; i < NWX && i < wx_max; i++) if (wx[i].life <= 0) {
                wx[i] = (Wx){frange(10, SW - 10), -6, 0, 0, 0, 0, frange(0, 6.28f)};
                if (wx_kind == 1) { wx[i].vy = frange(12, 22); wx[i].vx = frange(-5, 5); wx[i].life = frange(14, 24); }
                else if (wx_kind == 2) { wx[i].vy = frange(190, 250); wx[i].vx = -35; wx[i].life = frange(1.1f, 1.6f); }
                else { wx[i].vy = frange(14, 26); wx[i].vx = frange(-12, 12); wx[i].life = frange(12, 20); }
                break;
            }
        }
    }
    for (int i = 0; i < NWX; i++) {
        Wx *w = &wx[i];
        if (w->life <= 0) continue;
        w->age += dt;
        if (w->age >= w->life || w->y > SH + 4) { w->life = 0; continue; }
        w->y += w->vy * dt; w->x += w->vx * dt;
        if (wx_kind != 2) w->x += sinf(w->age * 1.3f + w->ph) * 14 * dt;
    }
    // the sky, slowly: a full day takes five minutes, and a new land does not reset it
    hours += dt * (24.0f / 300.0f);
    if (hours >= 24) hours -= 24;
    moon_u += dt / 900.0f;
    if (moon_u > 1.12f) moon_u = -0.25f;
    shoot_wait -= dt;
    if (quality > 0) shoot_t = 0;
    if (shoot_t > 0) { shoot_t -= dt; shoot_x += shoot_vx * dt; shoot_y += shoot_vy * dt; }
    else if (shoot_wait <= 0 && sk_stars > 0.5f && quality == 0) {
        shoot_x = frange(60, SW - 60); shoot_y = frange(10, 70); float a = frange(0.35f, 0.85f);
        shoot_vx = cosf(a) * 260 * (irange(0, 1) ? 1 : -1); shoot_vy = sinf(a) * 150; shoot_t = 0.9f; shoot_wait = frange(20, 55);
    }
    for (int i = 0; i < ncloud; i++) { clouds[i].x += clouds[i].sp * dt; if (clouds[i].x > SW + 120) clouds[i].x = -140; }
    aur_ph += dt;
    if (scene_state == 1) {   // a new level: the light goes down, the landscape is made new in the dark, the light comes back
        scene_fade -= dt / 1.8f;
        if (scene_fade <= 0.04f) {
            scene_fade = 0.04f; gen_scene(rnd32()); flies_reset(); scene_state = 2;
            if (lvl_pending) { snprintf(lvl_text, sizeof lvl_text, "LEVEL %d  %s", level, scene_name); lvl_t = 5.0f; lvl_pending = false; }
        }
    } else if (scene_state == 2) {
        scene_fade += dt / 2.6f;
        if (scene_fade >= 1.0f) { scene_fade = 1.0f; scene_state = 0; }
    }
}

// What the picture needs from the rules, copied once a frame so the rules never wait for the drawing.
typedef struct {
    int optv[NOPT];
    int state, phase, bw, bx0, by0, bx1, by1, level, lines_total, words_total, word_idx, speed_idx, menu_sel, menu_from, bw_next, banner_pts, ghost_y;
    int32_t score, hiscore;
    Cell board[BROWS][MAXW];
    Piece cur, nextq[3];
    float row_flash[BROWS];
    char banner[12], lvl_text[48], scene_name[32];
    float banner_t, banner_life, lvl_t, over_t, fall_t, fall_iv, slide_x, rot_flash, fx_l, fx_r, fx_d;
    bool grounded, held_left, held_right, held_down, fx_l_bad, fx_r_bad;
} Snap;
static Snap S;

#include "scrabtris_game.inc"
#include "scrabtris_draw.inc"
#include "scrabtris_main.inc"
