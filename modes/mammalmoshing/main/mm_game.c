// The rules of Mammal Moshing: walking, the net, the rod, the shovel, creatures, villagers, the shop and the menus.
// Nothing here draws or touches hardware. mm_view.c draws, mm_esp.c and mm_host.c carry the keys and the screen.
#include <stdarg.h>
#include "mm.h"
#include "mm_ui.h"

Save SV;
Vil VIL[NVIL];
int nvil;
Crit CR[NCRIT];
int state = ST_TITLE;
int cur_slot = -1;
Fishing FS;
Swing SWG;
Dialog DLG;
char MSG[100];
float MSG_T;
int bag_sel, shop_sel, guide_tab, guide_sel, elem_z = 1, title_sel, menu_sel;
int view_cols = 60, view_rows = 15;
float tsim;
bool sneaking;
static bool sneak_lock;   // Caps Lock keeps you on tiptoe, it is not saved
Popup POP;
int confirm_slot;
int new_item_flash;
bool save_dirty;
int cam_x, cam_y;
bool hud_pin;
float tool_flash;
int isle_theme = -1;
char isle_name[32];
float sail_t;
int sail_home, sail_theme;
static uint32_t sail_seed;
static float home_px, home_py;
static int home_face;
static World *home_copy;
static uint8_t isl_done[24];
static bool ctrl_chord;
static int offer_theme[3];
static uint32_t offer_seed[3];

static SlotInfo slots[NSLOTS_SAVE];
static float save_timer, idle_time, moved_recent;
static int last_day = -1;
static int dir_stack[4], ndir;
static float step_t;
static int shop_list[NITEMS], nshop;
static int bag_list[NITEMS], nbag;
static float crit_spawn_t, water_spawn_t, pit_t;
static bool pit_on, pit_announced;
static int pit_species[16], npit_species;
static float play_acc;

static const int BAGCAP[] = {12, 16, 20, 26, 32, 40, 50};
static const int BAGCOST[] = {250, 700, 1500, 3200, 6500, 12000};
#define NBAGLVL ((int)(sizeof BAGCAP / sizeof BAGCAP[0]))
int bag_cap_for(int lvl) { return BAGCAP[lvl < 0 ? 0 : lvl >= NBAGLVL ? NBAGLVL - 1 : lvl]; }
#define MAGIC_COST 5000
static int bag_mult(void) { return SV.magic ? 1 << (SV.stretch > 2 ? 2 : SV.stretch) : 1; }
int bag_cap(void) { return bag_cap_for(SV.bag_lvl) * bag_mult(); }
int bag_magic_cost(void) { return SV.magic ? 0 : MAGIC_COST; }
// The Magic Bag goes normal, double, four times and round again. Going down only stops at a size the contents still fit in.
void bag_stretch_next(void) {
    if (!SV.magic) { sayf("The Magic Bag is for sale at the shop, %d acorns.", MAGIC_COST); return; }
    int total = bag_total();
    for (int step = 1; step <= 3; step++) {
        int n = (SV.stretch + step) % 3;
        if (bag_cap_for(SV.bag_lvl) * (1 << n) >= total) { SV.stretch = (uint8_t)n; save_dirty = true; sayf("Magic Bag x%d, it holds %d.", 1 << n, bag_cap()); return; }
    }
}
int bag_upgrade_cost(void) { return SV.bag_lvl + 1 < NBAGLVL ? BAGCOST[SV.bag_lvl] : 0; }
int bag_total(void) { int n = 0; for (int i = 0; i < NITEMS; i++) n += SV.bag[i]; return n; }
bool bag_add(int item) {
    if (item < 0 || item >= NITEMS || bag_total() >= bag_cap()) return false;
    SV.bag[item]++; SV.seen[item] = 1; SV.caught_total++; save_dirty = true;
    return true;
}
void say(const char *s) { snprintf(MSG, sizeof MSG, "%s", s); MSG_T = 4.0f; }
void sayf(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vsnprintf(MSG, sizeof MSG, fmt, ap); va_end(ap); MSG_T = 4.0f; }
bool mm_playing(void) { return state != ST_TITLE; }
int vil_count(void) { return nvil; }
int fish_size(int sp) { int p = SP[sp].power; return p <= 2 ? 1 : p <= 5 ? 2 : 3; }

static float mdist(float x0, float y0, float x1, float y1) { float dx = (x1 - x0) * ASPECT, dy = y1 - y0; return sqrtf(dx * dx + dy * dy); }
static int icell(float v) { return (int)floorf(v + 0.5f); }
static int px_(void) { return icell(SV.px); }
static int py_(void) { return icell(SV.py); }
static const int DXS[4] = {1, -1, 0, 0}, DYS[4] = {0, 0, 1, -1};   // right left down up
static char hid_char(uint16_t h) { return h >= 4 && h <= 29 ? (char)('a' + h - 4) : h >= 30 && h <= 38 ? (char)('1' + h - 30) : h == 39 ? '0' : 0; }

static int sp_find(const char *name) { for (int i = 0; i < NSP; i++) if (!strcmp(SP[i].name, name)) return i; return -1; }

// ---------- magic islands ----------
// Five kinds. Each has two creatures that live nowhere else, more of the rare creatures of two or three kinds, eight favorite elements,
// its own ground and plants, and a colour that is washed over everything so it looks different at a glance.
typedef struct {
    const char *kind, *pre[4], *suf;
    const char *ex[2];
    uint8_t cats[3];
    uint8_t el[8];
    IsleGen gen;
    uint8_t tr, tg, tb, tamt;
} Theme;
#define NTHEME 5
static const Theme TH[NTHEME] = {
    {"coral reef", {"Pearl", "Tide", "Shell", "Lagoon"}, "Cay", {"Mandarin Fish", "Blue Tang"}, {C_FISH, C_BUG, 255}, {35, 53, 38, 12, 20, 3, 37, 56},
     {T_SAND, T_GRASS, O_BIRCH, 12, 25, 35, 14, 4, 0, 0}, 40, 200, 190, 50},
    {"volcano", {"Cinder", "Ash", "Ember", "Smoke"}, "Rock", {"Marine Iguana", "Wekiu Bug"}, {C_REPT, C_BUG, 255}, {16, 26, 28, 29, 47, 79, 78, 48},
     {T_DIRT, T_STONE, O_PINE, 4, 6, 0, 40, 35, 0, 8}, 150, 50, 25, 110},
    {"frozen", {"Frost", "Snow", "Glacier", "Rime"}, "Isle", {"Arctic Fox", "Snowy Owl"}, {C_MAM, C_BIRD, 255}, {2, 10, 18, 36, 54, 86, 3, 7},
     {T_GRASS, T_STONE, O_PINE, 55, 8, 0, 18, 10, 0, 0}, 230, 242, 255, 150},
    {"jungle", {"Canopy", "Vine", "Parrot", "Mango"}, "Isle", {"Poison Dart Frog", "Scarlet Macaw"}, {C_AMPH, C_BIRD, C_BUG}, {34, 27, 42, 25, 30, 29, 15, 19},
     {T_FOREST, T_GRASS, O_OAK, 150, 70, 40, 6, 0, 12, 0}, 20, 120, 40, 55},
    {"desert", {"Dune", "Mirage", "Sun", "Camel"}, "Sands", {"Fennec Fox", "Thorny Devil"}, {C_REPT, C_MAM, 255}, {5, 11, 17, 14, 22, 56, 92, 74},
     {T_SAND, T_DIRT, O_BUSH, 0, 14, 0, 22, 18, 0, 6}, 240, 190, 90, 95},
};
const char *isle_kind(int theme) { return theme >= 0 && theme < NTHEME ? TH[theme].kind : ""; }
bool isle_tint(int *r, int *g, int *b, int *amt) {
    if (isle_theme < 0 || isle_theme >= NTHEME) return false;
    *r = TH[isle_theme].tr; *g = TH[isle_theme].tg; *b = TH[isle_theme].tb; *amt = TH[isle_theme].tamt;
    return true;
}
static void island_name(int theme, uint32_t seed, char *out, size_t cap) {
    snprintf(out, cap, "%s %s", TH[theme].pre[hash32(seed, 5) & 3], TH[theme].suf);
}
static int8_t ex_theme[NSP_MAX];
static bool ex_ready;
static void isle_init_tables(void) {
    for (int i = 0; i < NSP_MAX; i++) ex_theme[i] = -1;
    for (int t = 0; t < NTHEME; t++) for (int k = 0; k < 2; k++) { int s = sp_find(TH[t].ex[k]); if (s >= 0) ex_theme[s] = (int8_t)t; }
    ex_ready = true;
}
static bool isle_boosts(int cat) { if (isle_theme < 0) return false; for (int k = 0; k < 3; k++) if (TH[isle_theme].cats[k] == cat) return true; return false; }

// ---------- glints, the shimmering spots where something is buried ----------
#define NGLINT 14
static int gl_x[NGLINT], gl_y[NGLINT];
static uint8_t *gdone(void) { return isle_theme >= 0 ? isl_done : SV.glint_done; }   // an island keeps its own list, it is never saved
static bool dig_ground(int x, int y) {
    if (x < 2 || y < 2 || x >= MAP_W - 2 || y >= MAP_H - 2) return false;
    int g = W.g[y][x], o = W.o[y][x];
    if (!(g == T_GRASS || g == T_FOREST || g == T_SAND || g == T_DIRT)) return false;
    return o == O_NONE || o == O_FLOWER || o == O_HOLE;
}
int dig_target_ok(int x, int y) { return dig_ground(x, y); }
static void make_glints(void) {
    for (int i = 0; i < NGLINT; i++) {
        gl_x[i] = gl_y[i] = -1;
        for (int t = 0; t < 60; t++) {
            uint32_t h = hash32(W.seed + (uint32_t)SKY.day * 7919u, (uint32_t)(i * 61 + t));
            int x = 3 + (int)(h % (MAP_W - 6)), y = 3 + (int)((h >> 12) % (MAP_H - 6));
            if (!dig_ground(x, y) || W.o[y][x] != O_NONE || W.g[y][x] == T_DIRT) continue;
            bool near_bld = false;
            for (int b = 0; b < W.nbld; b++) if (x >= W.bld[b].x - 2 && x < W.bld[b].x + W.bld[b].w + 2 && y >= W.bld[b].y - 1 && y < W.bld[b].y + W.bld[b].h + 2) near_bld = true;
            if (near_bld) continue;
            gl_x[i] = x; gl_y[i] = y; break;
        }
    }
    if (SV.glint_day != (uint16_t)SKY.day) { SV.glint_day = (uint16_t)SKY.day; memset(SV.glint_done, 0, sizeof SV.glint_done); }
}
int glint_count(void) { return NGLINT; }
void glint_pos(int i, int *x, int *y) { *x = gl_x[i]; *y = gl_y[i]; }
bool glint_here(int x, int y) { for (int i = 0; i < NGLINT; i++) if (gl_x[i] == x && gl_y[i] == y && !gdone()[i]) return true; return false; }
static int glint_index(int x, int y) { for (int i = 0; i < NGLINT; i++) if (gl_x[i] == x && gl_y[i] == y && !gdone()[i]) return i; return -1; }
// Twelve glints on an island, every one an element, and the island favors its own eight.
static void make_isle_glints(void) {
    memset(isl_done, 0, sizeof isl_done);
    for (int i = 0; i < NGLINT; i++) {
        gl_x[i] = gl_y[i] = -1;
        if (i >= 12) continue;
        for (int t = 0; t < 80; t++) {
            uint32_t h = hash32(W.seed, (uint32_t)(i * 61 + t) * 31u + 7u);
            int x = 3 + (int)(h % (MAP_W - 6)), y = 3 + (int)((h >> 12) % (MAP_H - 6));
            if (!dig_ground(x, y) || W.o[y][x] != O_NONE) continue;
            gl_x[i] = x; gl_y[i] = y; break;
        }
    }
}

