// Asciiroids III, a 3D first person space game drawn in text characters for the cyberdeck.
// Fly, shoot rocks into smaller rocks, and collect the crystals they drop.
// The 3D view is rendered into the same text cell grid the terminal uses, with a depth buffer, so rocks hide each other correctly.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "app_bright.h"
#include "a11_keys.h"
#include "status_led.h"
#include "app_switch.h"
#include "display.h"
#include "esp_attr.h"
#include "esp_freertos_hooks.h"
#include "esp_heap_caps.h"
#include "soc/soc.h"
#include "soc/spi_reg.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include "launcher_guard.h"
#include "settings.h"
#include "touch.h"

static const char *TAG = "asciiroids";

#define NEAR 0.4f
#define PI_F 3.14159265f
#define MAXROCK 44
#define MAXGEM 24
#define MAXBOLT 10
#define MAXPART 110
#define NSTAR 150
#define SKY 300.0f          // stars wrap inside a cube this wide around the ship
#define NMESH_BIG 2
#define NMESH_SMALL 4

// HID usages used by the game
#define K_A 4
#define K_D 7
#define K_B 5
#define K_C 6
#define K_K 14
#define K_R 21
#define K_Z 29
#define K_BKSP 42
#define K_TAB 43
#define K_BSLASH 49
#define K_APOS 52
#define K_SLASH 56
#define K_CAPS 57
#define K_E 8
#define K_F 9
#define K_P 19
#define K_Q 20
#define K_S 22
#define K_W 26
#define K_ENTER 40
#define K_SPACE 44
#define K_RIGHT 79
#define K_LEFT 80
#define K_DOWN 81
#define K_UP 82

// ---------- text grid and depth buffer
static int cols, rows, cell_w, cell_h;
static float focC, focR, midC, midR;
static uint16_t *g_ch, *g_col;
static float *g_z;
static terminal_cell_t *front;

enum { H_ROCK, H_GEM, H_LASER, H_STAR, H_SPARK, H_HUD, H_RED, H_GOLD, H_COUNT };
static uint16_t PAL[H_COUNT][4];
static const uint8_t HUE_RGB[H_COUNT][3] = {{205, 185, 150}, {80, 240, 255}, {130, 255, 110}, {170, 190, 230}, {255, 170, 70}, {110, 255, 140}, {255, 80, 70}, {255, 215, 80}};
static const float LVL_MUL[4] = {0.35f, 0.58f, 0.8f, 1.0f};
#define COL(h, l) (PAL[h][l])

static inline int lvl_for(float z) { return z < 70 ? 3 : z < 150 ? 2 : z < 300 ? 1 : 0; }

static inline void plot(int c, int r, float z, char ch, uint16_t col) {
    if (c < 0 || c >= cols || r < 0 || r >= rows) return;
    int i = r * cols + c;
    if (z < g_z[i]) { g_z[i] = z; g_ch[i] = (uint16_t)ch; g_col[i] = col; }
}

static void put_text(int c, int r, const char *s, uint16_t col) {
    if (r < 0 || r >= rows) return;
    for (int i = 0; s[i]; i++) {
        int x = c + i;
        if (x < 0 || x >= cols || s[i] == ' ') continue;
        int k = r * cols + x;
        g_ch[k] = (uint16_t)s[i]; g_col[k] = col; g_z[k] = -1.0f;
    }
}

// One cell by code point, for the box drawing and block characters the font has above 127.
static void put_cp(int c, int r, uint16_t cp, uint16_t col) {
    if (c < 0 || c >= cols || r < 0 || r >= rows) return;
    int k = r * cols + c;
    g_ch[k] = cp; g_col[k] = col; g_z[k] = -1.0f;
}

// Same as put_text but the gaps between words are cleared too, for HUD lines and boxes.
static void put_line(int c, int r, const char *s, uint16_t col) {
    if (r < 0 || r >= rows) return;
    for (int i = 0; s[i]; i++) {
        int x = c + i;
        if (x < 0 || x >= cols) continue;
        int k = r * cols + x;
        g_ch[k] = (uint16_t)s[i]; g_col[k] = col; g_z[k] = -1.0f;
    }
}

// ---------- small helpers
static uint32_t rng = 2463534242u;
static inline uint32_t rnd32(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }
static inline float frand(void) { return (rnd32() & 0xFFFFFF) / 16777216.0f; }
static inline float frange(float a, float b) { return a + (b - a) * frand(); }
static inline float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
static void norm3(float *a) { float l = sqrtf(dot3(a, a)); if (l > 1e-9f) { a[0] /= l; a[1] /= l; a[2] /= l; } }
static void rnd_dir(float *d) {
    float l;
    do { d[0] = frange(-1, 1); d[1] = frange(-1, 1); d[2] = frange(-1, 1); l = dot3(d, d); } while (l > 1.0f || l < 0.01f);
    norm3(d);
}

// ---------- meshes
typedef struct { float *v; uint16_t *f; int n, m; float maxr; } Mesh;
static Mesh rock_big[NMESH_BIG], rock_small[NMESH_SMALL], gem_mesh;

