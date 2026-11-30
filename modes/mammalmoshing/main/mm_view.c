// Everything that is drawn: the sky strip, the town, creatures, tool effects, and every screen on top of it.
// One cell is one tile. Colours come from the season, then the light of the moment (mm_sky.c), then lamps and lit windows.
#include "mm.h"
#include "mm_ui.h"

const SlotInfo *title_slots(void);
int guide_species(int cat, int k);
int guide_total(int cat);

static Cell *CB;
static int cols, rows;

void put(Cell *c, int ccols, int crows, int r, int col, uint16_t cp, uint16_t fg, uint16_t bg, uint8_t at) {
    if (r < 0 || r >= crows || col < 0 || col >= ccols) return;
    Cell *p = &c[r * ccols + col];
    p->cp = cp; p->fg = fg; p->bg = bg; p->at = at;
}
// UTF-8 aware, because a few of the texts have an arrow or a dot in them
static int utf8_next(const char **s) {
    const unsigned char *p = (const unsigned char *)*s;
    int cp = *p;
    if (cp < 0x80) { (*s)++; return cp; }
    if ((cp & 0xE0) == 0xC0) { cp = ((cp & 0x1F) << 6) | (p[1] & 0x3F); *s += 2; return cp; }
    if ((cp & 0xF0) == 0xE0) { cp = ((cp & 0x0F) << 12) | ((p[1] & 0x3F) << 6) | (p[2] & 0x3F); *s += 3; return cp; }
    (*s)++; return '?';
}
int puts_at(Cell *c, int ccols, int crows, int r, int col, const char *s, uint16_t fg, uint16_t bg, uint8_t at) {
    int n = 0;
    while (*s) { int cp = utf8_next(&s); put(c, ccols, crows, r, col + n, (uint16_t)cp, fg, bg, at); n++; }
    return n;
}
// breaks a text into lines no wider than width, at spaces, a \n forces a break
int wrap_text(const char *s, int width, char lines[][96], int maxlines) {
    int n = 0, len = 0;
    char word[96]; int wl = 0;
    if (width > 90) width = 90;
    lines[0][0] = 0;
    for (const char *p = s;; p++) {
        char ch = *p;
        if (ch == ' ' || ch == '\n' || ch == 0) {
            if (wl) {
                if (len && len + 1 + wl > width) { if (++n >= maxlines) return maxlines; lines[n][0] = 0; len = 0; }
                if (len) { lines[n][len++] = ' '; }
                memcpy(&lines[n][len], word, (size_t)wl); len += wl; lines[n][len] = 0; wl = 0;
            }
            if (ch == '\n') { if (++n >= maxlines) return maxlines; lines[n][0] = 0; len = 0; }
            if (ch == 0) break;
        } else if (wl < 90) word[wl++] = ch;
    }
    return n + 1;
}

int sky_rows(int r) { return r >= 24 ? 5 : r >= 18 ? 4 : 3; }
void view_init(void) {}

// ---------- colours ----------
static uint16_t mixc(uint16_t a, uint16_t b, int t) {   // t 0 to 256, 256 is all b
    int r = (c_r(a) * (256 - t) + c_r(b) * t) >> 8, g = (c_g(a) * (256 - t) + c_g(b) * t) >> 8, bl = (c_b(a) * (256 - t) + c_b(b) * t) >> 8;
    return RGB(r, g, bl);
}
static uint16_t scale(uint16_t c, int pct) {
    int r = c_r(c) * pct / 100, g = c_g(c) * pct / 100, b = c_b(c) * pct / 100;
    return RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}
#define C3(r, g, b) RGB(r, g, b)
static uint16_t lit_sprite(uint16_t c) {   // people and animals stay a bit easier to see in the dark than the ground does
    uint16_t l = lit(c);
    if (SKY.night > 0) l = mixc(l, c, (int)(SKY.night * 90));
    return l;
}
static uint16_t warm(uint16_t c) { int r = c_r(c) * 115 / 100 + 46, g = c_g(c) * 105 / 100 + 28, b = c_b(c) * 72 / 100; return RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b); }
static uint16_t FOGC;

static uint8_t glow[100 * 40];
static uint16_t shade(uint16_t c, int g) {
    uint16_t l = lit(c);
    if (g && SKY.night > 0.05f) l = mixc(l, warm(c), (int)(g * SKY.night));
    if (SKY.wx == WX_FOG) l = mixc(l, FOGC, 80);
    return l;
}

// ---------- the ground ----------
static const uint16_t GRASS_BG[4] = {C3(52, 120, 50), C3(40, 102, 40), C3(116, 104, 42), C3(204, 212, 224)};
static const uint16_t GRASS_FG[4] = {C3(94, 172, 74), C3(72, 142, 54), C3(172, 138, 52), C3(238, 244, 250)};
static const uint16_t FOR_BG[4] = {C3(34, 88, 42), C3(26, 74, 34), C3(74, 66, 34), C3(178, 190, 202)};
static const uint16_t FOR_FG[4] = {C3(62, 122, 62), C3(48, 102, 48), C3(122, 92, 44), C3(216, 228, 238)};

typedef struct { uint16_t cp, fg, bg; } Tile;
static Tile ground_tile(int x, int y, float t) {
    int season = SKY.season;
    uint8_t v = W.v[y][x];
    Tile k = {' ', 0, 0};
    switch (W.g[y][x]) {
        case T_GRASS:
            k.bg = GRASS_BG[season]; k.fg = GRASS_FG[season];
            if (v % 5 == 0) k.cp = season == 3 ? 0x00B7 : '"'; else if (v % 5 == 1) k.cp = season == 3 ? '.' : ','; else if (v % 11 == 2) k.cp = '\'';
            if (season == 2 && v % 9 == 3) { k.cp = '\''; k.fg = C3(212, 106, 40); }   // fallen leaves
            break;
        case T_FOREST:
            k.bg = FOR_BG[season]; k.fg = FOR_FG[season];
            if (v % 4 == 0) k.cp = ','; else if (v % 7 == 1) k.cp = ':'; else if (v % 9 == 2) k.cp = '`';
            break;
        case T_SAND:
            k.bg = season == 3 ? C3(224, 218, 204) : C3(214, 192, 134); k.fg = season == 3 ? C3(240, 236, 226) : C3(192, 168, 110);
            if (v % 4 == 0) k.cp = 0x00B7; else if (v % 9 == 1) k.cp = '.';
            break;
        case T_DIRT: k.bg = C3(148, 110, 74); k.fg = C3(126, 92, 60); if (v % 3 == 0) k.cp = 0x00B7; else if (v % 7 == 1) k.cp = '.'; break;
        case T_STONE: k.bg = C3(142, 142, 152); k.fg = C3(118, 118, 130); if ((x + y) % 2 == 0) k.cp = 0x2591; break;
        case T_BRIDGE: {
            int d = bridge_dir(x, y);
            k.bg = ((x + y) & 1) ? C3(154, 106, 58) : C3(142, 96, 50); k.fg = C3(92, 58, 28);
            k.cp = d == 1 ? 0x2550 : d == 2 ? 0x2551 : 0x256C;
            break;
        }
        default: {
            int g = W.g[y][x];
            uint16_t bg, fg;
            if (g == T_SEA) { bg = C3(22, 58, 130); fg = C3(62, 112, 204); }
            else if (g == T_SEA_SHALLOW) { bg = C3(50, 122, 192); fg = C3(132, 192, 236); }
            else if (g == T_RIVER) { bg = C3(44, 106, 194); fg = C3(118, 178, 242); }
            else { bg = C3(50, 118, 200); fg = C3(126, 186, 244); }
            float ph = sinf(t * 1.6f + x * 0.42f + y * 0.9f + v * 0.05f);
            k.bg = bg; k.fg = fg;
            if (ph > 0.6f) k.cp = 0x2248; else if (ph > 0.0f) k.cp = '~'; else k.cp = ' ';
            if (SKY.sun_el > 0.3f && SKY.wx == WX_CLEAR && ((hash32((uint32_t)(x * 7 + y * 131), (uint32_t)(t * 2.5f)) & 63) == 0)) { k.cp = 0x00B7; k.fg = C3(255, 255, 255); }
            break;
        }
    }
    return k;
}

static const uint16_t FLOWERC[5] = {C3(240, 120, 172), C3(250, 222, 80), C3(246, 246, 240), C3(112, 162, 250), C3(240, 84, 72)};