// ---------- dialog ----------
static void dlg_begin(const char *who, uint16_t col) { memset(&DLG, 0, sizeof DLG); snprintf(DLG.who, sizeof DLG.who, "%s", who); DLG.col = col; }
static void dlg_add(const char *fmt, ...) {
    if (DLG.n >= DLG_PAGES) return;
    va_list ap; va_start(ap, fmt); vsnprintf(DLG.text[DLG.n++], sizeof DLG.text[0], fmt, ap); va_end(ap);
}
static void dlg_go(void) { DLG.i = 0; DLG.reveal = 0; state = ST_DIALOG; }

// ---------- first catches and finds ----------
static void announce_new(int item) {
    char nb[64];
    const char *nm = item_name(item, nb, sizeof nb);
    if (item < NSP) {
        dlg_begin("New in the Field Guide!", SP[item].col);
        dlg_add("%s\n%s", nm, SP[item].fact);
    } else {
        int z = item - NSP_MAX + 1;
        dlg_begin("A new element!", ELCOL[el_cat(z)]);
        dlg_add("%s, number %d\n%s", nm, z, EL[z - 1].fact);
    }
    dlg_go();
}
static void bag_full(void) {
    if (SV.magic && SV.stretch < 2) say("Your bag is full! Press x to stretch the Magic Bag.");
    else if (isle_theme >= 0) say("Your bag is full! Sail home to sell things.");
    else say("Your bag is full! Sell things at the shop.");
}
static bool catch_item(int item, const char *verb) {
    char nb[64];
    const char *nm = item_name(item, nb, sizeof nb);
    bool first = !SV.seen[item];
    if (!bag_add(item)) { bag_full(); return false; }
    if (first) { announce_new(item); sayf("%s %s! New!", verb, nm); }
    else sayf("%s %s! Worth %d.", verb, nm, item_price(item));
    return true;
}

// ---------- villagers ----------
static bool vil_awake(const Vil *v) {
    float h = SKY.hour;
    if (v->shop) return h >= 6.0f && h < 24.0f;   // open from six in the morning to midnight
    if (v->night) return h >= 18.5f || h < 5.0f;
    return h >= v->wake && h < v->sleep;
}
bool vil_visible(int i) { return VIL[i].state != 0; }
bool house_lit(int b) {
    if (SKY.night < 0.3f && SKY.wx != WX_STORM) return false;
    if (W.bld[b].kind >= 2) return true;   // the game houses glow all night
    for (int i = 0; i < nvil; i++) if (VIL[i].house == b) { return VIL[i].state == 0 ? !VIL[i].shop && (SKY.hour < 23.5f && SKY.hour > 17.0f ? true : VIL[i].night) : false; }
    return false;
}
static void vil_door(const Vil *v, int *x, int *y) { const Building *b = &W.bld[v->house]; *x = b->dx; *y = b->dy; }
static bool occupied_by_vil(int x, int y, const Vil *except) {
    if (isle_theme >= 0) return false;
    for (int i = 0; i < nvil; i++) if (&VIL[i] != except && VIL[i].state != 0 && icell(VIL[i].x) == x && icell(VIL[i].y) == y) return true;
    return false;
}

static void init_villagers(void) {
    uint32_t h = hash32(W.seed, 4711);
    int hb[MAXBLD], nh = 0;
    for (int b = 0; b < W.nbld; b++) if (W.bld[b].kind == 0) hb[nh++] = b;
    nvil = nh + 1;
    if (nvil > NVIL) nvil = NVIL;
    memset(VIL, 0, sizeof VIL);
    bool used_sp[32] = {0}, used_nm[80] = {0}, used_tp[16] = {0};
    for (int i = 0; i < nvil; i++) {
        Vil *v = &VIL[i];
        h = hash32(h, (uint32_t)i + 1);
        int sp;
        if (i == 0) sp = 0; else if (i == 1) sp = 1;
        else { do { h = hash32(h, 5); sp = 2 + (int)(h % (uint32_t)(NVSP - 2)); } while (used_sp[sp]); }
        used_sp[sp] = true; v->species = (uint8_t)sp;
        int nm; do { h = hash32(h, 6); nm = (int)(h % (uint32_t)NVNAMES); } while (used_nm[nm]);
        used_nm[nm] = true; snprintf(v->name, sizeof v->name, "%s", VNAMES[nm]);
        v->pers = (uint8_t)(hash32(h, 7) & 3);
        int tp; do { h = hash32(h, 8); tp = (int)(h % (uint32_t)NTOPICS); } while (used_tp[tp]);
        used_tp[tp] = true; v->topic = (uint8_t)tp;
        v->shop = i == 1; v->mole = i == 0;
        v->house = (uint8_t)(i == 1 ? 0 : i == 0 ? hb[0] : hb[i - 1]);
        v->night = (!v->shop && !v->mole && (hash32(h, 9) % 5 == 0)) ? 1 : 0;
        v->wake = SKY.sunrise + 0.2f + (hash32(h, 10) % 100) / 100.0f * 1.6f;
        v->sleep = 21.0f + (hash32(h, 11) % 100) / 100.0f * 2.5f;
        W.bld[v->house].vil = i;
        int dx, dy; vil_door(v, &dx, &dy);
        v->x = (float)dx; v->y = (float)dy; v->tx = v->x; v->ty = v->y;
        v->state = 0;
        // the order this one tells facts in: their own subject first, then the rest
        int idx[NFACTS_MAX], key[NFACTS_MAX], n = NFACTS < NFACTS_MAX ? NFACTS : NFACTS_MAX;
        for (int f = 0; f < n; f++) { idx[f] = f; key[f] = (strcmp(FACTS[f].topic, TOPICS[tp]) ? 100000 : 0) + (int)(hash32(h, 100 + (uint32_t)f) % 50000); }
        for (int a = 1; a < n; a++) { int ki = key[a], ii = idx[a], b = a - 1; while (b >= 0 && key[b] > ki) { key[b + 1] = key[b]; idx[b + 1] = idx[b]; b--; } key[b + 1] = ki; idx[b + 1] = ii; }
        for (int f = 0; f < n; f++) v->order[f] = (uint8_t)idx[f];
    }
    // the mole starts out near the plaza, the shopkeeper at the counter
    VIL[0].state = 1; VIL[0].x = (float)(W.plaza_x + 4); VIL[0].y = (float)(W.plaza_y + 1); VIL[0].tx = VIL[0].x; VIL[0].ty = VIL[0].y;
}

static bool vil_cell_ok(const Vil *v, int x, int y) {
    if (!walkable(x, y)) return false;
    if (x == px_() && y == py_()) return false;
    if (occupied_by_vil(x, y, v)) return false;
    return true;
}
static void vil_pick_target(Vil *v) {
    int hx, hy; vil_door(v, &hx, &hy);
    for (int t = 0; t < 12; t++) {
        int cx = irnd(0, 9) < 3 && !v->mole ? W.plaza_x : hx, cy = irnd(0, 9) < 3 && !v->mole ? W.plaza_y : hy;
        if (v->mole) { cx = W.plaza_x + 3; cy = W.plaza_y; }
        int x = cx + irnd(-14, 14), y = cy + irnd(-5, 5);
        if (walkable(x, y) && !is_water(W.g[y][x])) { v->tx = (float)x; v->ty = (float)y; v->stuck = 0; return; }
    }
    v->tx = v->x; v->ty = v->y;
}
static void vil_update(Vil *v, float dt) {
    bool awake = vil_awake(v);
    int dx, dy; vil_door(v, &dx, &dy);
    if (v->state == 2) return;   // talking
    if (v->state == 0) {
        if (awake) { v->state = 1; v->x = (float)dx; v->y = (float)dy; v->tx = v->x; v->ty = v->y; v->timer = 0.5f + frnd() * 3; if (v->shop) { v->tx = v->x; v->ty = v->y; } }
        return;
    }
    if (v->shop) {   // stands at the counter
        v->x = (float)dx; v->y = (float)dy;
        if (!awake && !(icell(SV.px) == dx && icell(SV.py) == dy)) v->state = 0;
        return;
    }
    if (!awake && v->state != 3) { v->state = 3; v->tx = (float)dx; v->ty = (float)dy; v->stuck = 0; }
    v->step_t -= dt;
    if (v->timer > 0) { v->timer -= dt; if (v->timer > 0) return; vil_pick_target(v); }
    if (v->step_t > 0) return;
    int x = icell(v->x), y = icell(v->y), tx = icell(v->tx), ty = icell(v->ty);
    if (x == tx && y == ty) {
        if (v->state == 3) { v->state = 0; return; }
        v->timer = 1.5f + frnd() * 5.0f; return;
    }
    // one step toward the target, along the longer side first, or the other way if that is blocked
    float ax = fabsf((float)(tx - x)) * ASPECT, ay = fabsf((float)(ty - y));
    int sx = tx > x ? 1 : -1, sy = ty > y ? 1 : -1;
    bool moved = false;
    for (int k = 0; k < 2 && !moved; k++) {
        bool horiz = (ax >= ay) == (k == 0);
        int nx = x + (horiz && tx != x ? sx : 0), ny = y + (!horiz && ty != y ? sy : 0);
        if ((nx != x || ny != y) && vil_cell_ok(v, nx, ny)) { v->x = (float)nx; v->y = (float)ny; v->face = nx > x ? 0 : nx < x ? 1 : ny > y ? 2 : 3; moved = true; }
    }
    if (!moved) { if (++v->stuck > 3) { if (v->state == 3) { v->x = (float)dx; v->y = (float)dy; v->state = 0; } else vil_pick_target(v); } }
    v->step_t = (v->state == 3 ? 0.30f : 0.50f) + frnd() * 0.25f;
}