static void orient_faces(Mesh *m) {
    for (int i = 0; i < m->m; i++) {
        uint16_t *t = &m->f[i * 3];
        const float *a = &m->v[t[0] * 3], *b = &m->v[t[1] * 3], *c = &m->v[t[2] * 3];
        float u[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, w[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
        float n[3] = {u[1] * w[2] - u[2] * w[1], u[2] * w[0] - u[0] * w[2], u[0] * w[1] - u[1] * w[0]};
        float cen[3] = {a[0] + b[0] + c[0], a[1] + b[1] + c[1], a[2] + b[2] + c[2]};
        if (dot3(n, cen) < 0) { uint16_t x = t[1]; t[1] = t[2]; t[2] = x; }
    }
    m->maxr = 0;
    for (int i = 0; i < m->n; i++) { float l = sqrtf(dot3(&m->v[i * 3], &m->v[i * 3])); if (l > m->maxr) m->maxr = l; }
}

static void build_rock(Mesh *m, int sub) {
    static const int BASE_F[20][3] = {{0, 11, 5}, {0, 5, 1}, {0, 1, 7}, {0, 7, 10}, {0, 10, 11}, {1, 5, 9}, {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
                                      {3, 9, 4}, {3, 4, 2}, {3, 2, 6}, {3, 6, 8}, {3, 8, 9}, {4, 9, 5}, {2, 4, 11}, {6, 2, 10}, {8, 6, 7}, {9, 8, 1}};
    const float t = 1.618034f;
    float (*v)[3] = malloc(sizeof(float) * 3 * 170);
    uint16_t (*f)[3] = malloc(sizeof(uint16_t) * 3 * 330);
    uint16_t (*nf)[3] = malloc(sizeof(uint16_t) * 3 * 330);
    struct { uint16_t a, b, idx; } cache[260];
    int nv = 12, nfc = 20, nc;
    float bv[12][3] = {{-1, t, 0}, {1, t, 0}, {-1, -t, 0}, {1, -t, 0}, {0, -1, t}, {0, 1, t}, {0, -1, -t}, {0, 1, -t}, {t, 0, -1}, {t, 0, 1}, {-t, 0, -1}, {-t, 0, 1}};
    for (int i = 0; i < 12; i++) { memcpy(v[i], bv[i], 12); norm3(v[i]); }
    for (int i = 0; i < 20; i++) for (int k = 0; k < 3; k++) f[i][k] = (uint16_t)BASE_F[i][k];
    for (int s = 0; s < sub; s++) {
        nc = 0;
        int nn = 0;
        for (int i = 0; i < nfc; i++) {
            uint16_t mid[3];
            for (int k = 0; k < 3; k++) {
                uint16_t a = f[i][k], b = f[i][(k + 1) % 3], lo = a < b ? a : b, hi = a < b ? b : a;
                int found = -1;
                for (int j = 0; j < nc; j++) if (cache[j].a == lo && cache[j].b == hi) { found = cache[j].idx; break; }
                if (found < 0) {
                    v[nv][0] = v[a][0] + v[b][0]; v[nv][1] = v[a][1] + v[b][1]; v[nv][2] = v[a][2] + v[b][2];
                    norm3(v[nv]);
                    cache[nc].a = lo; cache[nc].b = hi; cache[nc].idx = (uint16_t)nv; nc++;
                    found = nv++;
                }
                mid[k] = (uint16_t)found;
            }
            uint16_t a = f[i][0], b = f[i][1], c = f[i][2];
            uint16_t q[4][3] = {{a, mid[0], mid[2]}, {b, mid[1], mid[0]}, {c, mid[2], mid[1]}, {mid[0], mid[1], mid[2]}};
            for (int j = 0; j < 4; j++) { nf[nn][0] = q[j][0]; nf[nn][1] = q[j][1]; nf[nn][2] = q[j][2]; nn++; }
        }
        memcpy(f, nf, sizeof(uint16_t) * 3 * nn);
        nfc = nn;
    }
    // lumpy shape, a few bumps plus a little noise, and stretched unevenly
    float bd[4][3], ba[4], sc[3] = {frange(0.85f, 1.15f), frange(0.85f, 1.15f), frange(0.85f, 1.15f)};
    for (int k = 0; k < 4; k++) { rnd_dir(bd[k]); ba[k] = frange(0.1f, 0.3f); }
    m->n = nv; m->m = nfc;
    m->v = malloc(sizeof(float) * 3 * nv);
    m->f = malloc(sizeof(uint16_t) * 3 * nfc);
    for (int i = 0; i < nv; i++) {
        float r = 0.8f;
        for (int k = 0; k < 4; k++) { float d = dot3(v[i], bd[k]); if (d > 0) r += ba[k] * d; }
        r += frange(-0.06f, 0.06f);
        for (int k = 0; k < 3; k++) m->v[i * 3 + k] = v[i][k] * r * sc[k];
    }
    memcpy(m->f, f, sizeof(uint16_t) * 3 * nfc);
    orient_faces(m);
    free(v); free(f); free(nf);
}

static void build_gem(Mesh *m) {
    static const float V[6][3] = {{0, 1.7f, 0}, {0, -1.7f, 0}, {1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}};
    static const uint16_t F[8][3] = {{0, 2, 4}, {0, 4, 3}, {0, 3, 5}, {0, 5, 2}, {1, 4, 2}, {1, 3, 4}, {1, 5, 3}, {1, 2, 5}};
    m->n = 6; m->m = 8;
    m->v = malloc(sizeof(float) * 18);
    m->f = malloc(sizeof(uint16_t) * 24);
    memcpy(m->v, V, sizeof V);
    memcpy(m->f, F, sizeof F);
    orient_faces(m);
}

// ---------- ship and world
typedef struct { float p[3], v[3], rad, ax, ay, az, sx, sy, sz, flash; int8_t size, mesh, hp; bool alive; } Rock;
typedef struct { float p[3], v[3], rot, age; bool alive; } Gem;
typedef struct { float p[3], d[3], life; bool alive; } Bolt;
typedef struct { float p[3], v[3], life, max; uint8_t hue; bool alive; } Part;

static struct {
    float p[3], v[3], r[3], u[3], f[3];
    float hull, throttle, inv, cd, sx, sy, roll_s;
} ship;

static Rock rocks[MAXROCK];
static Gem gems[MAXGEM];
static Bolt bolts[MAXBOLT];
static Part parts[MAXPART];
static float stars[NSTAR][3];
static uint8_t star_b[NSTAR];

typedef enum { ST_TITLE, ST_PLAY, ST_PAUSE, ST_DEAD, ST_KEYS } state_t;
static state_t state = ST_TITLE;
static state_t keys_from = ST_TITLE;   // the screen the keys list was opened from
static state_t eff_state(void) { return state == ST_KEYS ? keys_from : state; }

// ---------- keys
// Every action has up to three keys and all of them work. The keys list changes one slot at a time, the others stay.
enum { A_UP, A_DOWN, A_LEFT, A_RIGHT, A_ROLL_L, A_ROLL_R, A_THR_UP, A_THR_DN, A_THR_ZERO, A_BOOST, A_FIRE, A_AUTO, A_PAUSE, A_CROSS, A_COUNT };
#define NSLOT 3
static const char *const ACT_NAME[A_COUNT] = {"Pitch up", "Pitch down", "Turn left", "Turn right", "Roll left", "Roll right", "Throttle up", "Throttle down", "Throttle zero", "Boost", "Fire", "Auto fire", "Pause", "Crosshair"};
static const uint16_t DEF_KEYS[A_COUNT][NSLOT] = {
    {K_UP, 0, 0}, {K_DOWN, 0, 0}, {K_LEFT, 0, 0}, {K_RIGHT, 0, 0},
    {K_A, K_SLASH, 0}, {K_D, K_CAPS, 0},
    {K_W, K_BSLASH, K_TAB}, {K_S, K_APOS, A11_HID_LEFT_SHIFT}, {K_Z, K_BKSP, 0},
    {K_B, A11_HID_LEFT_CTRL, 0}, {K_SPACE, K_ENTER, 0}, {K_F, 0, 0}, {K_P, 0, 0}, {K_C, 0, 0}};
static uint16_t bind[A_COUNT][NSLOT];
static int kb_sel, kb_slot;
static bool kb_wait;
static char kb_msg[48];

static bool act_down(int a) {
    for (int s = 0; s < NSLOT; s++) if (bind[a][s] && a11_keys_down(bind[a][s])) return true;
    return false;
}
static bool act_hit(int a, uint16_t code) {
    for (int s = 0; s < NSLOT; s++) if (bind[a][s] && bind[a][s] == code) return true;
    return false;
}
static void bind_set(int a, int s, uint16_t code) {
    bind[a][s] = code;
    char k[8];
    snprintf(k, sizeof k, "k%02d%d", a, s);
    settings_set(k, code);
}
static void binds_load(void) {
    for (int a = 0; a < A_COUNT; a++) for (int s = 0; s < NSLOT; s++) {
        char k[8];
        snprintf(k, sizeof k, "k%02d%d", a, s);
        int v = settings_get(k, DEF_KEYS[a][s]);
        bind[a][s] = (v < 0 || v > 0xFF) ? DEF_KEYS[a][s] : (uint16_t)v;
    }
}
static int score, hiscore, level, collected, rock_target;
static bool autofire, boosting;
static float flash, shake, gem_timer, play_time;
static char msg[40];
static char start_why[40];   // why the cyberdeck last started, shown on the title screen
static char start_why2[64], start_why3[64], start_why4[64];
static int xh_mode;   // crosshair: 0 full, 1 plus only, 2 none, saved  // after a crash, which parts had stopped running, see the crash recorder below

// ---------- crash recorder
// A small task writes, every 250 ms, how long ago each part last made progress into memory that survives a watchdog restart.
// After a crash the title screen shows it: the game loop, the screen task and the idle task of each core.
static volatile uint32_t loop_count, idle_count[2];
static volatile uint8_t loop_stage;   // 1 keys, 2 update, 3 render, 4 draw to screen, 5 waiting
static RTC_NOINIT_ATTR struct { uint32_t magic; uint16_t loop_ms, disp_ms, idle0_ms, idle1_ms; uint8_t stage, state, dstage; uint16_t speed, derrs, heap_k, heapmin_k; int16_t derr; uint32_t spi_cmd, spi_raw, spi_ena, spi_st; } rec;
#define REC_MAGIC 0x41534349u
static bool idle_hook0(void) { idle_count[0]++; return true; }
static bool idle_hook1(void) { idle_count[1]++; return true; }
static void monitor_task(void *arg) {
    uint32_t last[4] = {0, 0, 0, 0};
    int64_t moved[4];
    int64_t t0 = esp_timer_get_time();
    for (int i = 0; i < 4; i++) moved[i] = t0;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(250));
        int64_t now = esp_timer_get_time();
        uint32_t cur[4] = {loop_count, display_frames(), idle_count[0], idle_count[1]};
        uint16_t age[4];
        for (int i = 0; i < 4; i++) {
            if (cur[i] != last[i]) { last[i] = cur[i]; moved[i] = now; }
            int64_t ms = (now - moved[i]) / 1000;
            age[i] = ms > 65000 ? 65000 : (uint16_t)ms;
        }
        rec.loop_ms = age[0]; rec.disp_ms = age[1]; rec.idle0_ms = age[2]; rec.idle1_ms = age[3];
        rec.stage = loop_stage; rec.state = (uint8_t)state;
        float sp = sqrtf(dot3(ship.v, ship.v));
        rec.speed = (uint16_t)(sp > 60000 ? 60000 : sp);
        uint8_t ds; uint32_t de; int dl;
        display_debug(&ds, &de, &dl);
        rec.dstage = ds; rec.derrs = (uint16_t)(de > 65000 ? 65000 : de); rec.derr = (int16_t)dl;
        rec.heap_k = (uint16_t)(heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024);
        rec.heapmin_k = (uint16_t)(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL) / 1024);
        rec.spi_cmd = REG_READ(SPI_CMD_REG(2)); rec.spi_raw = REG_READ(SPI_DMA_INT_RAW_REG(2)); rec.spi_ena = REG_READ(SPI_DMA_INT_ENA_REG(2)); rec.spi_st = REG_READ(SPI_DMA_INT_ST_REG(2));
        rec.magic = REC_MAGIC;
    }
}
static float msg_t;