// puts the object on a tile. Returns false if the tile is left alone.
static void object_tile(int x, int y, Tile *k, float t) {
    int o = W.o[y][x];
    uint8_t v = W.v[y][x];
    int s = SKY.season;
    (void)t;
    switch (o) {
        case O_OAK: {
            k->bg = scale(k->bg, 82);
            if (s == 3) { k->cp = 0x03A8; k->fg = C3(124, 92, 70); }
            else {
                k->cp = 0x2663;
                static const uint16_t AU[4] = {C3(226, 130, 34), C3(202, 66, 42), C3(224, 186, 52), C3(160, 124, 42)};
                k->fg = s == 0 ? (v % 5 == 0 ? C3(242, 152, 202) : C3(68, 172, 72)) : s == 1 ? C3(38, 134, 50) : AU[v & 3];
            }
            break;
        }
        case O_BIRCH: {
            k->bg = scale(k->bg, 82);
            if (s == 3) { k->cp = 0x03A8; k->fg = C3(212, 206, 196); }
            else { k->cp = 0x2663; k->fg = s == 0 ? C3(152, 212, 122) : s == 1 ? C3(112, 182, 92) : C3(234, 202, 72); }
            break;
        }
        case O_PINE: k->bg = scale(k->bg, 80); k->cp = 0x2660; k->fg = s == 3 ? C3(196, 222, 226) : C3(30, 98, 60); break;
        case O_BUSH: k->cp = '&'; k->fg = s == 0 ? C3(62, 142, 62) : s == 1 ? (v % 4 == 0 ? C3(190, 60, 70) : C3(42, 120, 52)) : s == 2 ? C3(156, 102, 42) : C3(160, 170, 164); break;
        case O_FLOWER:
            if (s == 3 || (s == 2 && v % 3)) break;
            k->cp = '*'; k->fg = FLOWERC[v % 5]; break;
        case O_ROCK: k->cp = 'o'; k->fg = C3(136, 136, 144); break;
        case O_BOULDER: k->cp = 0x25CF; k->fg = C3(112, 114, 124); break;
        case O_STUMP: k->cp = 0x2584; k->fg = C3(124, 84, 50); break;
        case O_REED: k->cp = '|'; k->fg = C3(100, 154, 62); break;
        case O_LILY: k->cp = 'o'; k->fg = s == 1 && v % 3 == 0 ? C3(246, 150, 200) : C3(72, 152, 72); break;
        case O_LAMP: k->cp = 0x252C; k->fg = C3(236, 226, 176); break;
        case O_SIGN: k->cp = 0x2261; k->fg = C3(190, 140, 78); break;
        case O_HOLE: k->cp = 0x25D8; k->fg = C3(70, 48, 32); break;
        case O_MUSH: k->cp = 0x03C4; k->fg = C3(226, 74, 62); break;
        case O_BOAT: k->cp = 0x0394; k->fg = C3(255, 246, 220); k->bg = mixc(k->bg, C3(120, 70, 40), 80); break;   // a little sailboat
        default: break;
    }
}

// ---------- buildings ----------
static const uint16_t ROOF[8] = {C3(204, 74, 62), C3(76, 116, 206), C3(224, 182, 62), C3(94, 164, 94), C3(184, 94, 172), C3(232, 134, 62), C3(72, 172, 172), C3(204, 124, 144)};
static const char *const HOUSE[4] = {" ^^^^^ ", "rrrrrrr", "wgwwwgw", "wwwkwww"};
static const char *const SHOPS[4] = {" ^^^^^^^ ", "rr#SHOP#r", "aAaAaAaAa", "wgwwkwwgw"};
static const char *const HANGAR[4] = {" ^^^^^ ", "zzzRzzz", "mpmmmpm", "mmmkmmm"};   // the Asciiroids house, a star field with a rocket over steel walls
static const char *const LETTERS[4] = {" ^^^^^ ", "ttttttt", "qgqqqgq", "qqqkqqq"};   // the Scrabtris house, a row of letter tiles over tiled walls
static const uint16_t TILEC[7] = {C3(236, 96, 84), C3(240, 170, 70), C3(238, 214, 84), C3(104, 190, 96), C3(84, 172, 226), C3(150, 120, 220), C3(226, 120, 182)};
static void draw_buildings(int vr0, int skyh) {
    for (int b = 0; b < W.nbld; b++) {
        const Building *bd = &W.bld[b];
        const char *const *tpl = bd->kind == 1 ? SHOPS : bd->kind == 2 ? HANGAR : bd->kind == 3 ? LETTERS : HOUSE;
        uint16_t roof = bd->kind == 1 ? C3(214, 90, 70) : bd->kind == 2 ? C3(60, 66, 140) : bd->kind == 3 ? C3(226, 124, 60) : ROOF[bd->col & 7];
        bool lit_win = bd->kind == 1 ? (VIL[1].state != 0 && SKY.night > 0.3f) : house_lit(b);
        for (int r = 0; r < bd->h; r++) for (int c = 0; c < bd->w; c++) {
            int wx = bd->x + c, wy = bd->y + r, vx = wx - cam_x, vy = wy - cam_y;
            // A roof that reaches above the top of the ground view is drawn on over the sky, so the buildings stand up into it.
            if (vx < 0 || vy < -skyh || vx >= view_cols || vy >= view_rows) continue;
            char ty = tpl[r][c];
            int g = vy < 0 ? 0 : glow[vy * view_cols + vx];
            Tile gt = ground_tile(wx, wy, 0);
            if (vy < 0) gt.bg = CB[(vr0 + vy) * cols + vx].bg;   // over the sky the half block sits on the sky colour
            uint16_t fg = 0, bg = 0; uint16_t cp = ' ';
            switch (ty) {
                case ' ': continue;
                case '^': cp = 0x2584; fg = shade(roof, g); bg = vy < 0 ? gt.bg : shade(gt.bg, g); break;
                case 'r': bg = shade(r == 1 ? scale(roof, 100) : roof, g); fg = shade(scale(roof, 80), g); cp = (c + r) & 1 ? 0x2592 : ' '; break;
                case '#': bg = shade(roof, g); fg = C3(0, 0, 0); cp = ' '; break;
                case 'S': case 'H': case 'O': case 'P': bg = shade(roof, g); fg = shade(C3(255, 252, 240), g); cp = (uint16_t)ty; break;
                case 'a': bg = shade(C3(236, 228, 210), g); fg = bg; cp = ' '; break;
                case 'A': bg = shade(roof, g); fg = bg; cp = ' '; break;
                case 'w': bg = shade(C3(232, 218, 184), g); fg = shade(C3(206, 190, 154), g); cp = (c * 3 + r) % 5 == 0 ? 0x2591 : ' '; break;
                case 'g': bg = lit_win ? lit_glow(C3(255, 214, 108)) : shade(C3(70, 96, 140), g); fg = bg; cp = ' ';
                    if (lit_win) { fg = lit_glow(C3(255, 240, 180)); cp = 0x253C; }
                    break;
                case 'k': bg = shade(C3(120, 78, 40), g); fg = shade(C3(238, 206, 90), g); cp = 0x2022; break;
                case 'z': { uint32_t h = hash32((uint32_t)(wx * 31 + wy), 77); bg = shade(C3(24, 26, 62), g); fg = shade(C3(236, 236, 200), g); cp = h % 3 == 0 ? '*' : h % 5 == 0 ? '.' : ' '; break; }
                case 'R': bg = shade(C3(24, 26, 62), g); fg = shade(C3(250, 250, 250), g); cp = 0x25B2; break;
                case 'm': bg = shade(C3(112, 120, 138), g); fg = shade(C3(88, 96, 114), g); cp = (c + r) & 1 ? 0x2591 : ' '; break;
                case 'p': bg = lit_win ? lit_glow(C3(150, 230, 255)) : shade(C3(40, 56, 96), g); fg = lit_win ? lit_glow(C3(235, 252, 255)) : shade(C3(120, 150, 200), g); cp = 'O'; break;
                case 'q': bg = shade(C3(238, 226, 190), g); fg = shade(C3(208, 190, 150), g); cp = (c + r) % 2 ? 0x2592 : ' '; break;
                case 't': bg = shade(TILEC[c % 7], g); fg = shade(C3(40, 30, 24), g); cp = (uint16_t)"LETTERS"[c % 7]; break;
                default: continue;
            }
            put(CB, cols, rows, vr0 + vy, vx, cp, fg, bg, 0);
        }
    }
}