// ---------- creatures ----------
static uint16_t habitat_at(int x, int y) {
    uint16_t h = 0;
    int g = W.g[y][x];
    if (is_water(g)) { h = g == T_RIVER ? H_RIVER : g == T_POND ? H_POND : H_SEA; return h; }
    if (!walkable(x, y)) return 0;
    h |= H_ANY;
    if (g == T_GRASS) h |= H_GRASS; else if (g == T_FOREST) h |= H_FOREST | H_GRASS * 0; else if (g == T_SAND) h |= H_SAND; else if (g == T_DIRT || g == T_STONE) h |= H_DIRT;
    for (int yy = y - 2; yy <= y + 2; yy++) for (int xx = x - 3; xx <= x + 3; xx++) {
        if (xx <= 0 || yy <= 0 || xx >= MAP_W - 1 || yy >= MAP_H - 1) continue;
        int o = W.o[yy][xx], gg = W.g[yy][xx];
        if (o == O_FLOWER) h |= H_FLOWER;
        if (o == O_ROCK || o == O_BOULDER) h |= H_ROCK;
        if (is_water(gg)) h |= H_SHORE;
        if ((o == O_OAK || o == O_PINE || o == O_BIRCH) && abs(xx - x) <= 2 && abs(yy - y) <= 1) h |= H_TREE;
        if (o == O_LAMP || o == O_BLD) h |= H_LIGHT;
    }
    if (g == T_FOREST) h |= H_TREE * 0;
    return h;
}
static bool is_raining(void) { return SKY.wx == WX_RAIN || SKY.wx == WX_STORM; }
static float spawn_weight(int sp, uint16_t hab) {
    const Species *s = &SP[sp];
    if (!ex_ready) isle_init_tables();
    int ex = ex_theme[sp];
    if (ex >= 0 && ex != isle_theme) return 0;   // an island creature lives only on its own island
    bool water_sp = s->mv == M_SWIM;
    bool water_cell = (hab & (H_RIVER | H_POND | H_SEA)) != 0;
    if (water_sp != water_cell) return 0;
    if (!(s->hab & hab)) return 0;
    if (!(s->when & daypart())) return 0;
    if (!(s->seas & (1 << SKY.season))) return 0;
    static const float RW[6] = {0, 100, 45, 18, 6, 2};
    float w = ex >= 0 ? 70.0f : RW[s->rar];
    if (ex < 0 && s->rar >= 3 && isle_boosts(s->cat)) w *= 7.0f;   // more of the rare ones that suit the island
    if (s->wx == X_RAIN) w *= is_raining() ? 4.0f : (SKY.wx == WX_FOG ? 1.5f : 0.3f);
    else if (s->wx == X_DRY) w *= is_raining() ? 0.1f : SKY.wx == WX_SNOW ? 0.4f : 1.0f;
    if (s->cat == C_BUG && !is_raining() && SKY.wx == WX_CLEAR) w *= 1.2f;
    if (s->hab & H_LIGHT && !(hab & H_LIGHT)) w *= 0.5f;
    int same = 0;
    for (int i = 0; i < NCRIT; i++) if (CR[i].alive && CR[i].kind == sp) same++;
    return w / (1.0f + same * 1.2f);
}
static int crit_alloc(void) { for (int i = 0; i < NCRIT; i++) if (!CR[i].alive) return i; return -1; }
static int spawn_crit(int kind, float x, float y) {
    int i = crit_alloc();
    if (i < 0) return -1;
    memset(&CR[i], 0, sizeof CR[i]);
    CR[i].alive = true; CR[i].kind = (uint8_t)kind; CR[i].x = x; CR[i].y = y; CR[i].tx = x; CR[i].ty = y;
    CR[i].timer = 0.3f + frnd() * 2.0f; CR[i].face = (uint8_t)irnd(0, 3);
    return i;
}
static bool in_view_rect(int x, int y, int pad) { return x >= cam_x - pad && x < cam_x + view_cols + pad && y >= cam_y - pad && y < cam_y + view_rows + pad; }
static void try_spawn(bool water, bool prefill) {
    for (int attempt = 0; attempt < 14; attempt++) {
        int x = px_() + irnd(-46, 46), y = py_() + irnd(-22, 22);
        if (x < 2 || y < 2 || x >= MAP_W - 2 || y >= MAP_H - 2) continue;
        uint16_t hab = habitat_at(x, y);
        if (!hab) continue;
        if (((hab & (H_RIVER | H_POND | H_SEA)) != 0) != water) continue;
        if (mdist((float)x, (float)y, SV.px, SV.py) < (prefill ? 5.0f : 3.0f)) continue;
        if (!prefill && in_view_rect(x, y, 1)) continue;
        if (water) { int wn = 0; for (int d = 0; d < 4; d++) if (is_water(W.g[y + DYS[d]][x + DXS[d]])) wn++; if (wn < 3) continue; }
        float tot = 0, wt[NSP_MAX];
        for (int s = 0; s < NSP; s++) { wt[s] = spawn_weight(s, hab); tot += wt[s]; }
        if (tot <= 0) continue;
        float r = frnd() * tot;
        int pick = -1;
        for (int s = 0; s < NSP; s++) { r -= wt[s]; if (r <= 0 && wt[s] > 0) { pick = s; break; } }
        if (pick < 0) continue;
        spawn_crit(pick, (float)x, (float)y);
        return;
    }
}
static int count_crit(bool water) { int n = 0; for (int i = 0; i < NCRIT; i++) if (CR[i].alive && CR[i].flag != 1 && (SP[CR[i].kind].mv == M_SWIM) == water) n++; return n; }

static bool crit_cell_ok(const Crit *c, int cx, int cy) {
    const Species *s = &SP[c->kind];
    if (cx <= 0 || cy <= 0 || cx >= MAP_W - 1 || cy >= MAP_H - 1) return false;
    if (s->mv == M_SWIM) {
        int g = W.g[cy][cx];
        if (!is_water(g)) return false;
        if ((s->hab & H_SEA) && (g == T_SEA || g == T_SEA_SHALLOW)) return true;
        if ((s->hab & H_RIVER) && g == T_RIVER) return true;
        if ((s->hab & H_POND) && g == T_POND) return true;
        return false;
    }
    if (c->air || s->mv == M_FLUTTER) return true;
    if (!walkable(cx, cy)) return false;
    if (cx == px_() && cy == py_()) return false;
    return true;
}
// moves toward the target, returns true on arriving or when blocked
static bool crit_move(Crit *c, float speed, float dt) {
    float dxm = (c->tx - c->x) * ASPECT, dym = c->ty - c->y, d = sqrtf(dxm * dxm + dym * dym);
    if (d < 0.05f) return true;
    float step = speed * dt;
    if (step > d) step = d;
    float nx = c->x + dxm / d * step / ASPECT, ny = c->y + dym / d * step;
    int cx = icell(nx), cy = icell(ny), ox = icell(c->x), oy = icell(c->y);
    if ((cx != ox || cy != oy) && !crit_cell_ok(c, cx, cy)) return true;
    c->face = fabsf(dxm) > fabsf(dym) ? (dxm > 0 ? 0 : 1) : (dym > 0 ? 2 : 3);
    c->x = nx; c->y = ny;
    return step >= d - 1e-3f;
}
static void crit_pick(Crit *c, float rmin, float rmax) {
    for (int t = 0; t < 8; t++) {
        float a = frnd() * 6.2831853f, r = rmin + frnd() * (rmax - rmin);
        float tx = c->x + cosf(a) * r / ASPECT, ty = c->y + sinf(a) * r;
        int cx = icell(tx), cy = icell(ty);
        if (crit_cell_ok(c, cx, cy)) { c->tx = (float)cx; c->ty = (float)cy; return; }
    }
    c->tx = c->x; c->ty = c->y;
}
static void crit_flee_target(Crit *c, float dist) {
    float dx = (c->x - SV.px) * ASPECT, dy = c->y - SV.py, d = sqrtf(dx * dx + dy * dy);
    if (d < 0.01f) { dx = frnd() - 0.5f; dy = frnd() - 0.5f; d = sqrtf(dx * dx + dy * dy) + 0.01f; }
    for (int k = 0; k < 6; k++) {
        float jitter = (frnd() - 0.5f) * 1.2f * (k + 1) / 3.0f;
        float ca = cosf(jitter), sa = sinf(jitter);
        float ux = (dx * ca - dy * sa) / d, uy = (dx * sa + dy * ca) / d;
        float tx = c->x + ux * dist / ASPECT, ty = c->y + uy * dist;
        int cx = icell(tx), cy = icell(ty);
        if (crit_cell_ok(c, cx, cy)) { c->tx = (float)cx; c->ty = (float)cy; return; }
    }
    crit_pick(c, 2, 5);
}
enum { CS_IDLE, CS_WANDER, CS_FLEE, CS_AIR, CS_CURIOUS, CS_ALERT };
static bool is_corvid(int sp) { return SP[sp].cat == C_BIRD && SP[sp].skit >= 6; }

static void crit_alarm(Crit *c) {
    const Species *s = &SP[c->kind];
    if (s->mv == M_SWIM) { c->state = CS_FLEE; c->timer = 1.5f; crit_flee_target(c, 6); return; }
    if (s->mv == M_BIRD) { c->state = CS_AIR; c->air = true; c->timer = 3.4f; crit_flee_target(c, 18); return; }
    c->state = CS_ALERT; c->timer = s->mv == M_FLUTTER ? 0.1f : 0.22f + (s->spd < 20 ? 0.12f : 0);
}