static const float ROCK_RAD[3] = {10.0f, 5.0f, 2.4f};
static const int ROCK_HP[3] = {4, 2, 1};
static const int ROCK_DMG[3] = {30, 15, 6};
static const int ROCK_PTS[3] = {20, 50, 100};
static const float LIGHT_W[3] = {0.5f, 0.7f, 0.45f};

static void say(const char *s) { snprintf(msg, sizeof msg, "%s", s); msg_t = 2.0f; }

static void rotate_ship(float yaw, float pitch, float roll) {
    float c, n;
    if (yaw != 0) { c = cosf(yaw); n = sinf(yaw); for (int i = 0; i < 3; i++) { float f = ship.f[i], r = ship.r[i]; ship.f[i] = f * c + r * n; ship.r[i] = r * c - f * n; } }
    if (pitch != 0) { c = cosf(pitch); n = sinf(pitch); for (int i = 0; i < 3; i++) { float f = ship.f[i], u = ship.u[i]; ship.f[i] = f * c + u * n; ship.u[i] = u * c - f * n; } }
    if (roll != 0) { c = cosf(roll); n = sinf(roll); for (int i = 0; i < 3; i++) { float r = ship.r[i], u = ship.u[i]; ship.r[i] = r * c + u * n; ship.u[i] = u * c - r * n; } }
    norm3(ship.f);
    float d = dot3(ship.r, ship.f);
    for (int i = 0; i < 3; i++) ship.r[i] -= ship.f[i] * d;
    norm3(ship.r);
    d = dot3(ship.u, ship.f);
    float d2 = dot3(ship.u, ship.r);
    for (int i = 0; i < 3; i++) ship.u[i] -= ship.f[i] * d + ship.r[i] * d2;
    norm3(ship.u);
}

static void burst(const float *p, int n, float speed, int hue, float spread) {
    for (int i = 0; i < n; i++) {
        Part *q = NULL;
        for (int j = 0; j < MAXPART; j++) if (!parts[j].alive) { q = &parts[j]; break; }
        if (!q) return;
        float d[3];
        rnd_dir(d);
        float sp = speed * frange(0.3f, 1.0f);
        for (int k = 0; k < 3; k++) { q->p[k] = p[k] + d[k] * spread * 0.3f; q->v[k] = d[k] * sp; }
        q->life = 0; q->max = frange(0.4f, 1.1f); q->hue = (uint8_t)hue; q->alive = true;
    }
}

static Rock *spawn_rock(int size, const float *p, const float *v) {
    for (int i = 0; i < MAXROCK; i++) if (!rocks[i].alive) {
        Rock *a = &rocks[i];
        memset(a, 0, sizeof *a);
        a->alive = true; a->size = (int8_t)size;
        a->rad = ROCK_RAD[size] * frange(0.85f, 1.2f);
        a->hp = (int8_t)ROCK_HP[size];
        a->mesh = (int8_t)(size == 0 ? rnd32() % NMESH_BIG : rnd32() % NMESH_SMALL);
        for (int k = 0; k < 3; k++) { a->p[k] = p[k]; a->v[k] = v[k]; }
        a->ax = frange(0, 6.28f); a->ay = frange(0, 6.28f); a->az = frange(0, 6.28f);
        a->sx = frange(-0.8f, 0.8f); a->sy = frange(-0.8f, 0.8f); a->sz = frange(-0.8f, 0.8f);
        return a;
    }
    return NULL;
}

static void spawn_gem(const float *p, const float *v) {
    for (int i = 0; i < MAXGEM; i++) if (!gems[i].alive) {
        Gem *g = &gems[i];
        memset(g, 0, sizeof *g);
        g->alive = true;
        for (int k = 0; k < 3; k++) { g->p[k] = p[k]; g->v[k] = v[k]; }
        return;
    }
}

static int rocks_alive(void) { int n = 0; for (int i = 0; i < MAXROCK; i++) n += rocks[i].alive; return n; }
static int gems_alive(void) { int n = 0; for (int i = 0; i < MAXGEM; i++) n += gems[i].alive; return n; }

static void spawn_far_rock(float dmin, float dmax) {
    float d[3];
    rnd_dir(d);
    if (dot3(d, ship.f) < -0.3f && frand() < 0.6f) { for (int k = 0; k < 3; k++) d[k] = -d[k]; }   // lean ahead of the ship
    float dist = frange(dmin, dmax), p[3], v[3], vd[3];
    rnd_dir(vd);
    float sp = frange(1.0f, 5.0f) * (1.0f + 0.12f * level);
    for (int k = 0; k < 3; k++) { p[k] = ship.p[k] + d[k] * dist; v[k] = vd[k] * sp; }
    int size = frand() < 0.5f ? 0 : frand() < 0.6f ? 1 : 2;
    spawn_rock(size, p, v);
}

static void spawn_gem_cluster(void) {
    float d[3], c[3];
    rnd_dir(d);
    if (dot3(d, ship.f) < 0) for (int k = 0; k < 3; k++) d[k] = -d[k];
    float dist = frange(120, 240);
    for (int k = 0; k < 3; k++) c[k] = ship.p[k] + d[k] * dist;
    int n = 3 + (int)(rnd32() % 3);
    for (int i = 0; i < n; i++) {
        float o[3], p[3], z[3] = {0, 0, 0};
        rnd_dir(o);
        for (int k = 0; k < 3; k++) p[k] = c[k] + o[k] * frange(2, 12);
        spawn_gem(p, z);
    }
}

static void break_rock(Rock *a) {
    a->alive = false;
    int sz = a->size;
    score += ROCK_PTS[sz] * level;
    burst(a->p, sz == 0 ? 30 : sz == 1 ? 18 : 10, sz == 0 ? 16 : 12, H_SPARK, a->rad);
    burst(a->p, sz == 0 ? 14 : 8, 8, H_ROCK, a->rad);
    if (sz < 2) {
        int k = sz == 0 ? 3 : 2;
        for (int i = 0; i < k; i++) {
            float d[3], p[3], v[3];
            rnd_dir(d);
            for (int j = 0; j < 3; j++) { p[j] = a->p[j] + d[j] * a->rad * 0.5f; v[j] = a->v[j] + d[j] * frange(4, 11); }
            spawn_rock(sz + 1, p, v);
        }
    }
    int ng = sz == 0 ? 2 : sz == 1 ? (frand() < 0.6f ? 1 : 0) : (frand() < 0.7f ? 1 : 0);
    for (int i = 0; i < ng; i++) {
        float d[3], p[3], v[3];
        rnd_dir(d);
        for (int j = 0; j < 3; j++) { p[j] = a->p[j] + d[j] * a->rad * 0.4f; v[j] = a->v[j] * 0.3f + d[j] * frange(2, 6); }
        spawn_gem(p, v);
    }
}

static void game_reset(void) {
    memset(rocks, 0, sizeof rocks); memset(gems, 0, sizeof gems); memset(bolts, 0, sizeof bolts); memset(parts, 0, sizeof parts);
    memset(&ship, 0, sizeof ship);
    ship.r[0] = 1; ship.u[1] = 1; ship.f[2] = -1;
    ship.hull = 100; ship.throttle = 0.3f; ship.inv = 1.0f;
    score = 0; level = 1; collected = 0; flash = 0; shake = 0; gem_timer = 4; play_time = 0; msg_t = 0;
    rock_target = 22;
    for (int i = 0; i < 16; i++) spawn_far_rock(50, 330);
    for (int i = 0; i < 8; i++) {   // some close ahead so the first seconds have something to shoot
        float d[3] = {ship.f[0] + frange(-0.35f, 0.35f), ship.f[1] + frange(-0.3f, 0.3f), ship.f[2] + frange(-0.35f, 0.35f)}, p[3], v[3], vd[3];
        norm3(d);
        rnd_dir(vd);
        float dist = frange(60, 200);
        for (int k = 0; k < 3; k++) { p[k] = ship.p[k] + d[k] * dist; v[k] = vd[k] * frange(1, 4); }
        spawn_rock(frand() < 0.5f ? 0 : 1, p, v);
    }
    spawn_gem_cluster();
    for (int i = 0; i < NSTAR; i++) { for (int k = 0; k < 3; k++) stars[i][k] = frand() * SKY; star_b[i] = (uint8_t)(rnd32() & 3); }
}