// ---------- the world ----------
static void build_glow(void) {
    memset(glow, 0, (size_t)view_cols * (size_t)view_rows);
    if (SKY.night < 0.05f) return;
    for (int y = cam_y - 5; y < cam_y + view_rows + 5; y++) for (int x = cam_x - 9; x < cam_x + view_cols + 9; x++) {
        if (x < 0 || y < 0 || x >= MAP_W || y >= MAP_H) continue;
        int o = W.o[y][x];
        int rad = 0, strength = 0;
        if (o == O_LAMP) { rad = 4; strength = 170; }
        else if (W.g[y][x] == T_STONE && o == O_SIGN) { rad = 0; }
        if (!rad) continue;
        for (int yy = -rad; yy <= rad; yy++) for (int xx = -rad * 2; xx <= rad * 2; xx++) {
            int vx = x + xx - cam_x, vy = y + yy - cam_y;
            if (vx < 0 || vy < 0 || vx >= view_cols || vy >= view_rows) continue;
            float d = sqrtf((float)(xx * xx) * 0.25f + (float)(yy * yy));
            if (d > rad) continue;
            int g = (int)(strength * (1.0f - d / rad));
            uint8_t *p = &glow[vy * view_cols + vx];
            if (g > *p) *p = (uint8_t)g;
        }
    }
    // lit windows throw a little light on the ground in front of the house
    for (int b = 0; b < W.nbld; b++) {
        const Building *bd = &W.bld[b];
        bool on = bd->kind == 1 ? (VIL[1].state != 0) : house_lit(b);
        if (!on) continue;
        for (int yy = 0; yy < 3; yy++) for (int xx = -2; xx < bd->w + 2; xx++) {
            int vx = bd->x + xx - cam_x, vy = bd->y + bd->h + yy - cam_y;
            if (vx < 0 || vy < 0 || vx >= view_cols || vy >= view_rows) continue;
            int g = 90 - yy * 28;
            uint8_t *p = &glow[vy * view_cols + vx];
            if (g > *p) *p = (uint8_t)g;
        }
    }
}

static void draw_ground(int vr0, float t) {
    FOGC = RGB(196, 200, 208);
    int wetframe = (int)(t * 12.0f);
    int tr = 0, tg = 0, tb = 0, ta = 0;
    bool tint = isle_tint(&tr, &tg, &tb, &ta);   // an island washes its own colour over the land
    uint16_t tc = C3(tr, tg, tb);
    for (int vy = 0; vy < view_rows; vy++) for (int vx = 0; vx < view_cols; vx++) {
        int x = cam_x + vx, y = cam_y + vy;
        Tile k = ground_tile(x, y, t);
        object_tile(x, y, &k, t);
        int g = glow[vy * view_cols + vx];
        uint16_t fg = k.fg, bg = k.bg;
        if (k.cp == ' ') fg = bg;
        uint16_t outfg = shade(fg, g), outbg = shade(bg, g);
        if (tint && !is_water(W.g[y][x])) { outfg = mixc(outfg, tc, ta); outbg = mixc(outbg, tc, ta); }
        if (W.o[y][x] == O_LAMP) outfg = lit_glow(k.fg);
        // a glint where something is buried
        if (glint_here(x, y)) {
            bool on = ((int)(t * 3.0f) + x) & 1;
            k.cp = on ? '+' : 0x00D7; outfg = lit_glow(on ? C3(255, 246, 170) : C3(255, 220, 90));
        }
        // rain and snow
        uint16_t cp = k.cp;
        if (SKY.wetness > 0.05f && !is_water(W.g[y][x])) {
            uint32_t h = hash32((uint32_t)(x * 31 + y * 17), (uint32_t)wetframe + (uint32_t)(y > 0 ? 0 : 0));
            if (SKY.wx == WX_SNOW) { if ((h & 255) < (uint32_t)(SKY.wetness * 20)) { cp = (h >> 8) & 1 ? '*' : 0x00B7; outfg = shade(C3(250, 252, 255), 0); } }
            else if ((h & 255) < (uint32_t)(SKY.wetness * 15)) { cp = SKY.wind > 0.55f ? '/' : '|'; outfg = shade(C3(166, 188, 236), 0); }
        } else if (SKY.wetness > 0.05f && SKY.wx != WX_SNOW) {
            uint32_t h = hash32((uint32_t)(x * 31 + y * 17), (uint32_t)wetframe);
            if ((h & 255) < (uint32_t)(SKY.wetness * 12)) { cp = 0x2248; outfg = shade(C3(220, 232, 255), 0); }
        }
        put(CB, cols, rows, vr0 + vy, vx, cp, outfg, outbg, 0);
    }
}

static void draw_sprite(int vr0, float wx, float wy, uint16_t cp, uint16_t fg, uint8_t at, bool glowing) {
    int x = (int)floorf(wx + 0.5f) - cam_x, y = (int)floorf(wy + 0.5f) - cam_y;
    if (x < 0 || y < 0 || x >= view_cols || y >= view_rows) return;
    Cell *c = &CB[(vr0 + y) * cols + x];
    c->cp = cp; c->at = at;
    c->fg = glowing ? lit_glow(fg) : lit_sprite(fg);
}
// a person: a dark letter on a block of their own colour, so they stand out from the grass at any hour
static void draw_person(int vr0, float wx, float wy, uint16_t cp, uint16_t body) {
    int x = (int)floorf(wx + 0.5f) - cam_x, y = (int)floorf(wy + 0.5f) - cam_y;
    if (x < 0 || y < 0 || x >= view_cols || y >= view_rows) return;
    Cell *c = &CB[(vr0 + y) * cols + x];
    c->cp = cp; c->at = AT_BOLD;
    c->bg = lit_sprite(body);
    c->fg = scale(body, 22);
}

static void draw_critters(int vr0, float t) {
    for (int i = 0; i < NCRIT; i++) {
        const Crit *c = &CR[i];
        if (!c->alive) continue;
        const Species *s = &SP[c->kind];
        int x = (int)floorf(c->x + 0.5f) - cam_x, y = (int)floorf(c->y + 0.5f) - cam_y;
        if (x < 0 || y < 0 || x >= view_cols || y >= view_rows) continue;
        if (s->mv == M_SWIM) {
            // only a dark shape in the water, the size says how big
            int size = fish_size(c->kind);
            Cell *cell = &CB[(vr0 + y) * cols + x];
            uint16_t shadow = scale(cell->bg, 62);
            cell->fg = mixc(shadow, lit(C3(10, 26, 70)), 120);
            cell->cp = size == 1 ? 0x2219 : size == 2 ? 0x25CF : 0x2588;
            if (size == 3) { int bx = x + (c->face == 0 ? -1 : 1); if (bx >= 0 && bx < view_cols) { Cell *b2 = &CB[(vr0 + y) * cols + bx]; b2->cp = 0x2592; b2->fg = cell->fg; } }
            if (size >= 2 && c->state == 2) { cell->at = 0; }
            continue;
        }
        uint16_t cp = s->glyph;
        uint8_t at = 0;
        if (c->air) cp = ((int)(c->anim * 8) & 1) ? 'v' : '^';
        else if (cp == 0x0416 && ((int)(c->anim * 7) & 1)) cp = 0x0436;
        else if (cp == 0x2563 + 0) cp = s->glyph;
        if (c->flag == 1) at = AT_BOLD;
        if (c->state == 5) at = AT_BOLD;   // alert
        bool glowy = s->cat == C_BUG && s->glyph == 0x2022;
        draw_sprite(vr0, c->x, c->y, cp, s->col, at, glowy);
        if (c->state == 5) {   // it has noticed you
            int ax = x, ay = y - 1;
            if (ay >= 0) { Cell *a = &CB[(vr0 + ay) * cols + ax]; a->cp = '!'; a->fg = lit(C3(255, 230, 90)); a->at = AT_BOLD; }
        }
    }
    (void)t;
}