static void crit_update(Crit *c, int idx, float dt) {
    const Species *s = &SP[c->kind];
    c->anim += dt;
    float d = mdist(c->x, c->y, SV.px, SV.py);
    bool fishy = s->mv == M_SWIM;
    float speed = s->spd / 10.0f;
    // the mosh pit: they are too busy to notice anyone until you are close
    if (c->flag == 1) {
        if (d < 2.2f || !pit_on) { c->flag = 0; c->state = CS_FLEE; c->timer = 1.5f; crit_flee_target(c, 8); }
        else {
            c->timer -= dt;
            if (c->timer <= 0) {
                float a = frnd() * 6.2831853f, r = frnd() * 2.2f;
                float tx = W.pit_x + cosf(a) * r / ASPECT * 1.3f, ty = W.pit_y + sinf(a) * r * 0.8f;
                c->tx = (float)icell(tx); c->ty = (float)icell(ty); c->timer = 0.18f + frnd() * 0.35f;
            }
            crit_move(c, 4.2f, dt);
            return;
        }
    }
    // noticing the player
    if (!fishy && c->state != CS_FLEE && c->state != CS_AIR && c->state != CS_ALERT) {
        float r = s->skit * (sneaking ? 0.5f : 1.0f);
        if (((moved_recent > 0 && d < r) || d < 0.9f) && s->skit > 0) crit_alarm(c);
    }
    switch (c->state) {
        case CS_ALERT:
            c->timer -= dt;
            if (c->timer <= 0) { c->state = CS_FLEE; c->timer = 1.0f + frnd() * 0.8f; crit_flee_target(c, s->mv == M_FLUTTER ? 5 : 6 + frnd() * 3); }
            return;
        case CS_AIR:
            c->timer -= dt;
            crit_move(c, 4.6f, dt);
            if (c->timer <= 0) c->alive = false;
            return;
        case CS_FLEE: {
            c->timer -= dt;
            float sp = speed * (s->mv == M_HOP ? 2.6f : s->mv == M_FLUTTER ? 1.8f : 2.2f);
            if (s->mv == M_STILL) sp = speed * 3.0f + 0.7f;
            bool done = crit_move(c, sp, dt);
            if (done && c->timer > 0) crit_flee_target(c, 5);
            if (c->timer <= 0) { c->state = CS_IDLE; c->timer = 1.0f + frnd() * 2.0f; }
            return;
        }
        default: break;
    }
    if (fishy) {
        bool mine = FS.st >= FS_WAIT && FS.fish == idx;
        if (mine) {
            c->tx = (float)FS.bx; c->ty = (float)FS.by;
            float bd = mdist(c->x, c->y, (float)FS.bx, (float)FS.by);
            crit_move(c, bd > 1.4f ? 2.4f : 0.5f, dt);
            return;
        }
        c->timer -= dt;
        if (c->timer <= 0) { crit_pick(c, 1.5f, 6.0f); c->timer = 0.4f + frnd() * 3.0f; }
        crit_move(c, speed, dt);
        return;
    }
    switch (s->mv) {
        case M_FLUTTER:
            c->timer -= dt;
            if (c->timer <= 0) { crit_pick(c, 1.0f, 4.0f); c->timer = 0.3f + frnd() * 0.8f; if (s->hab & H_LIGHT && SKY.night > 0.5f && frnd() < 0.5f) { int lx = icell(c->x), ly = icell(c->y); (void)lx; (void)ly; } }
            crit_move(c, speed, dt);
            return;
        case M_STILL:
            c->timer -= dt;
            if (c->timer <= 0) { if (frnd() < 0.35f) crit_pick(c, 0.8f, 1.8f); c->timer = 3 + frnd() * 7; }
            crit_move(c, speed, dt);
            return;
        default: break;
    }
    // curious crows: when you stand still they come over for a look
    if (s->mv == M_BIRD && is_corvid(c->kind) && idle_time > 1.2f && d < 13.0f && d > 1.9f) {
        c->state = CS_CURIOUS;
        c->tx = SV.px + (c->x > SV.px ? 1 : -1) * 3.0f; c->ty = SV.py + (c->y > SV.py ? 1 : -1) * 0.6f;
        int cx = icell(c->tx), cy = icell(c->ty);
        if (!crit_cell_ok(c, cx, cy)) { c->tx = (float)icell(c->x); c->ty = (float)icell(c->y); }
        crit_move(c, 1.7f, dt);
        return;
    }
    if (c->state == CS_CURIOUS) { c->state = CS_IDLE; c->timer = 1.0f; }
    c->timer -= dt;
    if (c->state == CS_IDLE) {
        if (c->timer <= 0) {
            c->state = CS_WANDER;
            switch (s->mv) {
                case M_HOP: crit_pick(c, 0.9f, 2.0f); break;
                case M_SCURRY: crit_pick(c, 2.0f, 5.0f); break;
                case M_BIRD: crit_pick(c, 0.8f, 2.5f); break;
                default: crit_pick(c, 1.5f, 4.0f); break;
            }
        }
    } else {
        float sp = speed * (s->mv == M_HOP ? 2.4f : s->mv == M_SCURRY ? 1.0f : 1.0f);
        if (crit_move(c, sp, dt)) {
            c->state = CS_IDLE;
            switch (s->mv) {
                case M_HOP: c->timer = 0.5f + frnd() * 1.8f; break;
                case M_SCURRY: c->timer = 1.0f + frnd() * 4.0f; break;
                case M_BIRD: c->timer = 0.8f + frnd() * 2.5f; break;
                default: c->timer = 1.0f + frnd() * 4.0f; break;
            }
        }
    }
}

static void pit_logic(float dt) {
    // some nights the small mammals gather at the pit and mosh
    bool night = SKY.hour >= 21.0f || SKY.hour < 4.0f;
    bool night_ok = SKY.day % 3 == 2 || fabsf(SKY.moon_phase - 0.5f) < 0.07f;
    bool on = night && night_ok && !is_raining() && SKY.wx != WX_SNOW;
    if (on != pit_on) { pit_on = on; pit_announced = false; }
    if (!pit_on) return;
    float d = mdist(SV.px, SV.py, (float)W.pit_x, (float)W.pit_y);
    if (d > 45.0f) return;
    if (!pit_announced && d < 40.0f) { pit_announced = true; say("Thump, thump... small paws are stomping at the pit!"); }
    pit_t -= dt;
    if (pit_t > 0) return;
    pit_t = 0.4f;
    int n = 0;
    for (int i = 0; i < NCRIT; i++) if (CR[i].alive && CR[i].flag == 1) n++;
    if (n < 8 && npit_species > 0) {
        int sp = pit_species[irnd(0, npit_species - 1)];
        float a = frnd() * 6.2831853f, r = frnd() * 2.0f;
        int i = spawn_crit(sp, W.pit_x + cosf(a) * r / ASPECT, W.pit_y + sinf(a) * r * 0.8f);
        if (i >= 0) { CR[i].flag = 1; CR[i].timer = 0.1f; }
    }
}

static void crits_update(float dt) {
    for (int i = 0; i < NCRIT; i++) {
        Crit *c = &CR[i];
        if (!c->alive) continue;
        crit_update(c, i, dt);
        float d = mdist(c->x, c->y, SV.px, SV.py);
        if (d > 52.0f) c->alive = false;
        if (c->flag != 1 && c->state != CS_AIR && d > 24.0f) {   // out of sight and the wrong time of day: gone
            const Species *s = &SP[c->kind];
            if (!(s->when & daypart()) || !(s->seas & (1 << SKY.season))) if (frnd() < dt * 0.5f) c->alive = false;
        }
        if (!in_view_rect(icell(c->x), icell(c->y), 0) && d > 14 && frnd() < dt * 0.01f) c->alive = false;
        // a fish that wandered into a bridge or the shore cannot be there
        if (SP[c->kind].mv == M_SWIM && !crit_cell_ok(c, icell(c->x), icell(c->y))) c->alive = false;
    }
    pit_logic(dt);
    crit_spawn_t -= dt; water_spawn_t -= dt;
    if (crit_spawn_t <= 0) { if (count_crit(false) < 34) try_spawn(false, false); crit_spawn_t = 0.35f; }
    if (water_spawn_t <= 0) { if (count_crit(true) < 16) try_spawn(true, false); water_spawn_t = 0.6f; }
}

static void populate(void) {
    memset(CR, 0, sizeof CR);
    for (int i = 0; i < 80 && count_crit(false) < 30; i++) try_spawn(false, true);
    for (int i = 0; i < 40 && count_crit(true) < 12; i++) try_spawn(true, true);
}

// ---------- the net ----------
// where the net reaches, in cells. Two rows is as far as four cells sideways, because a cell is half as wide as it is tall.
void net_rect(int face, int *x0, int *y0, int *x1, int *y1) {
    int x = px_(), y = py_();
    switch (face) {
        case 0: *x0 = x + 1; *x1 = x + 4; *y0 = y - 1; *y1 = y + 1; break;
        case 1: *x0 = x - 4; *x1 = x - 1; *y0 = y - 1; *y1 = y + 1; break;
        case 2: *x0 = x - 2; *x1 = x + 2; *y0 = y + 1; *y1 = y + 2; break;
        default: *x0 = x - 2; *x1 = x + 2; *y0 = y - 2; *y1 = y - 1; break;
    }
}
static void do_net(void) {
    int x0, y0, x1, y1;
    net_rect(SV.face, &x0, &y0, &x1, &y1);
    SWG.kind = 1; SWG.t = 0; SWG.dur = 0.34f; SWG.x = SV.face;
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < NCRIT; i++) {
        Crit *c = &CR[i];
        if (!c->alive || c->air || SP[c->kind].mv == M_SWIM) continue;
        int cx = icell(c->x), cy = icell(c->y);
        if (cx < x0 || cx > x1 || cy < y0 || cy > y1) continue;
        float d = mdist(c->x, c->y, SV.px, SV.py);
        if (d < bd) { bd = d; best = i; }
    }
    if (best < 0) return;
    // the catch happens at the end of the swing, remembered here
    SWG.y = best;
}
static void net_resolve(void) {
    int i = SWG.y;
    if (i < 0 || i >= NCRIT || !CR[i].alive) return;
    // it may have moved out of the net during the swing
    int x0, y0, x1, y1;
    net_rect(SWG.x, &x0, &y0, &x1, &y1);
    int cx = icell(CR[i].x), cy = icell(CR[i].y);
    if (cx < x0 || cx > x1 || cy < y0 || cy > y1) { say("It got away!"); return; }
    if (catch_item(CR[i].kind, "Caught a")) CR[i].alive = false;
}