// ---------- camera and rasteriser
static inline void to_cam(const float *w, float *c) {
    float d0 = w[0] - ship.p[0], d1 = w[1] - ship.p[1], d2 = w[2] - ship.p[2];
    c[0] = d0 * ship.r[0] + d1 * ship.r[1] + d2 * ship.r[2];
    c[1] = d0 * ship.u[0] + d1 * ship.u[1] + d2 * ship.u[2];
    c[2] = d0 * ship.f[0] + d1 * ship.f[1] + d2 * ship.f[2];
}
static inline void dir_cam(const float *d, float *c) {
    c[0] = d[0] * ship.r[0] + d[1] * ship.r[1] + d[2] * ship.r[2];
    c[1] = d[0] * ship.u[0] + d[1] * ship.u[1] + d[2] * ship.u[2];
    c[2] = d[0] * ship.f[0] + d[1] * ship.f[1] + d[2] * ship.f[2];
}

static const char RAMP[] = " .:-=+*#%@";

static void fill_tri(float ax, float ay, float az, float bx, float by, float bz, float cx, float cy, float cz, char ch, uint16_t col) {
    float ia = 1.0f / az, ib = 1.0f / bz, ic = 1.0f / cz;
    float x0 = midC + ax * ia * focC, y0 = midR - ay * ia * focR;
    float x1 = midC + bx * ib * focC, y1 = midR - by * ib * focR;
    float x2 = midC + cx * ic * focC, y2 = midR - cy * ic * focR;
    float minx = fminf(x0, fminf(x1, x2)), maxx = fmaxf(x0, fmaxf(x1, x2));
    float miny = fminf(y0, fminf(y1, y2)), maxy = fmaxf(y0, fmaxf(y1, y2));
    int c0 = (int)floorf(minx - 0.5f), c1 = (int)ceilf(maxx - 0.5f), r0 = (int)floorf(miny - 0.5f), r1 = (int)ceilf(maxy - 0.5f);
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 > cols - 1) c1 = cols - 1;
    if (r1 > rows - 1) r1 = rows - 1;
    float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
    if (fabsf(area) < 1e-5f) return;
    float inv = 1.0f / area;
    for (int r = r0; r <= r1; r++) {
        float py = r + 0.5f;
        for (int c = c0; c <= c1; c++) {
            float px = c + 0.5f;
            float w0 = ((x1 - px) * (y2 - py) - (x2 - px) * (y1 - py)) * inv;
            float w1 = ((x2 - px) * (y0 - py) - (x0 - px) * (y2 - py)) * inv;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            plot(c, r, 1.0f / (w0 * ia + w1 * ib + w2 * ic), ch, col);
        }
    }
}

static void fill_tri_clipped(const float *a, const float *b, const float *c, char ch, uint16_t col) {
    const float *P[3] = {a, b, c};
    float out[4][3];
    int n = 0;
    for (int i = 0; i < 3; i++) {
        const float *p = P[i], *q = P[(i + 1) % 3];
        bool pin = p[2] >= NEAR, qin = q[2] >= NEAR;
        if (pin && n < 4) { memcpy(out[n], p, 12); n++; }
        if (pin != qin && n < 4) {
            float t = (NEAR - p[2]) / (q[2] - p[2]);
            out[n][0] = p[0] + (q[0] - p[0]) * t; out[n][1] = p[1] + (q[1] - p[1]) * t; out[n][2] = NEAR; n++;
        }
    }
    for (int i = 1; i + 1 < n; i++) fill_tri(out[0][0], out[0][1], out[0][2], out[i][0], out[i][1], out[i][2], out[i + 1][0], out[i + 1][1], out[i + 1][2], ch, col);
}

static char slope_ch(float dc, float dr) {
    float px = fabsf(dc) * cell_w, py = fabsf(dr) * cell_h;
    if (py < px * 0.4f) return '-';
    if (py > px * 2.4f) return '|';
    return (dc * dr > 0) ? '\\' : '/';
}

// ch 0 means pick the character from the slope. dotch is used when the line is shorter than a cell.
static void draw_line(float x0, float y0, float z0, float x1, float y1, float z1, uint16_t col, char ch, char dotch, float zb) {
    if (z0 < NEAR && z1 < NEAR) return;
    if (z0 < NEAR) { float t = (NEAR - z0) / (z1 - z0); x0 += (x1 - x0) * t; y0 += (y1 - y0) * t; z0 = NEAR; }
    else if (z1 < NEAR) { float t = (NEAR - z1) / (z0 - z1); x1 += (x0 - x1) * t; y1 += (y0 - y1) * t; z1 = NEAR; }
    float i0 = 1.0f / z0, i1 = 1.0f / z1;
    float c0 = midC + x0 * i0 * focC, r0 = midR - y0 * i0 * focR, c1 = midC + x1 * i1 * focC, r1 = midR - y1 * i1 * focR;
    float dc = c1 - c0, dr = r1 - r0, n = fmaxf(fabsf(dc), fabsf(dr));
    if (n < 0.8f) { plot((int)floorf(c0), (int)floorf(r0), z0 + zb, dotch, col); return; }
    char use = ch ? ch : slope_ch(dc, dr);
    int steps = (int)ceilf(n);
    if (steps > 200) steps = 200;
    for (int k = 0; k <= steps; k++) {
        float t = (float)k / steps, iz = i0 + (i1 - i0) * t;
        plot((int)floorf(c0 + dc * t), (int)floorf(r0 + dr * t), 1.0f / iz + zb, use, col);
    }
}

static float TV[3 * 170];
static float LC[3];   // light direction in camera space
static float CAMSIGN = 1;

static void draw_mesh(const Mesh *m, const float *M, const float *t, int hue, float emis, int min_lvl, bool hot) {
    for (int i = 0; i < m->n; i++) {
        const float *v = &m->v[i * 3];
        TV[i * 3] = M[0] * v[0] + M[1] * v[1] + M[2] * v[2] + t[0];
        TV[i * 3 + 1] = M[3] * v[0] + M[4] * v[1] + M[5] * v[2] + t[1];
        TV[i * 3 + 2] = M[6] * v[0] + M[7] * v[1] + M[8] * v[2] + t[2];
    }
    for (int i = 0; i < m->m; i++) {
        const float *a = &TV[m->f[i * 3] * 3], *b = &TV[m->f[i * 3 + 1] * 3], *c = &TV[m->f[i * 3 + 2] * 3];
        if (a[2] < NEAR && b[2] < NEAR && c[2] < NEAR) continue;
        float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2], vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
        float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
        if (CAMSIGN * (nx * a[0] + ny * a[1] + nz * a[2]) >= 0) continue;   // faces away
        float len = sqrtf(nx * nx + ny * ny + nz * nz);
        if (len < 1e-9f) continue;
        float ndl = CAMSIGN * (nx * LC[0] + ny * LC[1] + nz * LC[2]) / len;
        float sh = emis + (1.0f - emis) * (ndl > 0 ? ndl : 0);
        int idx = 1 + (int)(sh * 9.0f);
        if (idx > 9) idx = 9;
        float zc = (a[2] + b[2] + c[2]) * 0.3333f;
        int lv = lvl_for(zc);
        if (lv < min_lvl) lv = min_lvl;
        uint16_t col = hot ? COL(H_RED, lv) : COL(hue, lv);
        if (a[2] >= NEAR && b[2] >= NEAR && c[2] >= NEAR) fill_tri(a[0], a[1], a[2], b[0], b[1], b[2], c[0], c[1], c[2], RAMP[idx], col);
        else fill_tri_clipped(a, b, c, RAMP[idx], col);
    }
}

static void euler_mat(float ax, float ay, float az, float *R) {
    float cx = cosf(ax), sx = sinf(ax), cy = cosf(ay), sy = sinf(ay), cz = cosf(az), sz = sinf(az);
    R[0] = cz * cy; R[1] = cz * sy * sx - sz * cx; R[2] = cz * sy * cx + sz * sx;
    R[3] = sz * cy; R[4] = sz * sy * sx + cz * cx; R[5] = sz * sy * cx - cz * sx;
    R[6] = -sy;     R[7] = cy * sx;                R[8] = cy * cx;
}

// M = camera rows (r, u, f) times the object rotation, scaled
static void obj_matrix(float ax, float ay, float az, float scale, float *M) {
    float R[9];
    euler_mat(ax, ay, az, R);
    const float *C[3] = {ship.r, ship.u, ship.f};
    for (int i = 0; i < 3; i++) for (int j = 0; j < 3; j++) M[i * 3 + j] = scale * (C[i][0] * R[j] + C[i][1] * R[3 + j] + C[i][2] * R[6 + j]);
}