static void draw_villagers(int vr0) {
    if (isle_theme >= 0) return;
    for (int i = 0; i < vil_count(); i++) {
        const Vil *v = &VIL[i];
        if (!vil_visible(i)) continue;
        const VSpecies *sp = &VSP[v->species];
        draw_person(vr0, v->x, v->y, sp->glyph, sp->col);
        if (v->state == 2) {   // talking
            int x = (int)floorf(v->x + 0.5f) - cam_x, y = (int)floorf(v->y + 0.5f) - cam_y - 1;
            if (x >= 0 && y >= 0 && x < view_cols && y < view_rows) put(CB, cols, rows, vr0 + y, x, 0x2026, lit(C3(255, 240, 200)), CB[(vr0 + y) * cols + x].bg, AT_BOLD);
        }
        // the shopkeeper wears a little name tag so you can find the counter
    }
}

static void line_cells(int vr0, int x0, int y0, int x1, int y1, uint16_t cp, uint16_t fg) {
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx + dy;
    for (int guard = 0; guard < 80; guard++) {
        if (!(x0 == x1 && y0 == y1)) {
            int vx = x0 - cam_x, vy = y0 - cam_y;
            if (vx >= 0 && vy >= 0 && vx < view_cols && vy < view_rows) { Cell *c = &CB[(vr0 + vy) * cols + vx]; if (c->cp == ' ' || c->cp == '~' || c->cp == 0x2248 || c->cp == '"' || c->cp == ',') { c->cp = cp; c->fg = fg; } }
        }
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

static void draw_tool_effects(int vr0, float t) {
    int px = (int)floorf(SV.px + 0.5f), py = (int)floorf(SV.py + 0.5f);
    static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
    // the player
    draw_person(vr0, SV.px, SV.py, sneaking ? 0x263A : 0x263B, C3(255, 226, 110));
    if (SWG.kind == 1) {   // the net swings out and back
        float f = SWG.t / SWG.dur;
        int face = SWG.x, reach = face < 2 ? 4 : 2;
        float p = f < 0.5f ? f * 2 : 2 - f * 2;
        int k = 1 + (int)(p * (reach - 0.01f));
        for (int j = 1; j <= k; j++) {
            int x = px + DX[face] * j - cam_x, y = py + DY[face] * j - cam_y;
            if (x < 0 || y < 0 || x >= view_cols || y >= view_rows) continue;
            Cell *c = &CB[(vr0 + y) * cols + x];
            c->cp = j == k ? 0x25CB : (face < 2 ? 0x2500 : 0x2502);
            c->fg = lit(C3(250, 250, 240)); c->at = AT_BOLD;
        }
        if (f > 0.45f && f < 0.6f) {   // the sweep
            int x0, x1, y0, y1;
            net_rect(face, &x0, &y0, &x1, &y1);
            for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
                int vx = x - cam_x, vy = y - cam_y;
                if (vx < 0 || vy < 0 || vx >= view_cols || vy >= view_rows) continue;
                Cell *c = &CB[(vr0 + vy) * cols + vx];
                if (c->cp == ' ') { c->cp = 0x2591; c->fg = lit(C3(240, 240, 232)); }
            }
        }
    } else if (SWG.kind == 2 || SWG.kind == 3) {
        float f = SWG.t / SWG.dur;
        int x = SWG.x - cam_x, y = SWG.y - cam_y;
        if (x >= 0 && y >= 0 && x < view_cols && y < view_rows) {
            Cell *c = &CB[(vr0 + y) * cols + x];
            if (f < 0.5f) { c->cp = '/'; c->fg = lit(C3(200, 200, 210)); c->at = AT_BOLD; }
            else { c->cp = 0x2584; c->fg = lit(C3(110, 76, 46)); }
            for (int k = 0; k < 3 && SWG.kind == 2 && f > 0.35f; k++) {
                int dx = (k - 1) * 2, dy = -1 - (int)((f - 0.35f) * 5) % 2;
                int vx = x + dx, vy = y + dy;
                if (vx >= 0 && vy >= 0 && vx < view_cols && vy < view_rows) { Cell *p = &CB[(vr0 + vy) * cols + vx]; p->cp = 0x00B7; p->fg = lit(C3(150, 112, 72)); }
            }
        }
    }
    // the fishing line and bobber
    if (FS.st != FS_NONE) {
        int bx = FS.bx, by = FS.by;
        uint16_t lc = lit(C3(240, 240, 236));
        float bob = sinf(t * 5.0f) * 0.5f;
        (void)bob;
        if (FS.st == FS_CAST) {   // the bobber arcs out
            float f = 1.0f - FS.t / 0.45f;
            if (f > 1) f = 1;
            bx = px + (int)((FS.bx - px) * f); by = py + (int)((FS.by - py) * f);
        }
        line_cells(vr0, px, py, bx, by, 0x00B7, lc);
        int vx = bx - cam_x, vy = by - cam_y;
        if (vx >= 0 && vy >= 0 && vx < view_cols && vy < view_rows) {
            Cell *c = &CB[(vr0 + vy) * cols + vx];
            bool dip = (FS.st == FS_WAIT && FS.nibbles > 0 && ((int)(t * 6) & 1)) || FS.st == FS_BITE || FS.st == FS_FIGHT;
            c->cp = FS.st == FS_BITE ? '!' : dip ? 0x2219 : 0x25CB;
            c->fg = FS.st == FS_BITE ? lit(C3(255, 70, 60)) : lit(C3(255, 120, 110)); c->at = AT_BOLD;
            if (FS.st == FS_BITE) { int ay = vy - 1; if (ay >= 0) { Cell *a = &CB[(vr0 + ay) * cols + vx]; a->cp = '!'; a->fg = lit(C3(255, 240, 80)); a->at = AT_BOLD; } }
            // ripples
            if (FS.st >= FS_WAIT && ((int)(t * 2) & 1)) {
                static const int RX[4] = {-1, 1, 0, 0}, RY[4] = {0, 0, -1, 1};
                for (int d = 0; d < 4; d++) { int rx = vx + RX[d], ry = vy + RY[d]; if (rx >= 0 && ry >= 0 && rx < view_cols && ry < view_rows) { Cell *r = &CB[(vr0 + ry) * cols + rx]; if (r->cp == ' ' || r->cp == '~' || r->cp == 0x2248) { r->cp = d < 2 ? '(' : '-'; if (d == 1) r->cp = ')'; r->fg = lit(C3(210, 230, 255)); } } }
            }
        }
    }
}

// ---------- the top of the screen ----------
static void draw_hud(int skyh) {
    char l[96], r[64];
    int h = (int)SKY.hour, m = (int)((SKY.hour - h) * 60);
    if (isle_theme >= 0) snprintf(l, sizeof l, " %s  %02d:%02d  %s", isle_name, h, m, WX_NAME[SKY.wx]);
    else snprintf(l, sizeof l, " %s %d  %02d:%02d  %s", SEASON_NAME[SKY.season], SKY.dom + 1, h, m, WX_NAME[SKY.wx]);
    char tag[8] = ""; if (SV.magic && SV.stretch) snprintf(tag, sizeof tag, " x%d", 1 << SV.stretch);
    snprintf(r, sizeof r, "%d acorns  Bag %d/%d%s ", SV.money, bag_total(), bag_cap(), tag);
    int rl = (int)strlen(r);
    for (int c = 0; c < cols; c++) {
        Cell *p = &CB[c];
        uint16_t mid = mixc(p->fg, p->bg, 128);
        p->bg = scale(mid, 45); p->cp = ' '; p->fg = C3(255, 255, 255);
    }
    puts_at(CB, cols, rows, 0, 0, l, C3(250, 250, 240), CB[0].bg, AT_BOLD);
    puts_at(CB, cols, rows, 0, cols - rl, r, C3(255, 236, 150), CB[0].bg, AT_BOLD);
    // the shape of the moon in the corner of the second row would be nice but the sky already has it
    (void)skyh;
}

static const char *TOOLNAME[3] = {"Net", "Rod", "Shovel"};
static void draw_bottom(void) {
    int r = rows - 1;
    uint16_t bg = C3(18, 20, 30), fg = C3(224, 224, 230);
    for (int c = 0; c < cols; c++) put(CB, cols, rows, r, c, ' ', fg, bg, 0);
    if (MSG_T > 0 && tool_flash <= 0) {   // a tool change shows the tools even while a message is up
        puts_at(CB, cols, rows, r, 1, MSG, C3(255, 240, 170), bg, AT_BOLD);
        return;
    }
    int x = 1;
    for (int i = 0; i < 3; i++) {
        if (i == TOOL_SHOVEL && !SV.has_shovel) continue;
        bool sel = SV.tool == i;
        char b[24]; snprintf(b, sizeof b, "%d %s", i + 1, TOOLNAME[i]);
        x += puts_at(CB, cols, rows, r, x, b, sel ? C3(20, 20, 30) : C3(150, 160, 180), sel ? C3(255, 232, 120) : bg, sel ? AT_BOLD : 0) + 1;
    }
    if (cols >= 46) puts_at(CB, cols, rows, r, cols - 24, "Space use   m menu", C3(130, 140, 160), bg, 0);
}

// ---------- boxes ----------
static void fill(int r0, int c0, int h, int w, uint16_t bg) { for (int r = r0; r < r0 + h; r++) for (int c = c0; c < c0 + w; c++) put(CB, cols, rows, r, c, ' ', 0, bg, 0); }
static void frame(int r0, int c0, int h, int w, uint16_t fg, uint16_t bg) {
    for (int c = c0 + 1; c < c0 + w - 1; c++) { put(CB, cols, rows, r0, c, 0x2500, fg, bg, 0); put(CB, cols, rows, r0 + h - 1, c, 0x2500, fg, bg, 0); }
    for (int r = r0 + 1; r < r0 + h - 1; r++) { put(CB, cols, rows, r, c0, 0x2502, fg, bg, 0); put(CB, cols, rows, r, c0 + w - 1, 0x2502, fg, bg, 0); }
    put(CB, cols, rows, r0, c0, 0x250C, fg, bg, 0); put(CB, cols, rows, r0, c0 + w - 1, 0x2510, fg, bg, 0);
    put(CB, cols, rows, r0 + h - 1, c0, 0x2514, fg, bg, 0); put(CB, cols, rows, r0 + h - 1, c0 + w - 1, 0x2518, fg, bg, 0);
}
#define PANEL C3(22, 24, 38)
#define EDGE C3(150, 160, 200)

static void draw_dialog(void) {
    int w = cols - 4, most = 1;
    for (int pg = 0; pg < DLG.n; pg++) { char tl[8][96]; int k = wrap_text(DLG.text[pg], w - 4, tl, 8); if (k > most) most = k; }
    int h = most + 3;
    int r0 = rows - 1 - h - 0, c0 = 2;
    fill(r0, c0, h, w, PANEL);
    frame(r0, c0, h, w, EDGE, PANEL);
    char tag[40]; snprintf(tag, sizeof tag, " %s ", DLG.who);
    puts_at(CB, cols, rows, r0, c0 + 2, tag, DLG.col, PANEL, AT_BOLD);
    // the text so far
    char shown[240];
    int n = (int)DLG.reveal; if (n > (int)strlen(DLG.text[DLG.i])) n = (int)strlen(DLG.text[DLG.i]);
    memcpy(shown, DLG.text[DLG.i], (size_t)n); shown[n] = 0;
    char lines[8][96];
    int nl = wrap_text(DLG.text[DLG.i], w - 4, lines, 8);   // wrap the whole text so words do not jump while it is typed
    int printed = 0;
    for (int i = 0; i < nl && i < h - 2; i++) {
        int len = (int)strlen(lines[i]);
        int show = len;
        if (printed + len > n) show = n - printed;
        if (show < 0) show = 0;
        char tmp[96]; memcpy(tmp, lines[i], (size_t)show); tmp[show] = 0;
        puts_at(CB, cols, rows, r0 + 1 + i, c0 + 2, tmp, C3(236, 236, 244), PANEL, 0);
        printed += len + 1;
    }
    if (DLG.reveal >= strlen(DLG.text[DLG.i]) && ((int)(tsim * 2) & 1)) put(CB, cols, rows, r0 + h - 2, c0 + w - 3, 0x25BC, C3(255, 232, 120), PANEL, 0);
    if (DLG.n > 1) { char pg[40]; snprintf(pg, sizeof pg, " %d/%d ", DLG.i + 1, DLG.n); puts_at(CB, cols, rows, r0 + h - 1, c0 + w - 9, pg, C3(130, 140, 170), PANEL, 0); }
}

static void draw_popup(void) {
    int kw = 1, lw = 0;
    for (int i = 0; i < POP.n; i++) { int l = (int)strlen(POP.it[i].label); if (l > lw) lw = l; }
    int w = 2 + kw + 2 + lw + 2, tw = (int)strlen(POP.title) + 6;
    if (tw > w) w = tw;
    int h = POP.n + 2;
    int r0 = (rows - h) / 2, c0 = (cols - w) / 2;
    fill(r0, c0, h, w, PANEL);
    frame(r0, c0, h, w, EDGE, PANEL);
    char t[40]; snprintf(t, sizeof t, " %s ", POP.title);
    puts_at(CB, cols, rows, r0, c0 + 2, t, C3(255, 232, 120), PANEL, AT_BOLD);
    for (int i = 0; i < POP.n; i++) {
        bool sel = i == POP.sel;
        uint16_t bg = sel ? C3(70, 80, 130) : PANEL;
        for (int c = 1; c < w - 1; c++) put(CB, cols, rows, r0 + 1 + i, c0 + c, ' ', 0, bg, 0);
        puts_at(CB, cols, rows, r0 + 1 + i, c0 + 2, POP.it[i].key, C3(255, 232, 120), bg, AT_BOLD);
        puts_at(CB, cols, rows, r0 + 1 + i, c0 + 5, POP.it[i].label, C3(236, 236, 244), bg, 0);
    }
}

static void draw_fight(int vr0) {
    (void)vr0;
    if (FS.st != FS_FIGHT) return;
    int r = rows - 3, w = cols > 52 ? 40 : cols - 12, c0 = (cols - w - 8) / 2;
    uint16_t bg = PANEL;
    fill(r - 1, c0 - 2, 4, w + 14, bg);
    frame(r - 1, c0 - 2, 4, w + 14, FS.phase == 2 ? C3(255, 120, 90) : FS.phase == 1 ? C3(255, 220, 90) : EDGE, bg);
    int tn = (int)(FS.tension * w / 100.0f), pr = (int)(FS.progress * w / 100.0f);
    puts_at(CB, cols, rows, r, c0 - 1, "Line", C3(220, 220, 230), bg, 0);
    puts_at(CB, cols, rows, r + 1, c0 - 1, "Fish", C3(220, 220, 230), bg, 0);
    uint16_t tc = FS.tension > 80 ? C3(255, 70, 60) : FS.tension > 55 ? C3(255, 200, 70) : C3(90, 210, 110);
    for (int i = 0; i < w; i++) {
        put(CB, cols, rows, r, c0 + 5 + i, i < tn ? 0x2588 : 0x2591, i < tn ? tc : C3(60, 66, 90), bg, 0);
        put(CB, cols, rows, r + 1, c0 + 5 + i, i < pr ? 0x2588 : 0x2591, i < pr ? C3(90, 170, 250) : C3(60, 66, 90), bg, 0);
    }
    if (FS.phase == 1) puts_at(CB, cols, rows, r - 1, c0 + w / 2, " let go! ", C3(255, 230, 90), bg, AT_BOLD);
    else if (FS.phase == 2) puts_at(CB, cols, rows, r - 1, c0 + w / 2, " pulling! ", C3(255, 120, 90), bg, AT_BOLD);
    else puts_at(CB, cols, rows, r - 1, c0 + w / 2 - 3, " hold Space to reel ", C3(150, 200, 255), bg, 0);
}

// ---------- the bag ----------
static const char *CATNAME[7] = {"Bugs", "Reptiles", "Amphibians", "Mammals", "Birds", "Water Life", "Elements"};
static uint16_t item_col(int item) {
    if (item < NSP) return SP[item].col;
    return ELCOL[el_cat(item - NSP_MAX + 1)];
}
static void panel_screen(const char *title, const char *right) {
    for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) put(CB, cols, rows, r, c, ' ', 0, PANEL, 0);
    for (int c = 0; c < cols; c++) put(CB, cols, rows, 0, c, ' ', 0, C3(48, 52, 86), 0);
    puts_at(CB, cols, rows, 0, 1, title, C3(255, 232, 120), C3(48, 52, 86), AT_BOLD);
    if (right) puts_at(CB, cols, rows, 0, cols - (int)strlen(right) - 1, right, C3(220, 224, 240), C3(48, 52, 86), 0);
}
static void foot(const char *s) {
    for (int c = 0; c < cols; c++) put(CB, cols, rows, rows - 1, c, ' ', 0, C3(18, 20, 30), 0);
    puts_at(CB, cols, rows, rows - 1, 1, s, C3(130, 140, 160), C3(18, 20, 30), 0);
}
static void scrollbar(int r0, int vis, int top, int n) {
    if (n <= vis) return;
    int th = vis * vis / n; if (th < 1) th = 1;
    int tp = top * (vis - th) / (n - vis);
    for (int i = 0; i < vis; i++) put(CB, cols, rows, r0 + i, cols - 1, i >= tp && i < tp + th ? 0x2588 : 0x2591, C3(120, 130, 170), PANEL, 0);
}
static void draw_detail(int r0, int c0, int w, int item) {
    char nb[64], lines[8][96];
    if (item < 0) return;
    const char *nm = item_name(item, nb, sizeof nb);
    puts_at(CB, cols, rows, r0, c0, nm, item_col(item), PANEL, AT_BOLD);
    char info[64];
    snprintf(info, sizeof info, "%s, worth %d", item < NSP ? CATNAME[SP[item].cat] : "Element", item_price(item));
    puts_at(CB, cols, rows, r0 + 1, c0, info, C3(170, 180, 200), PANEL, 0);
    int n = wrap_text(item_fact(item), w, lines, 8);
    for (int i = 0; i < n && r0 + 3 + i < rows - 1; i++) puts_at(CB, cols, rows, r0 + 3 + i, c0, lines[i], C3(230, 230, 240), PANEL, 0);
}
static void draw_bag(void) {
    char right[48]; snprintf(right, sizeof right, SV.magic && SV.stretch ? "%d of %d (Magic x%d)" : "%d of %d", bag_total(), bag_cap(), 1 << SV.stretch);
    panel_screen("Bag", right);
    int n = bag_count();
    int listw = cols >= 60 ? 30 : cols - 2, vis = rows - 3;
    if (n == 0) puts_at(CB, cols, rows, 2, 2, "Empty. Catch something with the net or the rod, or dig.", C3(180, 190, 210), PANEL, 0);
    int top = bag_sel - vis / 2; if (top > n - vis) top = n - vis; if (top < 0) top = 0;
    for (int i = 0; i < vis && top + i < n; i++) {
        int it = bag_item(top + i);
        bool sel = top + i == bag_sel;
        uint16_t bg = sel ? C3(70, 80, 130) : PANEL;
        for (int c = 1; c < listw; c++) put(CB, cols, rows, 1 + i, c, ' ', 0, bg, 0);
        char nb[64]; const char *nm = item_name(it, nb, sizeof nb);
        char buf[48]; snprintf(buf, sizeof buf, "%.22s", nm);
        puts_at(CB, cols, rows, 1 + i, 2, buf, item_col(it), bg, sel ? AT_BOLD : 0);
        snprintf(buf, sizeof buf, "x%d", SV.bag[it]);
        puts_at(CB, cols, rows, 1 + i, listw - 1 - (int)strlen(buf), buf, C3(230, 230, 240), bg, 0);
    }
    if (n > vis) scrollbar(1, vis, top, n);
    if (cols >= 60 && n) draw_detail(2, listw + 2, cols - listw - 4, bag_item(bag_sel));
    foot(SV.magic ? "x stretch the Magic Bag   Esc close" : "Esc close");
}