// ---------- the rod ----------
static int water_type_ok(int sp, int g) {
    const Species *s = &SP[sp];
    if (g == T_RIVER) return (s->hab & H_RIVER) != 0;
    if (g == T_POND) return (s->hab & H_POND) != 0;
    return (s->hab & H_SEA) != 0;
}
static void fish_stop(void) { FS.st = FS_NONE; FS.fish = -1; FS.tension = FS.progress = 0; }
static void do_cast(void) {
    int x = px_(), y = py_(), dx = DXS[SV.face], dy = DYS[SV.face];
    int first = -1;
    for (int k = 1; k <= 2; k++) { int wx = x + dx * k, wy = y + dy * k; if (wx > 0 && wy > 0 && wx < MAP_W - 1 && wy < MAP_H - 1 && is_water(W.g[wy][wx])) { first = k; break; } }
    if (first < 0) { say("You need to stand by the water to fish."); return; }
    int k = first;
    while (k < first + 3 && x + dx * (k + 1) > 1 && y + dy * (k + 1) > 1 && x + dx * (k + 1) < MAP_W - 2 && y + dy * (k + 1) < MAP_H - 2 && is_water(W.g[y + dy * (k + 1)][x + dx * (k + 1)])) k++;
    memset(&FS, 0, sizeof FS);
    FS.st = FS_CAST; FS.bx = x + dx * k; FS.by = y + dy * k; FS.t = 0.45f; FS.fish = -1;
    FS.wait = 2.5f + frnd() * 5.0f;
}
static bool fish_can_reach(const Crit *c, int bx, int by) {
    float dx = bx - c->x, dy = by - c->y;
    int n = (int)(fmaxf(fabsf(dx), fabsf(dy)) * 2) + 1;
    for (int k = 0; k <= n; k++) {
        int cx = icell(c->x + dx * k / n), cy = icell(c->y + dy * k / n);
        if (!crit_cell_ok(c, cx, cy)) return false;
    }
    return true;
}
static int find_fish(void) {
    int g = W.g[FS.by][FS.bx], best = -1;
    float bd = 1e9f;
    for (int i = 0; i < NCRIT; i++) {
        Crit *c = &CR[i];
        if (!c->alive || SP[c->kind].mv != M_SWIM || c->state == CS_FLEE) continue;
        if (!water_type_ok(c->kind, g)) continue;
        float d = mdist(c->x, c->y, (float)FS.bx, (float)FS.by);
        if (d < bd && d < 11.0f && fish_can_reach(c, FS.bx, FS.by)) { bd = d; best = i; }
    }
    if (best >= 0) return best;
    // nobody is near: one comes along from a little way off
    for (int t = 0; t < 140; t++) {
        int x = FS.bx + irnd(-9, 9), y = FS.by + irnd(-4, 4);
        if (x < 2 || y < 2 || x >= MAP_W - 2 || y >= MAP_H - 2 || !is_water(W.g[y][x])) continue;
        if (mdist((float)x, (float)y, (float)FS.bx, (float)FS.by) < 2.5f) continue;
        uint16_t hab = habitat_at(x, y);
        float tot = 0, wt[NSP_MAX];
        for (int s = 0; s < NSP; s++) { wt[s] = SP[s].mv == M_SWIM && water_type_ok(s, W.g[FS.by][FS.bx]) ? spawn_weight(s, hab) : 0; tot += wt[s]; }
        if (tot <= 0) continue;
        float r = frnd() * tot;
        for (int s = 0; s < NSP; s++) {
            r -= wt[s];
            if (r <= 0 && wt[s] > 0) {
                int i = spawn_crit(s, (float)x, (float)y);
                if (i >= 0 && !fish_can_reach(&CR[i], FS.bx, FS.by)) { CR[i].alive = false; break; }
                return i;
            }
        }
    }
    return -1;
}
static void fish_update(float dt) {
    FS.holding = plat_down(K_SPACE) || plat_down(K_ENTER);
    switch (FS.st) {
        case FS_CAST:
            FS.t -= dt;
            if (FS.t <= 0) { FS.st = FS_WAIT; FS.fish = find_fish(); if (FS.fish < 0) { say("Nothing seems to be here."); fish_stop(); } }
            break;
        case FS_WAIT: {
            if (FS.fish < 0 || !CR[FS.fish].alive) { FS.fish = find_fish(); if (FS.fish < 0) { say("Nothing is biting."); fish_stop(); return; } }
            Crit *c = &CR[FS.fish];
            FS.wait -= dt;
            float bd = mdist(c->x, c->y, (float)FS.bx, (float)FS.by);
            if (FS.wait < 1.4f && FS.nibbles == 0 && bd < 2.5f) FS.nibbles = 1;
            if (FS.wait < 0.7f && FS.nibbles == 1 && bd < 2.0f) FS.nibbles = 2;
            FS.t += dt;
            if (FS.wait <= 0) {
                if (bd > 1.8f) {   // still on its way
                    FS.wait = 0.3f;
                    if (FS.t > 9.0f) { say("Nothing is biting here. Try another spot."); fish_stop(); }
                    break;
                }
                FS.st = FS_BITE;
                int p = SP[c->kind].power;
                FS.bite_t = 1.0f - 0.04f * p;
            }
            break;
        }
        case FS_BITE:
            FS.bite_t -= dt;
            if (FS.bite_t <= 0) { say("Too slow, it got away."); if (FS.fish >= 0 && CR[FS.fish].alive) { CR[FS.fish].state = CS_FLEE; CR[FS.fish].timer = 2.0f; crit_flee_target(&CR[FS.fish], 8); } fish_stop(); }
            break;
        case FS_FIGHT: {
            int p = SP[CR[FS.fish].kind].power;
            if (p < 1) p = 1;
            FS.phase_t -= dt;
            if (FS.phase_t <= 0) {
                if (FS.phase == 0) { FS.phase = 1; FS.phase_t = 0.45f; }
                else if (FS.phase == 1) { FS.phase = 2; FS.phase_t = 0.5f + 0.06f * p + frnd() * 0.25f; }
                else { FS.phase = 0; FS.phase_t = 1.8f - 0.08f * p + frnd() * 0.9f; if (FS.phase_t < 0.7f) FS.phase_t = 0.7f; }
            }
            if (FS.holding) {
                if (FS.phase == 2) { FS.tension += (55.0f + 6.0f * p) * dt; FS.progress -= 3.0f * dt; }
                else { FS.tension += (14.0f + 1.6f * p) * dt; FS.progress += (42.0f - 2.4f * p) * dt; }
            } else {
                FS.tension -= 48.0f * dt;
                FS.progress -= (FS.phase == 2 ? 5.0f + 1.4f * p : 1.5f + 0.5f * p) * dt;
            }
            if (FS.tension < 0) FS.tension = 0;
            if (FS.tension >= 100) {
                say("The line snapped!");
                if (CR[FS.fish].alive) { CR[FS.fish].state = CS_FLEE; CR[FS.fish].timer = 2; crit_flee_target(&CR[FS.fish], 8); }
                fish_stop();
            } else if (FS.progress <= 0) {
                say("It got away...");
                if (CR[FS.fish].alive) { CR[FS.fish].state = CS_FLEE; CR[FS.fish].timer = 2; crit_flee_target(&CR[FS.fish], 8); }
                fish_stop();
            } else if (FS.progress >= 100) {
                int sp = CR[FS.fish].kind;
                if (catch_item(sp, "Reeled in a")) CR[FS.fish].alive = false;
                else { CR[FS.fish].state = CS_FLEE; CR[FS.fish].timer = 2; crit_flee_target(&CR[FS.fish], 8); }
                fish_stop();
            }
            break;
        }
        default: break;
    }
}
static void fish_action(void) {
    switch (FS.st) {
        case FS_NONE: do_cast(); break;
        case FS_WAIT:
            say("Nothing yet. Let it bite first.");
            if (FS.fish >= 0 && CR[FS.fish].alive && FS.nibbles >= 1) { CR[FS.fish].state = CS_FLEE; CR[FS.fish].timer = 1.5f; crit_flee_target(&CR[FS.fish], 6); }
            fish_stop();
            break;
        case FS_BITE:
            FS.st = FS_FIGHT; FS.tension = 25; FS.progress = 30; FS.phase = 0; FS.phase_t = 1.1f;
            break;
        default: break;
    }
}

// ---------- the shovel ----------
static int pick_element(float tier_boost) {
    static const float TW[6] = {0, 100, 45, 18, 7, 2.5f};
    float tot = 0, w[118];
    for (int z = 1; z <= 118; z++) { int t = el_tier_of(z); w[z - 1] = TW[t] * (t >= 4 ? tier_boost : 1.0f); tot += w[z - 1]; }
    float r = frnd() * tot;
    for (int z = 1; z <= 118; z++) { r -= w[z - 1]; if (r <= 0) return z; }
    return 1;
}
static int isle_pick_element(void) {
    if (isle_theme >= 0 && frnd() < 0.65f) return TH[isle_theme].el[irnd(0, 7)];
    return pick_element(isle_theme >= 0 ? 2.5f : 1.0f);
}
static void hole_add(int x, int y) {
    if (isle_theme >= 0) { W.o[y][x] = O_HOLE; return; }   // holes on an island are not saved
    if (SV.nholes >= MAXHOLES) { Hole *o = &SV.holes[0]; if (W.o[o->y][o->x] == O_HOLE) W.o[o->y][o->x] = O_NONE; memmove(&SV.holes[0], &SV.holes[1], sizeof(Hole) * (MAXHOLES - 1)); SV.nholes--; }
    SV.holes[SV.nholes++] = (Hole){(int16_t)x, (int16_t)y, (uint16_t)SKY.day};
    W.o[y][x] = O_HOLE;
}
static void hole_remove(int x, int y) {
    for (int i = 0; isle_theme < 0 && i < SV.nholes; i++) if (SV.holes[i].x == x && SV.holes[i].y == y) { memmove(&SV.holes[i], &SV.holes[i + 1], sizeof(Hole) * (SV.nholes - i - 1)); SV.nholes--; break; }
    if (W.o[y][x] == O_HOLE) W.o[y][x] = O_NONE;
}
static void do_dig(void) {
    int x = px_() + DXS[SV.face], y = py_() + DYS[SV.face];
    if (!dig_ground(x, y)) { say("You cannot dig there."); return; }
    if (W.o[y][x] == O_HOLE) { SWG.kind = 3; SWG.t = 0; SWG.dur = 0.3f; SWG.x = x; SWG.y = y; return; }
    if (bag_total() >= bag_cap()) { bag_full(); return; }
    SWG.kind = 2; SWG.t = 0; SWG.dur = 0.6f; SWG.x = x; SWG.y = y;
}
static void dig_resolve(void) {
    int x = SWG.x, y = SWG.y;
    int gi = glint_index(x, y);
    bool flower = W.o[y][x] == O_FLOWER;
    hole_add(x, y);
    if (gi >= 0) {
        gdone()[gi] = 1;
        int z = isle_pick_element();
        char nb[64];
        item_name(el_item(z), nb, sizeof nb);
        if (!catch_item(el_item(z), "You dug up")) { gdone()[gi] = 0; }
        return;
    }
    float r = frnd();
    if (r < 0.06f) { int z = pick_element(0.6f); catch_item(el_item(z), "You dug up"); }
    else if (r < 0.22f) { int s = sp_find(frnd() < 0.7f ? "Earthworm" : "Pill Bug"); if (s >= 0) catch_item(s, "You dug up an"); }
    else if (r < 0.30f && flower) say("You dug up the flower roots. Nothing else.");
    else say("Just dirt.");
}

// ---------- the town square, shop and menus ----------
static void build_shop_list(void) {
    nshop = 0;
    for (int cat = 0; cat < 7; cat++) for (int i = 0; i < NITEMS; i++) if (SV.bag[i] > 0 && item_cat(i) == cat) shop_list[nshop++] = i;
    if (shop_sel >= nshop) shop_sel = nshop - 1;
    if (shop_sel < 0) shop_sel = 0;
}
int shop_item(int i) { return i >= 0 && i < nshop ? shop_list[i] : -1; }
int shop_count(void) { return nshop; }
static void build_bag_list(void) {
    nbag = 0;
    for (int cat = 0; cat < 7; cat++) for (int i = 0; i < NITEMS; i++) if (SV.bag[i] > 0 && item_cat(i) == cat) bag_list[nbag++] = i;
    if (bag_sel >= nbag) bag_sel = nbag - 1;
    if (bag_sel < 0) bag_sel = 0;
}
int bag_item(int i) { return i >= 0 && i < nbag ? bag_list[i] : -1; }
int bag_count(void) { return nbag; }
static int sell_one(int item) {
    if (SV.bag[item] <= 0) return 0;
    SV.bag[item]--; int p = item_price(item); SV.money += p; if (SV.money > SV.max_money) SV.max_money = SV.money; save_dirty = true; return p;
}