// ---------- render
static float wrap_sky(float x) { x = fmodf(x, SKY); if (x < 0) x += SKY; if (x >= SKY * 0.5f) x -= SKY; return x; }

static void render_world(void) {
    float sp = sqrtf(dot3(ship.v, ship.v));
    // stars, drawn as short streaks along the direction of travel when moving
    for (int i = 0; i < NSTAR; i++) {
        float rel[3], c[3], w[3];
        for (int k = 0; k < 3; k++) rel[k] = wrap_sky(stars[i][k] - ship.p[k]);
        for (int k = 0; k < 3; k++) w[k] = ship.p[k] + rel[k];
        to_cam(w, c);
        if (c[2] < NEAR) continue;
        float tail[3] = {rel[0] + ship.v[0] * 0.04f, rel[1] + ship.v[1] * 0.04f, rel[2] + ship.v[2] * 0.04f}, t2[3];
        for (int k = 0; k < 3; k++) w[k] = ship.p[k] + tail[k];
        to_cam(w, t2);
        int lv = star_b[i];
        draw_line(c[0], c[1], c[2], t2[0], t2[1], t2[2], COL(H_STAR, lv), sp > 25 ? 0 : '.', star_b[i] > 1 ? '+' : '.', 5.0f);
    }
    // rocks
    for (int i = 0; i < MAXROCK; i++) {
        Rock *a = &rocks[i];
        if (!a->alive) continue;
        float c[3];
        to_cam(a->p, c);
        if (c[2] + a->rad < NEAR || c[2] - a->rad > 650) continue;
        float pr = a->rad / (c[2] > NEAR ? c[2] : NEAR);
        if (c[2] > a->rad) {
            float sc = midC + c[0] / c[2] * focC, sr = midR - c[1] / c[2] * focR;
            float mc = pr * focC + 2, mr = pr * focR + 2;
            if (sc < -mc || sc > cols + mc || sr < -mr || sr > rows + mr) continue;
            if (pr * focR < 0.7f) { plot((int)floorf(sc), (int)floorf(sr), c[2], 'o', COL(H_ROCK, lvl_for(c[2]))); continue; }
        }
        float M[9];
        obj_matrix(a->ax, a->ay, a->az, a->rad, M);
        draw_mesh(a->size == 0 ? &rock_big[a->mesh] : &rock_small[a->mesh], M, c, H_ROCK, 0.12f, 0, a->flash > 0);
    }
    // crystals
    for (int i = 0; i < MAXGEM; i++) {
        Gem *g = &gems[i];
        if (!g->alive) continue;
        if (g->age > 50 && ((int)(g->age * 4) & 1)) continue;   // blinks before it fades
        float c[3];
        to_cam(g->p, c);
        if (c[2] < NEAR || c[2] > 500) continue;
        float sc = midC + c[0] / c[2] * focC, sr = midR - c[1] / c[2] * focR;
        if (sc < -4 || sc > cols + 4 || sr < -4 || sr > rows + 4) continue;
        if (1.7f / c[2] * focR < 1.0f) { plot((int)floorf(sc), (int)floorf(sr), c[2], ((int)(g->age * 5) & 1) ? '*' : '$', COL(H_GEM, 3)); continue; }
        float M[9];
        obj_matrix(g->rot, g->rot * 0.7f, 0, 1.0f, M);
        draw_mesh(&gem_mesh, M, c, H_GEM, 0.45f, 2, false);
    }
    // laser bolts
    for (int i = 0; i < MAXBOLT; i++) {
        Bolt *b = &bolts[i];
        if (!b->alive) continue;
        float tail[3], c0[3], c1[3];
        for (int k = 0; k < 3; k++) tail[k] = b->p[k] - b->d[k] * 9.0f;
        to_cam(b->p, c0);
        to_cam(tail, c1);
        draw_line(c0[0], c0[1], c0[2], c1[0], c1[1], c1[2], COL(H_LASER, 3), 0, '*', -0.5f);
    }
    // sparks and debris
    for (int i = 0; i < MAXPART; i++) {
        Part *q = &parts[i];
        if (!q->alive) continue;
        float c[3];
        to_cam(q->p, c);
        if (c[2] < NEAR) continue;
        float f = 1.0f - q->life / q->max;
        plot((int)floorf(midC + c[0] / c[2] * focC), (int)floorf(midR - c[1] / c[2] * focR), c[2] - 0.3f, f > 0.66f ? '*' : f > 0.33f ? '+' : '.', COL(q->hue, f > 0.5f ? 3 : 1));
    }
}

static void render_hud(void) {
    char b[64];
    uint16_t hud = COL(H_HUD, 3), gold = COL(H_GOLD, 3), red = COL(H_RED, 3), cy = COL(H_GEM, 3);
    // crosshair
    int cx = cols / 2, cr = rows / 2;
    bool end_screen = eff_state() == ST_DEAD;   // no crosshair under the end screen text
    if (xh_mode == 0 && !end_screen) {
        put_text(cx - 3, cr, "-", hud);
        put_text(cx + 1, cr, "-", hud);
        put_text(cx - 1, cr - 2, "|", hud);
        put_text(cx - 1, cr + 2, "|", hud);
    }
    if (xh_mode <= 1 && !end_screen) put_text(cx - 1, cr, "+", hud);
    // lock brackets on the rock nearest the crosshair
    int best = -1;
    float bd = 0.012f, bc[3] = {0, 0, 0};
    for (int i = 0; i < MAXROCK; i++) {
        if (!rocks[i].alive) continue;
        float c[3];
        to_cam(rocks[i].p, c);
        if (c[2] < 6 || c[2] > 400) continue;
        float ang = (c[0] * c[0] + c[1] * c[1]) / (c[2] * c[2]);
        if (ang < bd) { bd = ang; best = i; memcpy(bc, c, 12); }
    }
    if (best >= 0) {
        int sc = (int)(midC + bc[0] / bc[2] * focC), sr = (int)(midR - bc[1] / bc[2] * focR);
        int hw = (int)(rocks[best].rad / bc[2] * focC) + 2, hh = (int)(rocks[best].rad / bc[2] * focR) + 1;
        if (hh < 1) hh = 1;
        put_text(sc - hw, sr, "[", gold);
        put_text(sc + hw, sr, "]", gold);
        snprintf(b, sizeof b, "%d", (int)bc[2]);
        put_text(sc - (int)strlen(b) / 2, sr + hh + 1, b, gold);
    }
    // arrow to the nearest crystal
    int gi = -1;
    float gb = 1e9f, gc[3] = {0, 0, 0};
    for (int i = 0; i < MAXGEM; i++) {
        if (!gems[i].alive) continue;
        float c[3];
        to_cam(gems[i].p, c);
        float d = dot3(c, c);
        if (d < gb) { gb = d; gi = i; memcpy(gc, c, 12); }
    }
    if (gi >= 0 && gb < 400.0f * 400.0f) {
        bool on = gc[2] > 1 && fabsf(gc[0] / gc[2] * focC) < cols / 2 - 3 && fabsf(gc[1] / gc[2] * focR) < rows / 2 - 3;
        snprintf(b, sizeof b, "$ %d", (int)sqrtf(gb));
        if (on) { int sc = (int)(midC + gc[0] / gc[2] * focC), sr = (int)(midR - gc[1] / gc[2] * focR); put_text(sc - 2, sr, "<", cy); put_text(sc + 2, sr, ">", cy); put_text(sc - 2, sr + 2, b, cy); }
        else {
            float dx = gc[0], dy = gc[1];
            float l = sqrtf(dx * dx + dy * dy);
            if (l < 0.01f) { dx = 0; dy = -1; l = 1; }
            dx /= l; dy /= l;
            int ec = (int)(midC + dx * (midC - 6)), er = (int)(midR - dy * (midR - 3));
            char ar = fabsf(dx) * 0.5f > fabsf(dy) ? (dx > 0 ? '>' : '<') : (dy > 0 ? '^' : 'v');
            char t[2] = {ar, 0};
            put_text(ec, er, t, cy);
            put_text(ec + 2, er, b, cy);
        }
    }
    // top lines
    snprintf(b, sizeof b, "SCORE %06d  LVL %d  GEMS %d", score, level, collected);
    put_line(1, 0, b, hud);
    snprintf(b, sizeof b, "SPD %03d", (int)sqrtf(dot3(ship.v, ship.v)));
    put_line(cols - (int)strlen(b) - 1, 0, b, hud);
    int bw = 20, fillw = (int)(ship.hull / 100.0f * bw + 0.5f);
    uint16_t hcol = ship.hull > 50 ? hud : ship.hull > 25 ? gold : red;
    char b2[24];
    put_line(1, 1, "HULL [", hcol);
    for (int i = 0; i < bw; i++) put_cp(7 + i, 1, i < fillw ? 0x2588 : 0x2591, hcol);
    snprintf(b2, sizeof b2, "] %d%%", (int)ship.hull);
    put_line(7 + bw, 1, b2, hcol);
    int tf = (int)(ship.throttle * bw + 0.5f);
    put_line(1, 2, "THR  [", hud);
    for (int i = 0; i < bw; i++) put_cp(7 + i, 2, i < tf ? 0x2588 : 0x2591, hud);
    snprintf(b2, sizeof b2, "]%s", boosting ? " BOOST" : autofire ? " AUTO" : "");
    put_line(7 + bw, 2, b2, hud);
    // message
    if (msg_t > 0) put_line((cols - (int)strlen(msg)) / 2, 4, msg, gold);
    // radar, ahead is up, objects behind are dots
    const int RW = 17, RH = 7;
    int x0 = cols - RW - 1, y0 = rows - RH - 1;
    uint16_t faint = COL(H_HUD, 0);   // dim border, edges only, the four corners stay empty
    for (int j = 1; j < RH - 1; j++) put_line(x0 + 1, y0 + j, "               ", hud);
    for (int i = 1; i < RW - 1; i++) { put_cp(x0 + i, y0, 0x2500, faint); put_cp(x0 + i, y0 + RH - 1, 0x2500, faint); }
    for (int j = 1; j < RH - 1; j++) { put_cp(x0, y0 + j, 0x2502, faint); put_cp(x0 + RW - 1, y0 + j, 0x2502, faint); }
    put_text(x0 + RW / 2, y0 + RH / 2, "+", cy);
    for (int pass = 0; pass < 2; pass++) {
        int n = pass == 0 ? MAXROCK : MAXGEM;
        for (int i = 0; i < n; i++) {
            const float *p;
            if (pass == 0) { if (!rocks[i].alive) continue; p = rocks[i].p; } else { if (!gems[i].alive) continue; p = gems[i].p; }
            float c[3];
            to_cam(p, c);
            float nx = c[0] / 350.0f, ny = c[1] / 350.0f, l = sqrtf(nx * nx + ny * ny + (c[2] / 350.0f) * (c[2] / 350.0f));
            if (l > 1) { nx /= l; ny /= l; }
            int rc = x0 + RW / 2 + (int)floorf(nx * 7.0f + 0.5f), rr = y0 + RH / 2 - (int)floorf(ny * 2.0f + 0.5f);
            if (rc <= x0 || rc >= x0 + RW - 1 || rr <= y0 || rr >= y0 + RH - 1) continue;
            put_cp(rc, rr, pass == 0 ? (c[2] >= 0 ? 0x25CF : 0xB7) : 0x25C6, pass == 0 ? COL(H_ROCK, 3) : cy);
        }
    }
}