static void draw_shop(void) {
    char right[48]; snprintf(right, sizeof right, "%d acorns   Bag %d/%d", SV.money, bag_total(), bag_cap());
    panel_screen("Shop", right);
    int n = shop_count();
    int listw = cols >= 60 ? 36 : cols - 2, vis = rows - 3;
    if (n == 0) puts_at(CB, cols, rows, 2, 2, "You have nothing to sell.", C3(180, 190, 210), PANEL, 0);
    int top = shop_sel - vis / 2; if (top > n - vis) top = n - vis; if (top < 0) top = 0;
    long every = 0;
    for (int i = 0; i < NITEMS; i++) every += (long)SV.bag[i] * item_price(i);
    for (int i = 0; i < vis && top + i < n; i++) {
        int it = shop_item(top + i);
        bool sel = top + i == shop_sel;
        uint16_t bg = sel ? C3(70, 80, 130) : PANEL;
        for (int c = 1; c < listw; c++) put(CB, cols, rows, 1 + i, c, ' ', 0, bg, 0);
        char nb[64]; const char *nm = item_name(it, nb, sizeof nb);
        char buf[48]; snprintf(buf, sizeof buf, "%.20s x%d", nm, SV.bag[it]);
        puts_at(CB, cols, rows, 1 + i, 2, buf, item_col(it), bg, sel ? AT_BOLD : 0);
        snprintf(buf, sizeof buf, "%d", item_price(it));
        puts_at(CB, cols, rows, 1 + i, listw - 1 - (int)strlen(buf), buf, C3(255, 236, 150), bg, 0);
    }
    if (cols >= 60) {
        char b[64];
        snprintf(b, sizeof b, "All of it: %ld", every);
        puts_at(CB, cols, rows, 2, listw + 2, b, C3(255, 236, 150), PANEL, AT_BOLD);
        if (bag_upgrade_cost() > 0) { snprintf(b, sizeof b, "Bigger bag: %d", bag_upgrade_cost()); puts_at(CB, cols, rows, 4, listw + 2, b, C3(200, 210, 230), PANEL, 0); }
        if (bag_magic_cost() > 0) { snprintf(b, sizeof b, "Magic Bag, w: %d", bag_magic_cost()); puts_at(CB, cols, rows, 5, listw + 2, b, C3(200, 210, 230), PANEL, 0); }
        if (n) draw_detail(7, listw + 2, cols - listw - 4, shop_item(shop_sel));
    }
    foot("Enter sell one   m menu   Esc leave");
    if (POP.open) draw_popup();
}