static void pop_begin(const char *title) { memset(&POP, 0, sizeof POP); snprintf(POP.title, sizeof POP.title, "%s", title); POP.open = true; }
static void pop_add(const char *key, const char *label, int id) { if (POP.n < 12) { snprintf(POP.it[POP.n].key, 4, "%s", key); snprintf(POP.it[POP.n].label, 40, "%s", label); POP.it[POP.n].id = id; POP.n++; } }
// returns the id chosen, -1 still open, -2 closed
static int pop_key(uint16_t hid) {
    switch (hid) {
        case K_UP: POP.sel = POP.sel > 0 ? POP.sel - 1 : POP.n - 1; return -1;
        case K_DOWN: POP.sel = POP.sel + 1 < POP.n ? POP.sel + 1 : 0; return -1;
        case K_ENTER: case K_SPACE: return POP.n ? POP.it[POP.sel].id : -2;
        case K_ESC: case K_BKSP: return -2;
        default: break;
    }
    char ch = hid_char(hid);
    if (ch == 'm') return -2;
    if (ch) for (int i = 0; i < POP.n; i++) if (POP.it[i].key[0] == ch && POP.it[i].key[1] == 0) return POP.it[i].id;
    return -1;
}

enum { M_RESUME = 1, M_BAG, M_GUIDE, M_ELEM, M_TEXT, M_TITLE, M_MODE1, S_ALL1, S_EVERY, S_BAG, M_HELP, S_MAGIC, G_ASCII = 60, G_SCRAB };
static void open_menu(void) {
    pop_begin("Menu");
    pop_add("b", "Bag", M_BAG); pop_add("g", "Field Guide", M_GUIDE); pop_add("e", "Periodic Table", M_ELEM); pop_add("t", "Text Size", M_TEXT);
    pop_add("h", "How to Play", M_HELP);
    pop_add("s", "Save and go to the title", M_TITLE); pop_add("q", "Save and go to Mode 1", M_MODE1);
    pop_add("r", "Resume", M_RESUME);
    state = ST_MENU;
}
static void open_shop(void) {
    build_shop_list();
    state = ST_SHOP; POP.open = false;
}
static void open_shop_menu(void) {
    pop_begin("Shop");
    char b[40];
    pop_add("a", "Sell all of this kind", S_ALL1); pop_add("s", "Sell everything", S_EVERY);
    if (bag_upgrade_cost() > 0) { snprintf(b, sizeof b, "Bigger bag, %d acorns", bag_upgrade_cost()); pop_add("u", b, S_BAG); }
    if (bag_magic_cost() > 0) { snprintf(b, sizeof b, "Magic Bag, %d acorns", bag_magic_cost()); pop_add("w", b, S_MAGIC); }
}

static void start_talk(int i) {
    Vil *v = &VIL[i];
    char nm[48], g[200];
    const VSpecies *sp = &VSP[v->species];
    snprintf(nm, sizeof nm, "%s the %s", v->name, sp->name);
    dlg_begin(nm, sp->col);
    bool first = !SV.met[i];
    SV.met[i] = 1;
    greeting(v->pers, daypart(), SKY.wx, first, g, sizeof g);
    if (first) dlg_add("Oh, hello! I'm %s the %s, %s!", v->name, sp->name, sp->says);
    else if (irnd(0, 2) == 0) dlg_add("%s ...%s!", g, sp->says);
    else dlg_add("%s", g);
    if (v->mole && !SV.has_shovel) {
        dlg_add("Welcome to %s! Here, take this shovel.", W.town);
        dlg_add("Spots on the ground glint when something is buried there. Dig one up and you might find an element!");
        DLG.after = 1;
    } else if (v->shop) {
        dlg_begin(nm, sp->col);
        if (first) dlg_add("Welcome to the shop! I'm %s the %s. Bring me what you catch and dig up, and I'll pay in acorns.", v->name, sp->name);
        else dlg_add("%s", g);
        DLG.after = 2;
    } else {
        int n = NFACTS < NFACTS_MAX ? NFACTS : NFACTS_MAX;
        const Fact *f = &FACTS[v->order[SV.told[i] % n]];
        SV.told[i]++;
        dlg_add("Did you know? (%s)\n%s", f->topic, f->text);
        if (irnd(0, 4) == 0) dlg_add("Anyway, %s!", sp->says);
    }
    save_dirty = true;
    v->state = 2; v->face = 0;
    dlg_go();
}
static void end_talk(void) {
    for (int i = 0; i < nvil; i++) if (VIL[i].state == 2) VIL[i].state = 1;
}

// ---------- using the tool ----------
static int villager_in_front(void) {
    if (isle_theme >= 0) return -1;
    int x = px_(), y = py_();
    int best = -1; float bd = 1e9f;
    for (int i = 0; i < nvil; i++) {
        if (VIL[i].state == 0) continue;
        int dx = icell(VIL[i].x) - x, dy = icell(VIL[i].y) - y;
        bool hit = false;
        switch (SV.face) {
            case 0: hit = dx >= 1 && dx <= 2 && abs(dy) <= 1; break;
            case 1: hit = dx <= -1 && dx >= -2 && abs(dy) <= 1; break;
            case 2: hit = dy == 1 && abs(dx) <= 1; break;
            default: hit = dy == -1 && abs(dx) <= 1; break;
        }
        if (hit) { float d = mdist(VIL[i].x, VIL[i].y, SV.px, SV.py); if (d < bd) { bd = d; best = i; } }
    }
    return best;
}
static void open_boat(void);
static void open_game_door(int kind);
static void do_action(void) {
    if (SWG.kind) return;
    if (FS.st == FS_NONE || SV.tool != TOOL_ROD) {
        int v = villager_in_front();
        if (v >= 0) { start_talk(v); return; }
        // the shop door, or a house door
        int fx = px_() + DXS[SV.face], fy = py_() + DYS[SV.face];
        if (fx > 0 && fy > 0 && fx < MAP_W && fy < MAP_H) {
            if (W.o[fy][fx] == O_BOAT) { open_boat(); return; }
            if (W.o[fy][fx] == O_SHOPDOOR) {
                if (vil_awake(&VIL[1])) { start_talk(1); } else say("The shop is closed. Come back in the morning.");
                return;
            }
            if (W.o[fy][fx] == O_DOOR) {
                for (int b = 0; b < W.nbld; b++) if (W.bld[b].dx == fx && W.bld[b].dy == fy + 1 && W.bld[b].kind >= 2) { open_game_door(W.bld[b].kind); return; }
                for (int b = 0; b < W.nbld; b++) if (W.bld[b].dx == fx && W.bld[b].dy == fy + 1 && W.bld[b].vil >= 0) {
                    Vil *vv = &VIL[W.bld[b].vil];
                    if (vv->state == 0) { sayf("%s is %s.", vv->name, vil_awake(vv) ? "out" : "asleep. Zzz"); return; }
                }
                say("Nobody answers.");
                return;
            }
            if (W.o[fy][fx] == O_SIGN) { sayf("Welcome to %s. %s %d, %s.", W.town, SEASON_NAME[SKY.season], SKY.dom + 1, moon_name()); return; }
        }
    }
    switch (SV.tool) {
        case TOOL_NET: do_net(); break;
        case TOOL_ROD: fish_action(); break;
        case TOOL_SHOVEL: if (SV.has_shovel) do_dig(); else say("You do not have a shovel yet."); break;
    }
}
static void set_tool(int t) {
    if (t == TOOL_SHOVEL && !SV.has_shovel) { say("You do not have a shovel yet. Talk to the mole."); return; }
    if (FS.st != FS_NONE && FS.st != FS_FIGHT) fish_stop();
    if (FS.st == FS_FIGHT) return;
    SV.tool = t; save_dirty = true;
    tool_flash = 1.4f;   // the top and bottom show for a moment so you can see which tool you hold, over any message
}
static void next_tool(void) { int t = (SV.tool + 1) % NTOOLS; if (t == TOOL_SHOVEL && !SV.has_shovel) t = TOOL_NET; set_tool(t); }

// ---------- the player ----------
static const uint16_t DIRKEY[4] = {K_RIGHT, K_LEFT, K_DOWN, K_UP};
static void dir_push(int d) { for (int i = 0; i < ndir; i++) if (dir_stack[i] == d) return; if (ndir < 4) dir_stack[ndir++] = d; }
static void dir_pop(int d) { for (int i = 0; i < ndir; i++) if (dir_stack[i] == d) { memmove(&dir_stack[i], &dir_stack[i + 1], sizeof(int) * (ndir - i - 1)); ndir--; return; } }
static int want_dir(void) {
    for (int i = ndir - 1; i >= 0; i--) { if (plat_down(DIRKEY[dir_stack[i]])) return dir_stack[i]; dir_pop(dir_stack[i]); }
    return -1;
}
static void player_update(float dt) {
    sneaking = sneak_lock || plat_down(K_LSHIFT) || plat_down(229);
    step_t -= dt;
    if (moved_recent > 0) moved_recent -= dt;
    int d = want_dir();
    if (d < 0) { idle_time += dt; return; }
    hud_pin = false;   // moving again puts the top and bottom away
    if (FS.st == FS_FIGHT || SWG.kind) return;
    if (step_t > 0) return;
    int olddir = SV.face;
    SV.face = d;
    int nx = px_() + DXS[d], ny = py_() + DYS[d];
    bool first = olddir != d || idle_time > 0.12f;
    bool ok = walkable(nx, ny) && !occupied_by_vil(nx, ny, NULL);
    if (ok) {
        SV.px = (float)nx; SV.py = (float)ny; save_dirty = true;
        moved_recent = 0.6f; idle_time = 0;
        if (FS.st != FS_NONE && FS.st != FS_FIGHT) { fish_stop(); say("You reeled the line in."); }
    }
    float base = d < 2 ? 0.105f : 0.2f;
    if (sneaking) base *= 1.9f;
    step_t = first ? base + 0.09f : base;
    if (!first && !ok) step_t = base;
}

// ---------- the day ----------
static void new_day(void) {
    if (isle_theme >= 0) return;   // a visit to an island does not change the town, coming home catches up
    // holes fill themselves overnight
    for (int i = SV.nholes - 1; i >= 0; i--) if (SV.holes[i].day != (uint16_t)SKY.day) hole_remove(SV.holes[i].x, SV.holes[i].y);
    make_glints();
    save_dirty = true;
}
static void update_camera(void) {
    cam_x = px_() - view_cols / 2; cam_y = py_() - view_rows / 2;
    if (cam_x > MAP_W - view_cols) cam_x = MAP_W - view_cols;
    if (cam_y > MAP_H - view_rows) cam_y = MAP_H - view_rows;
    if (cam_x < 0) cam_x = 0;
    if (cam_y < 0) cam_y = 0;
}