static void draw_keys_modal(void) {
    uint16_t hud = COL(H_HUD, 3), gold = COL(H_GOLD, 3), cy = COL(H_GEM, 3);
    const int w = 58, h = A_COUNT + 7;
    int x0 = (cols - w) / 2, y0 = (rows - h) / 2;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    char blank[64];
    memset(blank, ' ', w);
    blank[w] = 0;
    for (int j = 0; j < h; j++) put_line(x0, y0 + j, blank, hud);
    put_line(x0 + 2, y0, "KEYS", gold);
    put_line(x0 + 2, y0 + 1, "Action          Key 1        Key 2        Key 3", hud);
    for (int i = 0; i < A_COUNT; i++) {
        int y = y0 + 2 + i;
        bool row = i == kb_sel;
        put_line(x0, y, row ? ">" : " ", gold);
        put_line(x0 + 2, y, ACT_NAME[i], row ? gold : hud);
        for (int s = 0; s < NSLOT; s++) {
            char t[24];
            bool cur = row && s == kb_slot;
            const char *nm = bind[i][s] ? a11_key_name(bind[i][s]) : "-";
            if (cur && kb_wait) snprintf(t, sizeof t, "[press key]");
            else if (cur) snprintf(t, sizeof t, "[%s]", nm);
            else snprintf(t, sizeof t, " %s", nm);
            put_line(x0 + 17 + s * 13, y, t, cur ? cy : hud);
        }
    }
    put_line(x0 + 2, y0 + A_COUNT + 3, "Up Down pick   Left Right slot   Enter change", hud);
    put_line(x0 + 2, y0 + A_COUNT + 4, "Backspace clear   R reset all   Esc back", hud);
    if (kb_msg[0]) put_line(x0 + 2, y0 + A_COUNT + 5, kb_msg, gold);
}

static void put_center(int cx, int r, const char *s, uint16_t col) { put_text(cx - (int)strlen(s) / 2, r, s, col); }

static void render_overlay(void) {
    uint16_t hud = COL(H_HUD, 3), gold = COL(H_GOLD, 3), red = COL(H_RED, 3);
    int cx = cols / 2, top = rows / 2 - 7;
    if (state == ST_KEYS) { draw_keys_modal(); return; }
    if (state == ST_TITLE) {
        put_center(cx, top, "A S C I I R O I D S  III", gold);
        put_center(cx, top + 1, "3D ASCII SPACE MINER", hud);
        put_center(cx, top + 3, "Shoot rocks, fly into the crystals", hud);
        put_center(cx, top + 4, "Bright key, Ctrl dims   Esc exits", hud);
        char b[40];
        snprintf(b, sizeof b, "BEST %06d", hiscore);
        put_center(cx, top + 10, b, gold);
        put_center(cx, top + 12, "ENTER launch    K keys", gold);
        put_center(cx, top + 14, start_why, COL(H_STAR, 3));
        if (start_why2[0]) put_center(cx, top + 15, start_why2, COL(H_STAR, 3));
        if (start_why3[0]) put_center(cx, top + 16, start_why3, COL(H_STAR, 3));
        if (start_why4[0]) put_center(cx, top + 17, start_why4, COL(H_STAR, 3));
    } else if (state == ST_PAUSE) {
        put_center(cx, rows / 2, "PAUSED", gold);
        put_center(cx, rows / 2 + 1, "P or ENTER resumes   K keys", hud);
    } else if (state == ST_DEAD) {
        char b[40];
        put_center(cx, top + 2, "HULL BREACH", red);
        snprintf(b, sizeof b, "SCORE %06d", score);
        put_center(cx, top + 4, b, gold);
        snprintf(b, sizeof b, "BEST  %06d", hiscore);
        put_center(cx, top + 5, b, hud);
        put_center(cx, top + 7, "ENTER fly again    K keys", gold);
    }
}

static void present(void) {
    int n = cols * rows;
    uint16_t bg = flash > 0 ? RGB565((int)(flash * 120.0f > 120 ? 120 : flash * 120.0f), 0, 0) : COLOR_BLACK;
    for (int i = 0; i < n; i++) {
        front[i].cp = g_ch[i];
        front[i].fg_color = g_col[i];
        front[i].bg_color = bg;
        front[i].attrs = 0;
    }
}

static void render(void) {
    int n = cols * rows;
    for (int i = 0; i < n; i++) { g_ch[i] = ' '; g_col[i] = 0; g_z[i] = 1e9f; }
    float sx = shake > 0 ? (frand() - 0.5f) * shake * 3.0f : 0, sy = shake > 0 ? (frand() - 0.5f) * shake * 1.5f : 0;
    midC = cols / 2.0f + sx; midR = rows / 2.0f + sy;
    float cr[3] = {ship.u[1] * ship.f[2] - ship.u[2] * ship.f[1], ship.u[2] * ship.f[0] - ship.u[0] * ship.f[2], ship.u[0] * ship.f[1] - ship.u[1] * ship.f[0]};
    CAMSIGN = dot3(ship.r, cr) >= 0 ? 1.0f : -1.0f;
    dir_cam(LIGHT_W, LC);
    norm3(LC);
    render_world();
    if (eff_state() != ST_TITLE) render_hud();
    render_overlay();
    loop_stage = 4;
    present();
}

// ---------- game update
static bool seg_hits(const float *a, const float *b, const float *c, float r) {
    float d[3] = {b[0] - a[0], b[1] - a[1], b[2] - a[2]}, w[3] = {c[0] - a[0], c[1] - a[1], c[2] - a[2]};
    float dd = dot3(d, d), t = dd > 1e-9f ? dot3(w, d) / dd : 0;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    float q[3] = {a[0] + d[0] * t - c[0], a[1] + d[1] * t - c[1], a[2] + d[2] * t - c[2]};
    return dot3(q, q) <= r * r;
}