// ---------- the field guide ----------
static void draw_guide(void) {
    int seen = 0, tot = NSP;
    for (int i = 0; i < NSP; i++) if (SV.seen[i]) seen++;
    char right[40]; snprintf(right, sizeof right, "%d of %d found", seen, tot);
    panel_screen("Field Guide", right);
    int x = 1;
    for (int t = 0; t < 6; t++) {
        int k = 0, nseen = 0;
        for (int i = 0; i < NSP; i++) if (SP[i].cat == t) { k++; if (SV.seen[i]) nseen++; }
        char b[40]; snprintf(b, sizeof b, " %s %d/%d ", CATNAME[t], nseen, k);
        if (cols < 70) snprintf(b, sizeof b, " %.3s %d ", CATNAME[t], nseen);
        bool sel = t == guide_tab;
        x += puts_at(CB, cols, rows, 1, x, b, sel ? C3(20, 20, 30) : C3(170, 180, 210), sel ? C3(255, 232, 120) : PANEL, sel ? AT_BOLD : 0) + 1;
    }
    int n = guide_total(guide_tab), vis = rows - 4, listw = cols >= 60 ? 28 : cols - 2;
    int top = guide_sel - vis / 2; if (top > n - vis) top = n - vis; if (top < 0) top = 0;
    for (int i = 0; i < vis && top + i < n; i++) {
        int sp = guide_species(guide_tab, top + i);
        bool sel = top + i == guide_sel;
        uint16_t bg = sel ? C3(70, 80, 130) : PANEL;
        for (int c = 1; c < listw; c++) put(CB, cols, rows, 2 + i, c, ' ', 0, bg, 0);
        char b[48];
        snprintf(b, sizeof b, "%2d %s", top + i + 1, SV.seen[sp] ? SP[sp].name : "???");
        puts_at(CB, cols, rows, 2 + i, 2, b, SV.seen[sp] ? SP[sp].col : C3(120, 126, 150), bg, sel ? AT_BOLD : 0);
        if (SV.seen[sp]) put(CB, cols, rows, 2 + i, listw - 2, SP[sp].glyph, SP[sp].col, bg, 0);
    }
    if (cols >= 60 && n) {
        int sp = guide_species(guide_tab, guide_sel);
        int c0 = listw + 2, w = cols - c0 - 2;
        char lines[10][96];
        if (SV.seen[sp]) {
            const Species *s = &SP[sp];
            puts_at(CB, cols, rows, 2, c0, s->name, s->col, PANEL, AT_BOLD);
            char b[160]; snprintf(b, sizeof b, "Worth %d. You have %d.", s->price, SV.bag[sp]);
            puts_at(CB, cols, rows, 3, c0, b, C3(255, 236, 150), PANEL, 0);
            int k = wrap_text(s->fact, w, lines, 4);
            for (int i = 0; i < k; i++) puts_at(CB, cols, rows, 5 + i, c0, lines[i], C3(230, 230, 240), PANEL, 0);
            // where to look
            char hab[96] = "", when[64] = "", seas[64] = "";
            static const char *const HN[] = {"grass", "flowers", "trees", "shores", "rocks", "sand", "forest", "anywhere", "lights", "rivers", "ponds", "the sea", "paths"};
            int hn = 0;
            for (int bit = 0; bit < 13; bit++) if (s->hab & (1 << bit)) { if (hn++) strncat(hab, ", ", sizeof hab - strlen(hab) - 1); strncat(hab, HN[bit], sizeof hab - strlen(hab) - 1); }
            static const char *const WN[] = {"dawn", "day", "dusk", "night"};
            int wn = 0;
            if (s->when == DP_ALL) strcpy(when, "any time"); else for (int bit = 0; bit < 4; bit++) if (s->when & (1 << bit)) { if (wn++) strncat(when, ", ", sizeof when - strlen(when) - 1); strncat(when, WN[bit], sizeof when - strlen(when) - 1); }
            if (s->seas == S_ALL) strcpy(seas, "all year"); else { int sn = 0; for (int bit = 0; bit < 4; bit++) if (s->seas & (1 << bit)) { if (sn++) strncat(seas, ", ", sizeof seas - strlen(seas) - 1); strncat(seas, SEASON_NAME[bit], sizeof seas - strlen(seas) - 1); } }
            int r = 5 + k + 1;
            snprintf(b, sizeof b, "Found near: %s", hab); k = wrap_text(b, w, lines, 3); for (int i = 0; i < k; i++) puts_at(CB, cols, rows, r++, c0, lines[i], C3(160, 200, 170), PANEL, 0);
            snprintf(b, sizeof b, "Active: %s", when); puts_at(CB, cols, rows, r++, c0, b, C3(160, 200, 170), PANEL, 0);
            snprintf(b, sizeof b, "Season: %s", seas); k = wrap_text(b, w, lines, 3); for (int i = 0; i < k; i++) puts_at(CB, cols, rows, r++, c0, lines[i], C3(160, 200, 170), PANEL, 0);
        } else {
            puts_at(CB, cols, rows, 2, c0, "Not found yet", C3(150, 156, 180), PANEL, AT_BOLD);
            const Species *s = &SP[sp];
            static const char *const WN[] = {"around dawn", "in the daytime", "around dusk", "at night"};
            char b[96] = "Hint: look "; int wn = 0;
            if (s->when == DP_ALL) strcat(b, "at any time"); else for (int bit = 0; bit < 4; bit++) if (s->when & (1 << bit)) { if (wn++) strcat(b, " or "); strcat(b, WN[bit]); }
            int k = wrap_text(b, w, lines, 3);
            for (int i = 0; i < k; i++) puts_at(CB, cols, rows, 4 + i, c0, lines[i], C3(190, 196, 220), PANEL, 0);
            snprintf(b, sizeof b, "Season: %s", s->seas == S_ALL ? "all year" : "not every season");
            puts_at(CB, cols, rows, 4 + k, c0, b, C3(190, 196, 220), PANEL, 0);
        }
    }
    foot("Left Right category   Up Down pick   Esc close");
}