// ---------- the magic boat ----------
// Face the boat from the beach and press Space. Three islands are offered, new every time, and the trip takes a couple of seconds.
// An island is made when the boat arrives and thrown away when it leaves. Only what you carry home is kept.
#define SAIL_SECS 2.4f
enum { B_ISLE0 = 40, B_HOME = 50 };
static void reset_scene(void) {
    memset(&FS, 0, sizeof FS); FS.fish = -1; memset(&SWG, 0, sizeof SWG);
    ndir = 0; step_t = 0; idle_time = 0; moved_recent = 0;
    update_camera();
    populate();
}
// The two game houses. Going in saves the town first, then the cyberdeck restarts into the game.
static void open_game_door(int kind) {
    pop_begin(kind == 2 ? "Asciiroids III" : "Scrabtris");
    pop_add("g", "Go in, the town is saved first", kind == 2 ? G_ASCII : G_SCRAB);
    pop_add("n", "Not now", M_RESUME);
    state = ST_MENU;
}
static void go_in(const char *project, const char *name) {
    mm_flush();
    if (!plat_launch(project)) { sayf("Nobody is home. %s is not installed in a slot.", name); state = ST_PLAY; }
}
static void open_boat(void) {
    if (isle_theme >= 0) {
        pop_begin("Magic Boat");
        pop_add("h", "Sail home", B_HOME);
        pop_add("s", "Stay on the island", M_RESUME);
        state = ST_MENU;
        return;
    }
    int order[NTHEME];
    for (int i = 0; i < NTHEME; i++) order[i] = i;
    for (int i = NTHEME - 1; i > 0; i--) { int j = irnd(0, i); int t = order[i]; order[i] = order[j]; order[j] = t; }
    pop_begin("Magic Boat, where to?");
    for (int k = 0; k < 3; k++) {
        offer_theme[k] = order[k]; offer_seed[k] = rnd() | 1;
        char nm[32], lab[64], key[2] = {(char)('1' + k), 0};
        island_name(offer_theme[k], offer_seed[k], nm, sizeof nm);
        snprintf(lab, sizeof lab, "%s, %s", nm, TH[offer_theme[k]].kind);
        pop_add(key, lab, B_ISLE0 + k);
    }
    pop_add("n", "Not now", M_RESUME);
    state = ST_MENU;
}
static void sail_begin(int home, int k) {
    if (!home) {
        if (!home_copy) home_copy = plat_alloc(sizeof(World));
        if (!home_copy) { say("The boat will not start, there is no memory for it."); state = ST_PLAY; return; }
        sail_theme = offer_theme[k]; sail_seed = offer_seed[k];
        island_name(sail_theme, sail_seed, isle_name, sizeof isle_name);
    }
    sail_home = home; sail_t = 0; state = ST_SAIL;
}
static void arrive_island(void) {
    memcpy(home_copy, &W, sizeof W);
    home_px = SV.px; home_py = SV.py; home_face = SV.face;
    island_generate(sail_seed, &TH[sail_theme].gen);
    snprintf(W.town, sizeof W.town, "%.23s", isle_name);
    isle_theme = sail_theme;
    SV.px = (float)W.dock_x; SV.py = (float)W.dock_y; SV.face = 3;
    make_isle_glints();
    reset_scene();
    state = ST_PLAY;
    sayf("Welcome to %s! Rare things live here.", isle_name);
}
static void arrive_home(void) {
    memcpy(&W, home_copy, sizeof W);
    isle_theme = -1; isle_name[0] = 0;
    SV.px = home_px; SV.py = home_py; SV.face = home_face;
    for (int i = SV.nholes - 1; i >= 0; i--) if (SV.holes[i].day != (uint16_t)SKY.day) hole_remove(SV.holes[i].x, SV.holes[i].y);   // a night passed while away
    make_glints();
    last_day = SKY.day;
    reset_scene();
    state = ST_PLAY;
    say("Home again.");
    save_dirty = true;
}

// ---------- starting and loading ----------
static void setup_after_world(void) {
    isle_theme = -1; isle_name[0] = 0; hud_pin = false; tool_flash = 0; sneak_lock = false;
    if (!walkable(px_(), py_())) { SV.px = (float)W.plaza_x; SV.py = (float)(W.plaza_y + 1); }   // an older save whose spot is now a tree
    init_villagers();
    npit_species = 0;
    static const char *const PN[] = {"Field Mouse", "Meadow Vole", "Common Shrew", "Harvest Mouse", "Hazel Dormouse", "Hedgehog", "Chipmunk", "Least Weasel", "Pika", "Star-nosed Mole", "Opossum"};
    for (unsigned i = 0; i < sizeof PN / sizeof PN[0]; i++) { int s = sp_find(PN[i]); if (s >= 0) pit_species[npit_species++] = s; }
    for (int i = 0; i < SV.nholes; i++) if (W.o[SV.holes[i].y][SV.holes[i].x] == O_NONE) W.o[SV.holes[i].y][SV.holes[i].x] = O_HOLE;
    make_glints();
    last_day = SKY.day;
    memset(&FS, 0, sizeof FS); FS.fish = -1; memset(&SWG, 0, sizeof SWG);
    ndir = 0; step_t = 0; idle_time = 0; moved_recent = 0; pit_on = false; pit_t = 0;
    view_cols = plat_cols; view_rows = plat_rows - sky_rows(plat_rows);   // the bottom row is the bar when it shows and ground when it does not
    update_camera();
    populate();
}
void new_game(int slot) {
    memset(&SV, 0, sizeof SV);
    SV.seed = hash32(plat_seed(), rnd()) | 1;
    world_generate(SV.seed);
    SV.px = (float)W.plaza_x; SV.py = (float)(W.plaza_y + 1);
    SV.face = 2; SV.tool = TOOL_NET;
    SV.day = 0; SV.hour_x100 = 740;
    sky_init(0, 7.4f);
    SKY.wx = WX_CLEAR; SKY.cover = 0.15f; SKY.wx_left = 6.0f;
    cur_slot = slot;
    setup_after_world();
    state = ST_PLAY;
    say("Welcome! Find the mole by the plaza. Space uses a tool.");
    save_dirty = true;
    if (slot >= 0) save_write(slot);
}

static void sync_save_fields(void) { if (isle_theme < 0) SV.seed = W.seed; SV.day = SKY.day; SV.hour_x100 = (int)(SKY.hour * 100.0f); }
static float warn_cool;
void mm_flush(void) {
    if (state == ST_TITLE || cur_slot < 0) return;
    sync_save_fields();
    // On an island the save keeps the spot on the shore at home where the boat was boarded, the island itself is never saved.
    float ox = SV.px, oy = SV.py; int of = SV.face;
    if (isle_theme >= 0) { SV.px = home_px; SV.py = home_py; SV.face = home_face; }
    bool wrote = save_write(cur_slot);
    SV.px = ox; SV.py = oy; SV.face = of;
    if (wrote) { save_dirty = false; return; }
    if (warn_cool <= 0) { say("Could not save. Is the SD card in?"); warn_cool = 60; }
}
void load_game(int slot) {
    if (!save_read(slot)) { say("That save could not be read."); return; }
    world_generate(SV.seed);
    sky_init(SV.day, SV.hour_x100 / 100.0f);
    cur_slot = slot;
    setup_after_world();
    state = ST_PLAY;
    sayf("Welcome back to %s.", W.town);
}
static void title_enter(void) {
    state = ST_TITLE; isle_theme = -1; hud_pin = false;
    save_scan(slots);
    title_sel = 0;
    for (int i = 0; i < NSLOTS_SAVE; i++) if (slots[i].used) { title_sel = i; break; }
}
const SlotInfo *title_slots(void) { return slots; }
void mm_init(void) {
    rnd_seed(plat_seed());
    world_generate(0xC0FFEE);
    sky_init(0, 17.2f);
    SKY.wx = WX_CLEAR; SKY.wx_left = 99;
    memset(&SV, 0, sizeof SV);
    title_enter();
}

// ---------- screens other than the town ----------
static void close_dialog(void) {
    int after = DLG.after;
    DLG.after = 0;
    end_talk();
    state = ST_PLAY;
    if (after == 1) { SV.has_shovel = true; SV.tool = TOOL_SHOVEL; save_dirty = true; say("You got a shovel! Dig where the ground glints."); }
    else if (after == 2) open_shop();
}
static int dlg_len(void) { return (int)strlen(DLG.text[DLG.i]); }

static int el_at(int row, int col) { for (int z = 1; z <= 118; z++) { int r, c; el_pos(z, &r, &c); if (r == row && c == col) return z; } return 0; }
static void elem_move(int dr, int dc) {
    int r, c; el_pos(elem_z, &r, &c);
    if (dc) { int z = elem_z + dc; if (z < 1) z = 118; if (z > 118) z = 1; elem_z = z; return; }
    static const int ROWS[] = {1, 2, 3, 4, 5, 6, 7, 9, 10};
    int ri = 0; for (int i = 0; i < 9; i++) if (ROWS[i] == r) ri = i;
    for (int step = 1; step < 9; step++) {
        int nr = ROWS[((ri + dr * step) % 9 + 9) % 9];
        int best = 0, bd = 99;
        for (int cc = 1; cc <= 18; cc++) { int z = el_at(nr, cc); if (z && abs(cc - c) < bd) { bd = abs(cc - c); best = z; } }
        if (best) { elem_z = best; return; }
    }
}

static int guide_count_cat(int cat) { int n = 0; for (int i = 0; i < NSP; i++) if (SP[i].cat == cat) n++; return n; }
int guide_species(int cat, int k) { int n = 0; for (int i = 0; i < NSP; i++) if (SP[i].cat == cat) { if (n == k) return i; n++; } return -1; }
int guide_total(int cat) { return guide_count_cat(cat); }