static void die(void) {
    state = ST_DEAD;
    burst(ship.p, 60, 20, H_SPARK, 2);
    flash = 1.0f;
    if (score > hiscore) { hiscore = score; settings_set("ast_hi", hiscore); }
}

static void damage(int d) {
    ship.hull -= d;
    flash = 0.6f; shake = 0.6f; ship.inv = 0.8f;
    if (ship.hull <= 0) { ship.hull = 0; die(); }
}

static void update_world(float dt, bool live) {
    float spd = ship.throttle * 60.0f * (boosting ? 2.2f : 1.0f);
    float want[3] = {ship.f[0] * spd, ship.f[1] * spd, ship.f[2] * spd};
    float k = 1.0f - expf(-1.6f * dt);
    for (int i = 0; i < 3; i++) { ship.v[i] += (want[i] - ship.v[i]) * k; ship.p[i] += ship.v[i] * dt; }
    if (flash > 0) flash -= dt * 1.8f;
    if (shake > 0) shake -= dt * 1.5f;
    if (msg_t > 0) msg_t -= dt;
    if (ship.inv > 0) ship.inv -= dt;
    if (ship.cd > 0) ship.cd -= dt;
    // lasers
    for (int i = 0; i < MAXBOLT; i++) {
        Bolt *b = &bolts[i];
        if (!b->alive) continue;
        float old[3] = {b->p[0], b->p[1], b->p[2]};
        for (int j = 0; j < 3; j++) b->p[j] += b->d[j] * 300.0f * dt;
        b->life -= dt;
        if (b->life <= 0) { b->alive = false; continue; }
        for (int r = 0; r < MAXROCK; r++) {
            Rock *a = &rocks[r];
            if (!a->alive || !seg_hits(old, b->p, a->p, a->rad * 0.9f)) continue;
            b->alive = false;
            a->hp--;
            a->flash = 0.12f;
            burst(b->p, 5, 9, H_SPARK, 1);
            if (a->hp <= 0) break_rock(a);
            break;
        }
    }
    // rocks
    for (int i = 0; i < MAXROCK; i++) {
        Rock *a = &rocks[i];
        if (!a->alive) continue;
        for (int j = 0; j < 3; j++) a->p[j] += a->v[j] * dt;
        a->ax += a->sx * dt; a->ay += a->sy * dt; a->az += a->sz * dt;
        if (a->flash > 0) a->flash -= dt;
        float d[3] = {a->p[0] - ship.p[0], a->p[1] - ship.p[1], a->p[2] - ship.p[2]};
        float dist2 = dot3(d, d);
        if (dist2 > 480.0f * 480.0f) { a->alive = false; continue; }
        float rr = a->rad * 0.88f + 1.3f;
        if (live && ship.inv <= 0 && dist2 < rr * rr) {
            float dist = sqrtf(dist2) + 1e-6f, n[3] = {d[0] / dist, d[1] / dist, d[2] / dist};
            for (int j = 0; j < 3; j++) { ship.p[j] = a->p[j] - n[j] * (rr + 0.2f); ship.v[j] = -n[j] * 9.0f + ship.v[j] * 0.2f; }
            damage(ROCK_DMG[a->size]);
            a->hp -= 2;
            a->flash = 0.2f;
            burst(ship.p, 14, 10, H_SPARK, 1);
            if (a->hp <= 0) break_rock(a);
        }
    }
    // crystals
    for (int i = 0; i < MAXGEM; i++) {
        Gem *g = &gems[i];
        if (!g->alive) continue;
        g->age += dt; g->rot += dt * 1.6f;
        float d[3] = {ship.p[0] - g->p[0], ship.p[1] - g->p[1], ship.p[2] - g->p[2]};
        float dist2 = dot3(d, d);
        if (live && dist2 < 26.0f * 26.0f) {   // pulled in when close
            float dist = sqrtf(dist2) + 1e-6f, pull = 30.0f * dt;
            for (int j = 0; j < 3; j++) g->v[j] += d[j] / dist * pull;
        }
        for (int j = 0; j < 3; j++) { g->v[j] *= 1.0f - 0.4f * dt; g->p[j] += g->v[j] * dt; }
        if (live && dist2 < 4.0f * 4.0f) {
            g->alive = false;
            collected++;
            score += 100 * level;
            ship.hull += 4; if (ship.hull > 100) ship.hull = 100;
            burst(g->p, 8, 8, H_GEM, 1);
            int nl = 1 + collected / 12;
            if (nl > level) { level = nl; say("LEVEL UP"); } else say("+CRYSTAL");
            continue;
        }
        if (g->age > 60 || dist2 > 700.0f * 700.0f) g->alive = false;
    }
    for (int i = 0; i < MAXPART; i++) {
        Part *q = &parts[i];
        if (!q->alive) continue;
        q->life += dt;
        if (q->life >= q->max) { q->alive = false; continue; }
        for (int j = 0; j < 3; j++) q->p[j] += q->v[j] * dt;
    }
    // keep the field populated
    rock_target = 22 + level * 3;
    if (rock_target > 34) rock_target = 34;
    if (rocks_alive() < rock_target) spawn_far_rock(260, 380);
    gem_timer -= dt;
    if (gem_timer <= 0) { gem_timer = 10.0f; if (gems_alive() < 5) spawn_gem_cluster(); }
}

static void fire(void) {
    if (ship.cd > 0) return;
    for (int i = 0; i < MAXBOLT; i++) if (!bolts[i].alive) {
        static int side = 1;
        side = -side;
        Bolt *b = &bolts[i];
        for (int k = 0; k < 3; k++) { b->p[k] = ship.p[k] + ship.f[k] * 2.0f + ship.r[k] * 1.4f * side - ship.u[k] * 0.9f; b->d[k] = ship.f[k]; }
        b->life = 1.2f; b->alive = true;
        ship.cd = 0.16f;
        return;
    }
}

static const int BRIGHT[] = {10, 25, 40, 60, 80, 100};
static int bright_idx = 5;
// Same as the other programs: the brightness key steps up, with Ctrl it steps down, and it goes round at both ends.
static void apply_brightness(int idx) {
    bright_idx = idx < 0 ? 5 : idx > 5 ? 0 : idx;
    app_bright_apply(bright_idx);
    status_led_set_brightness(1);   // this program holds the LED at the dimmest level whatever the screen is
}

static void do_power_off(void) {
    display_sleep(true);
    if (!a11_keys_prepare_sleep()) { display_sleep(false); return; }
    touch_sleep();
    status_led_off(true);
    status_led_override(false, 0, 0, 0);   // the back light goes dark first, it keeps its last color through sleep otherwise
    display_power_off();
    a11_keys_deep_sleep();
}

static void start_play(void) {
    if (state == ST_TITLE || state == ST_DEAD) game_reset();
    state = ST_PLAY;
}

static void keys_key(uint16_t c) {
    kb_msg[0] = 0;
    if (kb_wait) {
        if (c == A11_HID_ESCAPE) { kb_wait = false; return; }
        if (c > 0xFF || c == A11_HID_LEFT_GUI || !strcmp(a11_key_name(c), "?")) { snprintf(kb_msg, sizeof kb_msg, "That key cannot be used"); return; }
        for (int a = 0; a < A_COUNT; a++) for (int sl = 0; sl < NSLOT; sl++) {
            if ((a != kb_sel || sl != kb_slot) && bind[a][sl] == c) { bind_set(a, sl, 0); snprintf(kb_msg, sizeof kb_msg, "%s moved from %s", a11_key_name(c), ACT_NAME[a]); }
        }
        bind_set(kb_sel, kb_slot, c);
        kb_wait = false;
        return;
    }
    if (c == A11_HID_ESCAPE) { state = keys_from; return; }
    if (c == K_UP) kb_sel = (kb_sel + A_COUNT - 1) % A_COUNT;
    else if (c == K_DOWN) kb_sel = (kb_sel + 1) % A_COUNT;
    else if (c == K_LEFT) kb_slot = (kb_slot + NSLOT - 1) % NSLOT;
    else if (c == K_RIGHT) kb_slot = (kb_slot + 1) % NSLOT;
    else if (c == K_ENTER) kb_wait = true;
    else if (c == K_BKSP) bind_set(kb_sel, kb_slot, 0);
    else if (c == K_R) { for (int a = 0; a < A_COUNT; a++) for (int sl = 0; sl < NSLOT; sl++) bind_set(a, sl, DEF_KEYS[a][sl]); snprintf(kb_msg, sizeof kb_msg, "All keys back to the defaults"); }
}