// ---------- how to play ----------
static void draw_help(void) {
    panel_screen("How to Play", NULL);
    static const char *const L[][2] = {
        {"Arrows", "walk, and turn to face something"}, {"Space", "use the tool, talk, read a sign"}, {"Ctrl", "next tool, or press 1 Net, 2 Rod, 3 Shovel"},
        {"Shift Caps", "tiptoe, animals notice you later. Caps Lock keeps it on"}, {"Tab b g e", "bag (Tab or b), field guide (g), periodic table (e)"}, {"Esc", "shows the top and bottom until you move, Esc again or m opens the menu"},
        {"Net", "sneak up, then swing. Wait still and crows come close"}, {"Rod", "face water and cast, press Space at the !"},
        {"", "then hold Space to reel, let go when it pulls"}, {"Shovel", "dig where the ground glints for an element"},
        {"Shop", "sell when the bag is full, and buy a bigger bag or the Magic Bag"},
        {"x", "stretch the Magic Bag to double or four times"}, {"Boat", "face the boat on the beach and press Space to sail to a magic island"},
        {"Saved", "every 15 seconds and when you leave, islands are never saved"},
    };
    int r = 2;
    for (unsigned i = 0; i < sizeof L / sizeof L[0] && r < rows - 2; i++, r++) {
        if (!L[i][0][0] && !L[i][1][0]) continue;
        puts_at(CB, cols, rows, r, 2, L[i][0], C3(255, 232, 120), PANEL, AT_BOLD);
        char lines[2][96]; int k = wrap_text(L[i][1], cols - 16, lines, 2);
        puts_at(CB, cols, rows, r, 13, lines[0], C3(230, 230, 240), PANEL, 0);
        if (k > 1 && r + 1 < rows - 1) { puts_at(CB, cols, rows, r + 1, 13, lines[1], C3(230, 230, 240), PANEL, 0); r++; }
    }
    foot("Esc close");
}

// ---------- the periodic table ----------
static void draw_elem(void) {
    int found = 0;
    for (int z = 1; z <= 118; z++) if (SV.seen[el_item(z)]) found++;
    char right[40]; snprintf(right, sizeof right, "%d of 118 found", found);
    panel_screen("Periodic Table", right);
    int cw = cols >= 60 ? 3 : 2, c0 = (cols - 18 * cw) / 2; if (c0 < 0) c0 = 0;
    int r0 = 2;
    for (int z = 1; z <= 118; z++) {
        int r, c; el_pos(z, &r, &c);
        int rr = r0 + (r >= 9 ? r - 1 : r - 1);
        if (r >= 9) rr = r0 + 8 + (r - 9);
        bool have = SV.seen[el_item(z)], sel = z == elem_z;
        uint16_t col = ELCOL[el_cat(z)];
        uint16_t bg = sel ? C3(255, 232, 120) : PANEL;
        uint16_t fg = sel ? C3(20, 20, 30) : have ? col : scale(col, 30);
        char s[4]; snprintf(s, sizeof s, "%s", EL[z - 1].sym);
        int x = c0 + (c - 1) * cw;
        puts_at(CB, cols, rows, rr, x, s, fg, bg, have ? AT_BOLD : 0);
        if (sel) for (int k = (int)strlen(s); k < cw - 1; k++) put(CB, cols, rows, rr, x + k, ' ', fg, bg, 0);
    }
    // the selected one
    int er = r0 + 11;
    if (er < rows - 1) {
        int z = elem_z;
        bool have = SV.seen[el_item(z)];
        char b[96];
        if (have) {
            snprintf(b, sizeof b, "%d  %s (%s)  %s", z, EL[z - 1].name, EL[z - 1].sym, ELCAT[el_cat(z)]);
            puts_at(CB, cols, rows, er, 2, b, ELCOL[el_cat(z)], PANEL, AT_BOLD);
            char lines[4][96];
            int k = wrap_text(EL[z - 1].fact, cols - 4, lines, 3);
            for (int i = 0; i < k && er + 1 + i < rows - 1; i++) puts_at(CB, cols, rows, er + 1 + i, 2, lines[i], C3(230, 230, 240), PANEL, 0);
        } else {
            snprintf(b, sizeof b, "%d  Not dug up yet. It is a %s.", z, ELCAT[el_cat(z)]);
            puts_at(CB, cols, rows, er, 2, b, C3(170, 176, 200), PANEL, 0);
        }
    }
    foot("Arrows move   Esc close");
}

// ---------- the town screen ----------
static void draw_play(float t) {
    int skyh = sky_rows(rows);
    sky_draw(CB, cols, rows, 0, skyh, t);
    // The top and bottom are normally away. They show for a message (bottom only), for a moment after a tool change, and while Esc holds them.
    bool shown = hud_pin || tool_flash > 0;
    if (shown) draw_hud(skyh);
    build_glow();
    draw_ground(skyh, t);
    draw_buildings(skyh, skyh);
    draw_critters(skyh, t);
    draw_villagers(skyh);
    draw_tool_effects(skyh, t);
    if (shown || MSG_T > 0) draw_bottom();
}