static void apply_menu(int id) {
    switch (id) {
        case M_BAG: build_bag_list(); state = ST_BAG; break;
        case M_GUIDE: state = ST_GUIDE; break;
        case M_ELEM: state = ST_ELEM; break;
        case M_HELP: state = ST_HELP; break;
        case G_ASCII: go_in("asciiroids-iii", "Asciiroids III"); if (state == ST_MENU) state = ST_PLAY; break;
        case G_SCRAB: go_in("scrabtris", "Scrabtris"); if (state == ST_MENU) state = ST_PLAY; break;
        case B_HOME: sail_begin(1, 0); break;
        case B_ISLE0: case B_ISLE0 + 1: case B_ISLE0 + 2: sail_begin(0, id - B_ISLE0); break;
        case M_TEXT: plat_set_font((plat_font + 1) % 3); view_cols = plat_cols; view_rows = plat_rows - sky_rows(plat_rows); update_camera(); state = ST_PLAY; sayf("Text size %d of 3.", plat_font + 1); break;
        case M_TITLE: mm_flush(); title_enter(); break;
        case M_MODE1: mm_flush(); plat_quit(); state = ST_PLAY; break;
        default: state = ST_PLAY; break;
    }
}
static void shop_sell(int mode) {
    build_shop_list();
    if (!nshop) { say("You have nothing to sell."); return; }
    int total = 0, n = 0;
    if (mode == 0) { int it = shop_list[shop_sel]; total = sell_one(it); n = total > 0; }
    else if (mode == 1) { int it = shop_list[shop_sel]; while (SV.bag[it] > 0) { total += sell_one(it); n++; } }
    else { for (int i = 0; i < NITEMS; i++) while (SV.bag[i] > 0) { total += sell_one(i); n++; } }
    if (n) sayf("Sold %d for %d acorns.", n, total);
    build_shop_list();
    if (mode == 2) mm_flush();
}
static void buy_magic(void) {
    int c = bag_magic_cost();
    if (!c) { say("You already have the Magic Bag. Press x to stretch it."); return; }
    if (SV.money < c) { sayf("The Magic Bag costs %d acorns.", c); return; }
    SV.money -= c; SV.magic = 1; SV.stretch = 0; save_dirty = true;
    say("You got the Magic Bag! Press x to double or quadruple its size.");
    mm_flush();
}
static void shop_key(uint16_t hid) {
    if (POP.open) {
        int id = pop_key(hid);
        if (id == -1) return;
        POP.open = false;
        if (id == S_ALL1) shop_sell(1);
        else if (id == S_EVERY) shop_sell(2);
        else if (id == S_BAG) { int c = bag_upgrade_cost(); if (c && SV.money >= c) { SV.money -= c; SV.bag_lvl++; save_dirty = true; sayf("Your bag now holds %d things.", bag_cap()); } else say("Not enough acorns yet."); }
        else if (id == S_MAGIC) buy_magic();
        return;
    }
    char ch = hid_char(hid);
    if (hid == K_ESC) { state = ST_PLAY; mm_flush(); return; }
    if (hid == K_UP) { if (nshop) shop_sel = shop_sel > 0 ? shop_sel - 1 : nshop - 1; }
    else if (hid == K_DOWN) { if (nshop) shop_sel = shop_sel + 1 < nshop ? shop_sel + 1 : 0; }
    else if (hid == K_ENTER || hid == K_SPACE) shop_sell(0);
    else if (ch == 'a') shop_sell(1);
    else if (ch == 's') shop_sell(2);
    else if (ch == 'u') { int c = bag_upgrade_cost(); if (c && SV.money >= c) { SV.money -= c; SV.bag_lvl++; save_dirty = true; sayf("Your bag now holds %d things.", bag_cap()); } else if (c) say("Not enough acorns yet."); else say("Your bag is as big as it gets."); }
    else if (ch == 'w') buy_magic();
    else if (ch == 'x') bag_stretch_next();
    else if (ch == 'm') open_shop_menu();
}

void mm_chord(void) { ctrl_chord = true; }
void mm_key(uint16_t hid, bool down) {
    // Ctrl on its own, pressed and let go with no other key between, picks the next tool.
    if (hid == K_LCTRL) {
        if (down) ctrl_chord = false;
        else if (!ctrl_chord && state == ST_PLAY) next_tool();
        return;
    }
    if (down) ctrl_chord = true;
    if (!down) return;
    char ch = hid_char(hid);
    switch (state) {
        case ST_TITLE:
            if (hid == K_UP) title_sel = title_sel > 0 ? title_sel - 1 : NSLOTS_SAVE - 1;
            else if (hid == K_DOWN) title_sel = title_sel + 1 < NSLOTS_SAVE ? title_sel + 1 : 0;
            else if (hid == K_ENTER || hid == K_SPACE) {
                if (!plat_save_dir()) { new_game(-1); say("No SD card, so this town will not be saved."); }
                else if (slots[title_sel].used) load_game(title_sel);
                else new_game(title_sel);
            }
            else if ((ch == 'd' || hid == K_BKSP) && slots[title_sel].used) { confirm_slot = title_sel; state = ST_CONFIRM; }
            else if (hid == K_ESC) plat_quit();
            break;
        case ST_CONFIRM:
            if (ch == 'y') { save_delete(confirm_slot); title_enter(); }
            else if (ch == 'n' || hid == K_ESC || hid == K_ENTER) state = ST_TITLE;
            break;
        case ST_PLAY:
            if (hid == K_RIGHT || hid == K_LEFT || hid == K_DOWN || hid == K_UP) {
                int d = hid == K_RIGHT ? 0 : hid == K_LEFT ? 1 : hid == K_DOWN ? 2 : 3;
                dir_push(d);
                if (idle_time > 0.12f && FS.st != FS_FIGHT) step_t = 0;
            }
            else if (hid == K_SPACE || hid == K_ENTER) { if (FS.st != FS_FIGHT) do_action(); }
            else if (hid == K_TAB) { build_bag_list(); state = ST_BAG; }
            else if (hid == K_CAPS) { sneak_lock = !sneak_lock; say(sneak_lock ? "Tiptoe is locked on." : "Tiptoe is off."); }
            else if (hid == K_1) set_tool(TOOL_NET);
            else if (hid == K_1 + 1) set_tool(TOOL_ROD);
            else if (hid == K_1 + 2) set_tool(TOOL_SHOVEL);
            else if (hid == K_ESC) {   // a line in the water is reeled in first, then Esc shows the top and bottom, and Esc again opens the menu
                if (FS.st != FS_NONE && FS.st != FS_FIGHT) { fish_stop(); say("You reeled the line in."); }
                else if (!hud_pin) hud_pin = true;
                else { hud_pin = false; open_menu(); }
            }
            else if (ch == 'm') open_menu();
            else if (ch == 'x') bag_stretch_next();
            else if (ch == 'b') { build_bag_list(); state = ST_BAG; }
            else if (ch == 'g') state = ST_GUIDE;
            else if (ch == 'e') state = ST_ELEM;
            break;
        case ST_DIALOG:
            if (hid == K_ESC) close_dialog();
            else if (hid == K_SPACE || hid == K_ENTER) {
                if (DLG.reveal < dlg_len()) DLG.reveal = (float)dlg_len();
                else if (DLG.i + 1 < DLG.n) { DLG.i++; DLG.reveal = 0; }
                else close_dialog();
            }
            break;
        case ST_MENU: {
            int id = pop_key(hid);
            if (id == -1) break;
            if (id == -2 || id == M_RESUME) { state = ST_PLAY; break; }
            apply_menu(id);
            break;
        }
        case ST_BAG:
            if (hid == K_ESC || hid == K_TAB || ch == 'b') state = ST_PLAY;
            else if (ch == 'x') bag_stretch_next();
            else if (hid == K_UP) { if (nbag) bag_sel = bag_sel > 0 ? bag_sel - 1 : nbag - 1; }
            else if (hid == K_DOWN) { if (nbag) bag_sel = bag_sel + 1 < nbag ? bag_sel + 1 : 0; }
            break;
        case ST_SHOP: shop_key(hid); break;
        case ST_GUIDE:
            if (hid == K_ESC || ch == 'g') state = ST_PLAY;
            else if (hid == K_LEFT) { guide_tab = (guide_tab + 5) % 6; guide_sel = 0; }
            else if (hid == K_RIGHT) { guide_tab = (guide_tab + 1) % 6; guide_sel = 0; }
            else if (hid == K_UP) { int n = guide_count_cat(guide_tab); guide_sel = guide_sel > 0 ? guide_sel - 1 : n - 1; }
            else if (hid == K_DOWN) { int n = guide_count_cat(guide_tab); guide_sel = guide_sel + 1 < n ? guide_sel + 1 : 0; }
            break;
        case ST_HELP: if (hid == K_ESC || hid == K_ENTER || hid == K_SPACE || ch == 'h') state = ST_PLAY; break;
        case ST_ELEM:
            if (hid == K_ESC || ch == 'e') state = ST_PLAY;
            else if (hid == K_LEFT) elem_move(0, -1);
            else if (hid == K_RIGHT) elem_move(0, 1);
            else if (hid == K_UP) elem_move(-1, 0);
            else if (hid == K_DOWN) elem_move(1, 0);
            break;
        default: break;
    }
}

static void swing_update(float dt) {
    if (!SWG.kind) return;
    float before = SWG.t;
    SWG.t += dt;
    if (SWG.kind == 1 && before < SWG.dur * 0.45f && SWG.t >= SWG.dur * 0.45f) net_resolve();
    if (SWG.t >= SWG.dur) {
        if (SWG.kind == 2) dig_resolve();
        else if (SWG.kind == 3) { hole_remove(SWG.x, SWG.y); say("You filled the hole."); }
        SWG.kind = 0;
    }
}

void mm_update(float dt) {
    if (dt > 0.1f) dt = 0.1f;
    tsim += dt;
    if (MSG_T > 0) MSG_T -= dt;
    if (tool_flash > 0) tool_flash -= dt;
    if (warn_cool > 0) warn_cool -= dt;
    if (state != ST_PLAY) hud_pin = false;
    switch (state) {
        case ST_SAIL:
            sky_update(dt);
            sail_t += dt;
            if (sail_t >= SAIL_SECS) { if (sail_home) arrive_home(); else arrive_island(); }
            break;
        case ST_TITLE: case ST_CONFIRM:
            sky_update(dt * 9.0f);
            SKY.wx = WX_CLEAR; SKY.wx_left = 99; SKY.cover += (0.2f - SKY.cover) * dt;
            break;
        case ST_DIALOG: {
            float prev = DLG.reveal;
            DLG.reveal += dt * 75.0f;
            if (DLG.reveal > dlg_len()) DLG.reveal = (float)dlg_len();
            (void)prev;
            break;
        }
        case ST_PLAY: {
            play_acc += dt; if (play_acc >= 1.0f) { SV.play_seconds += (uint32_t)play_acc; play_acc -= (float)(int)play_acc; }
            sky_update(dt);
            if (SKY.day != last_day) { last_day = SKY.day; new_day(); }
            player_update(dt);
            if (FS.st != FS_NONE) fish_update(dt);
            swing_update(dt);
            crits_update(dt);
            if (isle_theme < 0) for (int i = 0; i < nvil; i++) vil_update(&VIL[i], dt);
            update_camera();
            save_timer += dt;
            if (save_dirty && save_timer > 15.0f && cur_slot >= 0) { mm_flush(); save_timer = 0; }
            break;
        }
        default: break;
    }
}