static void handle_key(a11_event_t ev) {
    if (!ev.down) return;
    if (ev.code == A11_KEY_OFF) { do_power_off(); return; }
    if (app_bright_wake(&bright_idx, ev.code)) return;   // with the backlight off the first key only turns it on
    if (ev.code == A11_KEY_BACKLIGHT) { app_bright_button(&bright_idx, a11_keys_down(A11_HID_LEFT_CTRL)); return; }
    if (state == ST_KEYS) { keys_key(ev.code); return; }
    if (ev.code == A11_HID_ESCAPE && !a11_keys_down(A11_HID_LEFT_GUI)) {
        if (state != ST_TITLE) { state = ST_TITLE; return; }   // Esc goes back to the title screen, and from the title screen it exits
        if (!app_switch("mode1")) launcher_guard_go_loader();
        return;
    }
    if (ev.code == K_K && state != ST_PLAY) { keys_from = state; kb_wait = false; kb_msg[0] = 0; state = ST_KEYS; return; }
    if (act_hit(A_CROSS, ev.code)) { xh_mode = (xh_mode + 1) % 3; settings_set("ast_xh", xh_mode); return; }
    if (ev.code == K_ENTER && state != ST_PLAY) { if (state == ST_PAUSE) state = ST_PLAY; else start_play(); return; }
    if (act_hit(A_PAUSE, ev.code)) { if (state == ST_PLAY) state = ST_PAUSE; else if (state == ST_PAUSE) state = ST_PLAY; return; }
    if (state != ST_PLAY) return;
    if (act_hit(A_AUTO, ev.code)) { autofire = !autofire; say(autofire ? "AUTO FIRE ON" : "AUTO FIRE OFF"); }
    else if (act_hit(A_THR_ZERO, ev.code)) { ship.throttle = 0; say("THROTTLE ZERO"); }
}

static void init_palette(void) {
    for (int h = 0; h < H_COUNT; h++) for (int l = 0; l < 4; l++)
        PAL[h][l] = RGB565((int)(HUE_RGB[h][0] * LVL_MUL[l]), (int)(HUE_RGB[h][1] * LVL_MUL[l]), (int)(HUE_RGB[h][2] * LVL_MUL[l]));
}

void app_main(void) {
    esp_reset_reason_t why = esp_reset_reason();
    snprintf(start_why, sizeof start_why, "Last start: %s", why == ESP_RST_POWERON ? "power on" : why == ESP_RST_SW ? "restart by software" : why == ESP_RST_DEEPSLEEP ? "woke from Off" :
             why == ESP_RST_PANIC ? "CRASH (panic)" : why == ESP_RST_BROWNOUT ? "POWER DIP (brownout)" : why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT ? "CRASH (watchdog)" : why == ESP_RST_EXT ? "reset pin" : "other");
    ESP_LOGI(TAG, "reset reason %d", (int)why);
    bool crashed = why == ESP_RST_PANIC || why == ESP_RST_BROWNOUT || why == ESP_RST_INT_WDT || why == ESP_RST_TASK_WDT || why == ESP_RST_WDT;
    if (crashed && rec.magic == REC_MAGIC) {
        snprintf(start_why2, sizeof start_why2, "Stalled: loop %.1f screen %.1f idle %.1f/%.1f s stage %d", rec.loop_ms / 1000.0f, rec.disp_ms / 1000.0f, rec.idle0_ms / 1000.0f, rec.idle1_ms / 1000.0f, rec.stage);
        snprintf(start_why3, sizeof start_why3, "Screen step %d, refused %u (%d), heap %uK min %uK", rec.dstage, rec.derrs, rec.derr, rec.heap_k, rec.heapmin_k);
        snprintf(start_why4, sizeof start_why4, "SPI cmd %08x raw %04x ena %04x st %04x", (unsigned)rec.spi_cmd, (unsigned)rec.spi_raw & 0xFFFF, (unsigned)rec.spi_ena & 0xFFFF, (unsigned)rec.spi_st & 0xFFFF);
        ESP_LOGW(TAG, "before the crash: %s | %s | %s | state %d, speed %d", start_why2, start_why3, start_why4, rec.state, rec.speed);
    }
    rec.magic = 0;
    launcher_guard_start();
    display_init();
    status_led_start();   // battery glow, held at the dimmest level whatever the screen brightness is
    status_led_set_brightness(1);
    esp_register_freertos_idle_hook_for_cpu(idle_hook0, 0);
    esp_register_freertos_idle_hook_for_cpu(idle_hook1, 1);
    xTaskCreate(monitor_task, "mon", 3072, NULL, 7, NULL);
    settings_init();
    int bi = settings_get("bl", 5);
    bright_idx = bi < 0 || bi > 5 ? 5 : bi;
    display_set_backlight(BRIGHT[bright_idx]);
    display_set_font(0, &cols, &rows);
    display_cell_size(&cell_w, &cell_h);
    float focPx = (rows * cell_h / 2.0f) / tanf(35.0f * PI_F / 180.0f);
    focC = focPx / cell_w; focR = focPx / cell_h;
    int n = cols * rows;
    g_ch = malloc(n * 2); g_col = malloc(n * 2); g_z = malloc(n * 4);
    front = calloc(n, sizeof(terminal_cell_t));
    for (int i = 0; i < n; i++) { front[i].cp = ' '; front[i].bg_color = COLOR_BLACK; front[i].fg_color = COLOR_WHITE; }
    display_set_text_buffer(front, cols, rows);
    display_set_cursor(0, 0, CURSOR_NONE);
    init_palette();
    rng ^= (uint32_t)esp_timer_get_time();
    for (int i = 0; i < NMESH_BIG; i++) build_rock(&rock_big[i], 2);
    for (int i = 0; i < NMESH_SMALL; i++) build_rock(&rock_small[i], 1);
    build_gem(&gem_mesh);
    hiscore = settings_get("ast_hi", 0);
    binds_load();
    xh_mode = settings_get("ast_xh", 0);
    if (xh_mode < 0 || xh_mode > 2) xh_mode = 0;
    game_reset();
    QueueHandle_t q = xQueueCreate(32, sizeof(a11_event_t));
    a11_keys_start(q);
    QueueHandle_t tq = xQueueCreate(8, sizeof(touch_event_t));
    touch_start(tq);
    ESP_LOGI(TAG, "ready, grid %dx%d", cols, rows);
    int64_t last = esp_timer_get_time(), fps_t = last;
    int frames = 0;
    for (;;) {
        int64_t now = esp_timer_get_time();
        float dt = (now - last) / 1e6f;
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        a11_event_t ev;
        touch_event_t te;
        loop_stage = 1;
        while (xQueueReceive(q, &ev, 0) == pdTRUE) handle_key(ev);
        while (xQueueReceive(tq, &te, 0) == pdTRUE) { }
        loop_stage = 2;
        state_t run = eff_state();
        if (run == ST_TITLE) {
            ship.throttle = 0.25f; ship.inv = 1.0f;
            rotate_ship(0.15f * dt, 0, 0);
            update_world(dt, false);
        } else if (run == ST_PLAY) {
            play_time += dt;
            float tx = (act_down(A_RIGHT) ? 1.0f : 0) - (act_down(A_LEFT) ? 1.0f : 0);
            float ty = (act_down(A_UP) ? 1.0f : 0) - (act_down(A_DOWN) ? 1.0f : 0);
            float tr = (act_down(A_ROLL_L) ? 1.0f : 0) - (act_down(A_ROLL_R) ? 1.0f : 0);
            float ease = 1.0f - expf(-9.0f * dt);
            ship.sx += (tx - ship.sx) * ease; ship.sy += (ty - ship.sy) * ease; ship.roll_s += (tr - ship.roll_s) * ease;
            rotate_ship(ship.sx * 1.5f * dt, ship.sy * 1.3f * dt, ship.roll_s * 1.8f * dt);
            if (act_down(A_THR_UP)) ship.throttle += 0.5f * dt;
            if (act_down(A_THR_DN)) ship.throttle -= 0.5f * dt;
            if (ship.throttle < 0) ship.throttle = 0;
            if (ship.throttle > 1) ship.throttle = 1;
            boosting = act_down(A_BOOST);
            if (act_down(A_FIRE) || autofire) fire();
            update_world(dt, true);
        } else if (run == ST_DEAD) {
            update_world(dt, false);
        }
        loop_stage = 3;
        render();
        loop_count++;
        frames++;
        if (now - fps_t > 5000000) { ESP_LOGI(TAG, "fps %.1f rocks %d gems %d", frames * 1e6f / (now - fps_t), rocks_alive(), gems_alive()); frames = 0; fps_t = now; }
        loop_stage = 5;
        vTaskDelay(1);
    }
}