// ---------- sailing ----------
static void draw_sail(void) {
    float t = tsim;
    for (int r = 0; r < rows; r++) for (int c = 0; c < cols; c++) {
        float ph = sinf(t * 2.0f + c * 0.45f + r * 1.1f);
        uint16_t bg = r < rows / 2 ? C3(40, 98, 170) : C3(24, 66, 132);
        put(CB, cols, rows, r, c, ph > 0.55f ? 0x2248 : ph > 0.0f ? '~' : ' ', mixc(bg, C3(150, 200, 240), 110), bg, 0);
    }
    static const char *const BOAT[] = {"   |\\", "   | \\", "   |__\\", "\\_______/"};
    int bob = sinf(t * 3.0f) > 0.3f ? 1 : 0;
    int r0 = rows / 2 - 2 + bob, c0 = cols / 2 - 4;
    for (int i = 0; i < 4; i++) puts_at(CB, cols, rows, r0 + i, c0, BOAT[i], i == 3 ? C3(150, 96, 56) : C3(255, 246, 220), CB[(r0 + i) * cols + c0].bg, AT_BOLD);
    char s[64];
    if (sail_home) snprintf(s, sizeof s, "Sailing home...");
    else snprintf(s, sizeof s, "Sailing to %s...", isle_name);
    puts_at(CB, cols, rows, rows / 2 + 4 < rows ? rows / 2 + 4 : rows - 1, (cols - (int)strlen(s)) / 2, s, C3(255, 240, 190), C3(24, 66, 132), AT_BOLD);
}

// ---------- the title ----------
typedef struct { char ch; int w; const char *r[3]; } BigGlyph;
static const BigGlyph BIG[] = {
    {'M', 5, {"█▄ ▄█", "█ ▀ █", "█   █"}}, {'A', 4, {"▄▀▀▄", "█▀▀█", "█  █"}}, {'L', 4, {"█   ", "█   ", "█▄▄▄"}}, {'O', 4, {"▄▀▀▄", "█  █", " ▀▀ "}},
    {'S', 4, {" ▄▀▀", " ▀▀▄", "▄▄▄▀"}}, {'H', 4, {"█  █", "█▀▀█", "█  █"}}, {'I', 3, {"▀█▀", " █ ", "▄█▄"}}, {'N', 4, {"█▄ █", "█ ▀█", "█  █"}}, {'G', 4, {" ▄▀▀", "█ ▀█", " ▀▄▀"}},
};
static const BigGlyph *big_find(char ch) { for (unsigned i = 0; i < sizeof BIG / sizeof BIG[0]; i++) if (BIG[i].ch == ch) return &BIG[i]; return NULL; }
static int big_width(const char *s) { int w = 0; for (; *s; s++) { const BigGlyph *g = big_find(*s); w += (g ? g->w : 3) + 1; } return w - 1; }
static void big_text(int r0, int c0, const char *s, uint16_t fg, uint16_t shadow) {
    int x = c0;
    for (; *s; s++) {
        const BigGlyph *g = big_find(*s);
        if (!g) { x += 4; continue; }
        for (int r = 0; r < 3; r++) {
            const char *q = g->r[r];
            int cx = x;
            while (*q) {
                int cp = utf8_next(&q);
                if (cp != ' ') {
                    (void)shadow;
                    put(CB, cols, rows, r0 + r, cx, (uint16_t)cp, mixc(fg, C3(255, 120, 150), r * 70), CB[(r0 + r) * cols + cx].bg, AT_BOLD);
                }
                cx++;
            }
        }
        x += g->w + 1;
    }
}
void view_title(Cell *c, float t) {
    CB = c; cols = plat_cols; rows = plat_rows;
    int skyr = rows * 3 / 5;
    sky_draw(CB, cols, rows, 0, skyr, t);
    // the ground at the bottom: dark hills
    for (int r = skyr; r < rows; r++) for (int cc = 0; cc < cols; cc++) {
        float h = 1.0f - (float)(r - skyr) / (rows - skyr);
        uint16_t g = lit(RGB((int)(30 + 20 * h), (int)(70 + 30 * h), (int)(34 + 14 * h)));
        put(CB, cols, rows, r, cc, ' ', g, g, 0);
    }
    for (int cc = 0; cc < cols; cc++) { int hh = W.sky[(cc * 2 + 11) % 160] / 3; if (hh > 0) put(CB, cols, rows, skyr - 1, cc, 0x2584, lit(C3(40, 90, 46)), CB[(skyr - 1) * cols + cc].bg, 0); }
    uint16_t panel = RGB(14, 16, 26);
    int lr = rows >= 24 ? 2 : 1;
    // the name
    const char *a = "MAMMAL", *b = "MOSHING";
    int wa = big_width(a), wb = big_width(b);
    uint16_t lc = C3(255, 236, 160), ls = C3(80, 40, 60);
    big_text(lr, (cols - wa) / 2, a, lc, ls);
    big_text(lr + 4, (cols - wb) / 2, b, C3(255, 170, 120), ls);
    const SlotInfo *sl = title_slots();
    int r0 = skyr + 1;
    if (r0 + 6 > rows - 1) r0 = rows - 7;
    int w = cols >= 60 ? 52 : cols - 4, c0 = (cols - w) / 2;
    fill(r0 - 1, c0 - 1, NSLOTS_SAVE + 2, w + 2, panel);
    frame(r0 - 1, c0 - 1, NSLOTS_SAVE + 2, w + 2, EDGE, panel);
    for (int i = 0; i < NSLOTS_SAVE; i++) {
        bool sel = i == title_sel;
        uint16_t bg = sel ? C3(70, 80, 130) : panel;
        for (int c2 = 0; c2 < w; c2++) put(CB, cols, rows, r0 + i, c0 + c2, ' ', 0, bg, 0);
        char s[96];
        if (sl[i].used) snprintf(s, sizeof s, "%d  %-12.12s %s %d   %d acorns  %d found", i + 1, sl[i].town, SEASON_NAME[sl[i].season & 3], sl[i].day % (YEAR_DAYS) % SEASON_DAYS + 1, sl[i].money, sl[i].seen);
        else snprintf(s, sizeof s, "%d  New town", i + 1);
        puts_at(CB, cols, rows, r0 + i, c0 + 1, s, sl[i].used ? C3(240, 240, 248) : C3(160, 220, 170), bg, sel ? AT_BOLD : 0);
    }
    if (state == ST_CONFIRM) {
        int bw = 38, bh = 5, br = (rows - bh) / 2, bc = (cols - bw) / 2;
        fill(br, bc, bh, bw, PANEL); frame(br, bc, bh, bw, C3(255, 120, 90), PANEL);
        char s[64]; snprintf(s, sizeof s, "Delete %s for good?", sl[confirm_slot].town);
        puts_at(CB, cols, rows, br + 1, bc + 2, s, C3(255, 230, 200), PANEL, AT_BOLD);
        puts_at(CB, cols, rows, br + 3, bc + 2, "y yes   n no", C3(200, 206, 230), PANEL, 0);
    }
    for (int cc = 0; cc < cols; cc++) put(CB, cols, rows, rows - 1, cc, ' ', 0, C3(10, 12, 20), 0);
    if (MSG_T > 0) puts_at(CB, cols, rows, rows - 1, 1, MSG, C3(255, 240, 170), C3(10, 12, 20), AT_BOLD);
    else if (plat_save_dir()) puts_at(CB, cols, rows, rows - 1, 1, "Enter play   d delete   Esc Mode 1", C3(150, 158, 180), C3(10, 12, 20), 0);
    else puts_at(CB, cols, rows, rows - 1, 1, "No SD card. A new town can be played but not saved.", C3(255, 190, 120), C3(10, 12, 20), 0);
}

void mm_render(Cell *out) {
    CB = out; cols = plat_cols; rows = plat_rows;
    if (state == ST_TITLE || state == ST_CONFIRM) { view_title(out, tsim); return; }
    if (state == ST_SAIL) { draw_sail(); return; }
    draw_play(tsim);
    switch (state) {
        case ST_DIALOG: draw_dialog(); break;
        case ST_MENU: draw_popup(); break;
        case ST_BAG: draw_bag(); break;
        case ST_SHOP: draw_shop(); break;
        case ST_GUIDE: draw_guide(); break;
        case ST_ELEM: draw_elem(); break;
        case ST_HELP: draw_help(); break;
        case ST_PLAY: draw_fight(0); break;
        default: break;
    }
}
