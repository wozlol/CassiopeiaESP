// Makes a town from a seed. The same seed always makes the same town, so a save only has to keep the seed.
// Order: sea and beach, rivers, ponds, forests, plaza, buildings, paths (which become bridges where they cross water),
// extra bridges, a check that every piece of land can be reached, then trees and flowers.
#include "mm.h"

World W;
void *plat_alloc(size_t n);

// ---------- game random numbers ----------
static uint32_t rs = 0x2545F491u;
uint32_t rnd(void) { rs ^= rs << 13; rs ^= rs >> 17; rs ^= rs << 5; return rs; }
float frnd(void) { return (rnd() & 0xFFFFFF) / 16777216.0f; }
int irnd(int a, int b) { return a + (int)(rnd() % (uint32_t)(b - a + 1)); }
void rnd_seed(uint32_t s) { rs = s ? s : 0x2545F491u; for (int i = 0; i < 4; i++) rnd(); }
uint32_t hash32(uint32_t a, uint32_t b) {
    uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu;
    h ^= h >> 15; h *= 0x2C1B3C6Du; h ^= h >> 12; h *= 0x297A2D39u; h ^= h >> 15;
    return h;
}

// ---------- world random numbers, separate so a town never changes with play ----------
static uint32_t gs;
static uint32_t gr(void) { gs ^= gs << 13; gs ^= gs >> 17; gs ^= gs << 5; return gs; }
static float gf(void) { return (gr() & 0xFFFFFF) / 16777216.0f; }
static int gi(int a, int b) { return a + (int)(gr() % (uint32_t)(b - a + 1)); }

static float lat(int x, int y, uint32_t salt) { return (hash32((uint32_t)x * 7919u + (uint32_t)y * 104729u, W.seed ^ salt) & 0xFFFF) / 65535.0f; }
// smooth value noise, cell is the size of one lattice square in map cells
static float noise2(float x, float y, float cell, uint32_t salt) {
    float fx = x / cell, fy = y / cell;
    int ix = (int)floorf(fx), iy = (int)floorf(fy);
    float tx = fx - ix, ty = fy - iy;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    float a = lat(ix, iy, salt), b = lat(ix + 1, iy, salt), c = lat(ix, iy + 1, salt), d = lat(ix + 1, iy + 1, salt);
    return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
}

static const int DX4[4] = {1, -1, 0, 0}, DY4[4] = {0, 0, 1, -1};
static inline bool inb(int x, int y) { return x >= 0 && y >= 0 && x < MAP_W && y < MAP_H; }
static inline bool land_t(int t) { return t == T_GRASS || t == T_FOREST || t == T_SAND || t == T_DIRT || t == T_STONE; }
static inline bool blocking_obj(int o) {
    return o == O_OAK || o == O_PINE || o == O_BIRCH || o == O_BOULDER || o == O_STUMP || o == O_LAMP || o == O_SIGN || o == O_BLD || o == O_DOOR || o == O_SHOPDOOR;   // bushes and small rocks are walked over
}

bool walkable(int x, int y) {
    if (x <= 0 || y <= 0 || x >= MAP_W - 1 || y >= MAP_H - 1) return false;   // the ring of trees at the edge
    int t = W.g[y][x];
    if (is_water(t)) return false;
    return !blocking_obj(W.o[y][x]);
}
// Would a blocking thing at x,y cut the walkable cells around it apart? The walkable cells beside it must still reach each other
// without crossing it, within a small window. This keeps narrow paths and beach strips open.
static bool pinches(int x, int y) {
    int nx_[4], ny_[4], n = 0;
    for (int d = 0; d < 4; d++) {
        int ax = x + DX4[d], ay = y + DY4[d];
        if (inb(ax, ay) && walkable(ax, ay)) { nx_[n] = ax; ny_[n] = ay; n++; }
    }
    if (n < 2) return false;
    enum { WX = 10, WY = 5, WW = 2 * WX + 1, WH = 2 * WY + 1 };
    uint8_t seen[WH][WW];
    int16_t q[WH * WW];
    memset(seen, 0, sizeof seen);
    int qh = 0, qt = 0;
    seen[ny_[0] - y + WY][nx_[0] - x + WX] = 1;
    q[qt++] = (int16_t)((ny_[0] - y + WY) * WW + (nx_[0] - x + WX));
    while (qh < qt) {
        int c = q[qh++], cx = c % WW - WX + x, cy = c / WW - WY + y;
        for (int d = 0; d < 4; d++) {
            int ax = cx + DX4[d], ay = cy + DY4[d];
            int wx = ax - x + WX, wy = ay - y + WY;
            if (wx < 0 || wy < 0 || wx >= WW || wy >= WH || seen[wy][wx]) continue;
            if ((ax == x && ay == y) || !inb(ax, ay) || !walkable(ax, ay)) continue;
            seen[wy][wx] = 1; q[qt++] = (int16_t)(wy * WW + wx);
        }
    }
    for (int i = 1; i < n; i++) if (!seen[ny_[i] - y + WY][nx_[i] - x + WX]) return true;
    return false;
}
bool near_type(int x, int y, int r, int type) {
    for (int yy = y - r; yy <= y + r; yy++) for (int xx = x - r * 2; xx <= x + r * 2; xx++) if (inb(xx, yy) && W.g[yy][xx] == type) return true;
    return false;
}
bool near_obj(int x, int y, int r, int obj) {
    for (int yy = y - r; yy <= y + r; yy++) for (int xx = x - r * 2; xx <= x + r * 2; xx++) if (inb(xx, yy) && W.o[yy][xx] == obj) return true;
    return false;
}
bool near_water(int x, int y, int r) {
    for (int yy = y - r; yy <= y + r; yy++) for (int xx = x - r * 2; xx <= x + r * 2; xx++) if (inb(xx, yy) && is_water(W.g[yy][xx])) return true;
    return false;
}
int bridge_dir(int x, int y) {
    if (!inb(x, y) || W.g[y][x] != T_BRIDGE) return 0;
    bool wh = (inb(x - 1, y) && is_water(W.g[y][x - 1])) || (inb(x + 1, y) && is_water(W.g[y][x + 1]));
    bool wv = (inb(x, y - 1) && is_water(W.g[y - 1][x])) || (inb(x, y + 1) && is_water(W.g[y + 1][x]));
    if (wv && !wh) return 1;
    if (wh && !wv) return 2;
    return 3;
}

static float mdist(float x0, float y0, float x1, float y1) { float dx = (x1 - x0) * ASPECT, dy = y1 - y0; return sqrtf(dx * dx + dy * dy); }

// ---------- names ----------
const char *town_name_for(uint32_t seed, char *out, size_t cap) {
    static const char *const A[] = {"Moss", "Fern", "Mill", "Oak", "Brook", "Pine", "Thistle", "Willow", "Maple", "Clover", "Stone", "Hazel", "Fox", "Heron", "Otter", "Lark", "Misty", "Amber", "Silver", "Bramble", "Plum", "Dapple", "Mallow", "Cinder"};
    static const char *const B[] = {"brook", "hollow", "ford", "field", "wick", "dale", "glen", "burrow", "meadow", "ridge", "haven", "bend", "crossing", "holt", "mere", "side", "ton"};
    uint32_t h = hash32(seed, 77);
    snprintf(out, cap, "%s%s", A[h % (sizeof A / sizeof A[0])], B[(h >> 8) % (sizeof B / sizeof B[0])]);
    return out;
}

// ---------- terrain pieces ----------
static void stamp(float cx, float cy, float r, int type) {   // a disc of radius r, in units of a cell's height
    int x0 = (int)(cx - r / ASPECT) - 1, x1 = (int)(cx + r / ASPECT) + 1, y0 = (int)(cy - r) - 1, y1 = (int)(cy + r) + 1;
    for (int y = y0; y <= y1; y++) for (int x = x0; x <= x1; x++) {
        if (!inb(x, y)) continue;
        if (mdist((float)x, (float)y, cx, cy) > r) continue;
        int t = W.g[y][x];
        if (t == T_SEA || t == T_SEA_SHALLOW) continue;
        W.g[y][x] = (uint8_t)type;
    }
}

static void make_sea(void) {
    W.sea_side = gi(0, 3);
    float base = (W.sea_side == 0 || W.sea_side == 2) ? gi(5, 8) : gi(5, 8);   // in rows, a side sea is the same thickness in rows as a top one is
    float p1 = gf() * 6.28f, p2 = gf() * 6.28f, p3 = gf() * 6.28f;
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) {
        float along, d;
        switch (W.sea_side) {
            case 0: d = (float)y; along = (float)x; break;
            case 2: d = (float)(MAP_H - 1 - y); along = (float)x; break;
            case 3: d = x * ASPECT; along = (float)y * 2; break;
            default: d = (MAP_W - 1 - x) * ASPECT; along = (float)y * 2; break;
        }
        float t = base + 1.8f * sinf(along * 0.07f + p1) + 1.1f * sinf(along * 0.19f + p2) + 0.6f * sinf(along * 0.43f + p3);
        if (d < t) W.g[y][x] = d > t - 1.5f ? T_SEA_SHALLOW : T_SEA;
        else if (d < t + 1.8f + 0.9f * sinf(along * 0.31f + p2)) W.g[y][x] = T_SAND;
    }
}

static void make_river(float sx, float sy, float tx, float ty, float wide) {
    float u = sx * ASPECT, y = sy;
    float tu = tx * ASPECT;
    float wob = 0, steps = 0;
    for (int i = 0; i < 700; i++) {
        float x = u / ASPECT;
        if (!inb((int)x, (int)y)) { if (i > 30) break; }
        float desired = atan2f(ty - y, tu - u);
        wob += (gf() - 0.5f) * 0.55f;
        wob *= 0.92f;
        if (wob > 1.0f) wob = 1.0f;
        if (wob < -1.0f) wob = -1.0f;
        float h = desired + wob;
        u += cosf(h) * 0.75f; y += sinf(h) * 0.75f;
        steps += 1;
        float r = wide + 0.22f * sinf(steps * 0.21f) + 0.12f * sinf(steps * 0.57f);
        float dd = mdist(u / ASPECT, y, tx, ty);
        if (dd < 12) r += 0.35f * (1 - dd / 12);
        stamp(u / ASPECT, y, r, T_RIVER);
        if (inb((int)(u / ASPECT), (int)y) && (W.g[(int)y][(int)(u / ASPECT)] == T_SEA || W.g[(int)y][(int)(u / ASPECT)] == T_SEA_SHALLOW)) break;
        if (dd < 1.2f) break;
    }
}

static void shore_point(float *x, float *y) {
    for (int tries = 0; tries < 400; tries++) {
        int px = gi(4, MAP_W - 5), py = gi(4, MAP_H - 5);
        if (W.g[py][px] == T_SEA_SHALLOW || W.g[py][px] == T_SEA) { *x = (float)px; *y = (float)py; return; }
    }
    *x = MAP_W / 2; *y = MAP_H / 2;
}

static void make_rivers(void) {
    int n = gi(3, 4);
    for (int r = 0; r < n; r++) {
        float sx = 0, sy = 0, tx = 0, ty = 0;
        shore_point(&tx, &ty);
        // start from the edge or the inland heart, away from the sea side
        for (int tries = 0; tries < 50; tries++) {
            int side = gi(0, 3);
            if (side == W.sea_side) continue;
            if (side == 0) { sx = (float)gi(6, MAP_W - 7); sy = 1; }
            else if (side == 2) { sx = (float)gi(6, MAP_W - 7); sy = MAP_H - 2; }
            else if (side == 3) { sx = 1; sy = (float)gi(4, MAP_H - 5); }
            else { sx = MAP_W - 2; sy = (float)gi(4, MAP_H - 5); }
            if (mdist(sx, sy, tx, ty) > 28) break;
        }
        make_river(sx, sy, tx, ty, 0.85f + gf() * 0.30f);
        if (gf() < 0.7f) {   // a stream joins from the side
            // a stream that starts partway along the main river is not tracked, a random inland point works as well
            float ix = (float)gi(10, MAP_W - 11), iy = (float)gi(8, MAP_H - 9);
            if (W.g[(int)iy][(int)ix] != T_RIVER) {
                float jx = 0, jy = 0;
                // find the nearest river cell to join
                float best = 1e9f;
                for (int y = 0; y < MAP_H; y += 2) for (int x = 0; x < MAP_W; x += 2) if (W.g[y][x] == T_RIVER) { float d = mdist(ix, iy, (float)x, (float)y); if (d < best) { best = d; jx = (float)x; jy = (float)y; } }
                if (best < 34) make_river(ix, iy, jx, jy, 0.62f);
            }
        }
    }
}

static int island_bridge(int cx, int cy, int rx, int ry);
static void make_ponds(void) {
    int n = gi(1, 2);
    for (int p = 0; p < n; p++) {
        for (int tries = 0; tries < 60; tries++) {
            int rx = gi(8, 13), ry = gi(4, 6);
            int cx = gi(rx + 6, MAP_W - rx - 7), cy = gi(ry + 5, MAP_H - ry - 6);
            bool clear = true;
            for (int y = cy - ry - 3; y <= cy + ry + 3 && clear; y++) for (int x = cx - rx - 5; x <= cx + rx + 5; x++) if (inb(x, y) && (is_water(W.g[y][x]) || W.g[y][x] == T_SAND)) { clear = false; break; }
            if (!clear) continue;
            float p1 = gf() * 6.28f, p2 = gf() * 6.28f;
            for (int y = cy - ry - 2; y <= cy + ry + 2; y++) for (int x = cx - rx - 3; x <= cx + rx + 3; x++) {
                if (!inb(x, y)) continue;
                float dx = (x - cx) / (float)rx, dy = (y - cy) / (float)ry;
                float a = atan2f(dy, dx);
                float lim = 1.0f + 0.16f * sinf(a * 3 + p1) + 0.09f * sinf(a * 5 + p2);
                if (sqrtf(dx * dx + dy * dy) < lim) W.g[y][x] = T_POND;
            }
            if (rx >= 10) W.nbridge += island_bridge(cx, cy, rx, ry);
            break;
        }
    }
}

// a small island in a big pond with a bridge from its edge to the shore
static int island_bridge(int cx, int cy, int rx, int ry) {
    (void)ry;
    int irx = gi(2, 3);
    for (int y = cy - 1; y <= cy + 1; y++) for (int x = cx - irx; x <= cx + irx; x++) if (inb(x, y)) { W.g[y][x] = T_GRASS; }
    if (inb(cx, cy - 1)) W.o[cy - 1][cx] = O_OAK;
    int dir = gr() & 1 ? 1 : -1;
    int x = cx + dir * (irx + 1), n = 0;
    while (inb(x, cy) && is_water(W.g[cy][x]) && n < rx + 6) { W.g[cy][x] = T_BRIDGE; x += dir; n++; }
    return 1;
}

static void make_forests(void) {
    int n = gi(4, 6);
    for (int f = 0; f < n; f++) {
        float cx = (float)gi(8, MAP_W - 9), cy = (float)gi(6, MAP_H - 7), r = 6 + gf() * 6;
        float p = gf() * 6.28f;
        for (int y = (int)(cy - r) - 2; y <= (int)(cy + r) + 2; y++) for (int x = (int)(cx - r / ASPECT) - 2; x <= (int)(cx + r / ASPECT) + 2; x++) {
            if (!inb(x, y) || W.g[y][x] != T_GRASS) continue;
            float d = mdist((float)x, (float)y, cx, cy), a = atan2f((y - cy), (x - cx) * ASPECT);
            if (d < r * (0.85f + 0.2f * sinf(a * 4 + p)) ) W.g[y][x] = T_FOREST;
        }
    }
}

// ---------- buildings ----------
static bool footprint_ok(int x, int y, int w, int h, int mx, int my) {
    for (int yy = y - my; yy < y + h + my + 1; yy++) for (int xx = x - mx; xx < x + w + mx; xx++) {
        if (!inb(xx, yy)) return false;
        int t = W.g[yy][xx];
        if (is_water(t) || t == T_SAND || t == T_STONE) return false;
        if (W.o[yy][xx] != O_NONE) return false;
    }
    return true;
}
static void put_building(int idx, int x, int y, int w, int h, int kind, int col) {
    Building *b = &W.bld[idx];
    b->x = x; b->y = y; b->w = w; b->h = h; b->kind = kind; b->col = col; b->vil = -1;
    for (int yy = y; yy < y + h; yy++) for (int xx = x; xx < x + w; xx++) W.o[yy][xx] = O_BLD;
    int dx = x + w / 2, dy = y + h - 1;
    W.o[dy][dx] = kind == 1 ? O_SHOPDOOR : O_DOOR;   // kinds 2 and 3 are the Asciiroids and Scrabtris houses, their door is a plain door
    b->dx = dx; b->dy = dy + 1;
    // a doormat of dirt in front
    for (int xx = dx - 1; xx <= dx + 1; xx++) if (inb(xx, dy + 1) && land_t(W.g[dy + 1][xx]) && W.g[dy + 1][xx] != T_STONE) W.g[dy + 1][xx] = T_DIRT;
}

static void make_plaza(void) {
    // the plaza is a stone oval on dry land near the middle
    int bestx = MAP_W / 2, besty = MAP_H / 2;
    float bestd = 1e9f;
    for (int y = 12; y < MAP_H - 10; y++) for (int x = 18; x < MAP_W - 18; x++) {
        float d = mdist((float)x, (float)y, MAP_W / 2.0f, MAP_H / 2.0f);
        if (d >= bestd) continue;
        bool ok = true;
        for (int yy = y - 10; yy <= y + 5 && ok; yy += 1) for (int xx = x - 14; xx <= x + 14; xx++) if (!inb(xx, yy) || is_water(W.g[yy][xx]) || W.g[yy][xx] == T_SAND) { ok = false; break; }
        if (ok) { bestd = d; bestx = x; besty = y; }
    }
    W.plaza_x = bestx; W.plaza_y = besty;
    for (int y = besty - 4; y <= besty + 4; y++) for (int x = bestx - 10; x <= bestx + 10; x++) {
        if (!inb(x, y)) continue;
        float dx = (x - bestx) / 9.0f, dy = (y - besty) / 3.6f;
        if (dx * dx + dy * dy <= 1.0f) W.g[y][x] = T_STONE;
    }
}

static void place_buildings(void) {
    W.nbld = 0;
    // the shop sits on the north side of the plaza facing it
    int sw = 9, sh = 4;
    int sx = W.plaza_x - sw / 2, sy = W.plaza_y - 4 - sh;
    put_building(W.nbld++, sx, sy, sw, sh, 1, 0);
    // The Asciiroids house and the Scrabtris house, then the villagers' houses. Each one is the best of a handful of tries, the farthest from the others.
    for (int j = 0; j < NVIL - 1 + 2; j++) {
        int kind = j < 2 ? 2 + j : 0, i = j - 2;
        bool near_plaza = j < 4;   // the two game houses and the first two homes stay fairly close to the plaza
        int bx = -1, by = -1;
        float bestscore = -1;
        for (int t = 0; t < 400; t++) {
            int w = 7, h = 4;
            int x = gi(5, MAP_W - w - 5), y = gi(6, MAP_H - h - 6);
            if (!footprint_ok(x, y, w, h, 3, 2)) continue;
            float dp = mdist((float)(x + w / 2), (float)(y + h), (float)W.plaza_x, (float)W.plaza_y);
            if (dp < 9) continue;
            if (kind && dp > 22) continue;
            float md = 1e9f;
            for (int b = 0; b < W.nbld; b++) { float d = mdist((float)(x + w / 2), (float)y, (float)(W.bld[b].x + W.bld[b].w / 2), (float)W.bld[b].y); if (d < md) md = d; }
            float score = md + (near_plaza ? -dp * 0.6f : 0) + gf() * 4;
            if (score > bestscore) { bestscore = score; bx = x; by = y; }
        }
        if (bx < 0) continue;
        put_building(W.nbld++, bx, by, 7, 4, kind, kind ? 0 : i);
    }
}

// ---------- paths, and bridges where they cross water ----------
#define NST (MAP_W * MAP_H * 4)
static uint16_t *dist_; static uint16_t *prev_; static uint32_t *heap_; static int heap_n, heap_cap;
static void hpush(uint32_t k) {
    if (heap_n >= heap_cap) return;
    int i = heap_n++;
    while (i > 0) { int p = (i - 1) / 2; if (heap_[p] <= k) break; heap_[i] = heap_[p]; i = p; }
    heap_[i] = k;
}
static uint32_t hpop(void) {
    uint32_t top = heap_[0], last = heap_[--heap_n];
    int i = 0;
    for (;;) { int c = i * 2 + 1; if (c >= heap_n) break; if (c + 1 < heap_n && heap_[c + 1] < heap_[c]) c++; if (heap_[c] >= last) break; heap_[i] = heap_[c]; i = c; }
    if (heap_n > 0) heap_[i] = last;
    return top;
}
static int cell_cost(int x, int y, bool turn, bool *ok) {
    *ok = true;
    if (!inb(x, y)) { *ok = false; return 0; }
    int t = W.g[y][x], o = W.o[y][x];
    if (o == O_BLD || o == O_DOOR || o == O_SHOPDOOR) { *ok = false; return 0; }
    if (t == T_SEA || t == T_SEA_SHALLOW) { *ok = false; return 0; }
    if (t == T_RIVER || t == T_POND) return 14 + (turn ? 7 : 0);
    if (t == T_BRIDGE || t == T_DIRT || t == T_STONE) return 1 + (turn ? 1 : 0);
    return 3 + (turn ? 1 : 0);
}
// walks from (sx, sy) to the nearest stone of the plaza, carving a path
static bool carve_path(int sx, int sy) {
    for (int i = 0; i < NST; i++) dist_[i] = 0xFFFF;
    heap_n = 0;
    for (int d = 0; d < 4; d++) { dist_[(sy * MAP_W + sx) * 4 + d] = 0; prev_[(sy * MAP_W + sx) * 4 + d] = 0xFFFF; hpush(((uint32_t)0 << 16) | (uint32_t)((sy * MAP_W + sx) * 4 + d)); }
    int goal = -1;
    while (heap_n) {
        uint32_t k = hpop();
        int st = (int)(k & 0xFFFF);
        // state numbers need 15 bits: 128 * 64 * 4 = 32768 fits in 16
        int c = (int)(k >> 16);
        if (c > dist_[st]) continue;
        int cell = st >> 2, d = st & 3, x = cell % MAP_W, y = cell / MAP_W;
        if (W.g[y][x] == T_STONE) { goal = st; break; }
        for (int nd = 0; nd < 4; nd++) {
            if (nd == (d ^ 1)) continue;   // no turning around on the spot
            int nx = x + DX4[nd], ny = y + DY4[nd];
            bool ok;
            int cc = cell_cost(nx, ny, nd != d, &ok);
            if (!ok) continue;
            int nc = c + cc;
            if (nc > 60000) continue;
            int ns = (ny * MAP_W + nx) * 4 + nd;
            if (nc < dist_[ns]) { dist_[ns] = (uint16_t)nc; prev_[ns] = (uint16_t)st; hpush(((uint32_t)nc << 16) | (uint32_t)ns); }
        }
    }
    if (goal < 0) return false;
    int st = goal;
    while (st != 0xFFFF) {
        int cell = st >> 2, d = st & 3, x = cell % MAP_W, y = cell / MAP_W;
        int t = W.g[y][x];
        bool vertical = d >= 2;
        if (t == T_RIVER || t == T_POND) { W.g[y][x] = T_BRIDGE; W.nbridge++; if (vertical && inb(x + 1, y) && is_water(W.g[y][x + 1]) && W.g[y][x + 1] != T_SEA) W.g[y][x + 1] = T_BRIDGE; }
        else if (t == T_GRASS || t == T_FOREST || t == T_SAND) { W.g[y][x] = T_DIRT; if (vertical && inb(x + 1, y) && (W.g[y][x + 1] == T_GRASS || W.g[y][x + 1] == T_FOREST) && W.o[y][x + 1] == O_NONE) W.g[y][x + 1] = T_DIRT; }
        st = prev_[st];
    }
    return true;
}

static void make_paths(void) {
    dist_ = plat_alloc(sizeof(uint16_t) * NST);
    prev_ = plat_alloc(sizeof(uint16_t) * NST);
    heap_cap = 400000;
    heap_ = plat_alloc(sizeof(uint32_t) * (size_t)heap_cap);
    if (!dist_ || !prev_ || !heap_) return;
    for (int b = 0; b < W.nbld; b++) {
        Building *bd = &W.bld[b];
        if (inb(bd->dx, bd->dy)) carve_path(bd->dx, bd->dy);
    }
}

// ---------- extra bridges, a lot of them ----------
static bool bridge_near(int x, int y, float r) {
    for (int yy = (int)(y - r) - 1; yy <= (int)(y + r) + 1; yy++) for (int xx = x - (int)(r / ASPECT) - 1; xx <= x + (int)(r / ASPECT) + 1; xx++)
        if (inb(xx, yy) && W.g[yy][xx] == T_BRIDGE && mdist((float)xx, (float)yy, (float)x, (float)y) < r) return true;
    return false;
}
static bool lamp_spot(int x, int y) { return inb(x, y) && land_t(W.g[y][x]) && W.o[y][x] == O_NONE && W.g[y][x] != T_DIRT && !pinches(x, y); }
static void extra_bridges(void) {
    typedef struct { int x, y, run; bool horiz; } Cand;
    Cand *c = plat_alloc(sizeof(Cand) * 4000);
    if (!c) return;
    int n = 0;
    for (int y = 3; y < MAP_H - 3 && n < 3990; y++) for (int x = 3; x < MAP_W - 3 && n < 3990; x++) {
        if (W.g[y][x] != T_RIVER) continue;
        if (land_t(W.g[y][x - 1]) && W.o[y][x - 1] == O_NONE) {   // a crossing from the west bank
            int xx = x, run = 0;
            while (xx < MAP_W - 3 && W.g[y][xx] == T_RIVER) { xx++; run++; }
            if (run >= 2 && run <= 9 && land_t(W.g[y][xx]) && W.o[y][xx] == O_NONE && land_t(W.g[y][xx + 1])) c[n++] = (Cand){x, y, run, true};
        }
        if (land_t(W.g[y - 1][x]) && W.o[y - 1][x] == O_NONE) {   // from the north bank
            int yy = y, run = 0;
            while (yy < MAP_H - 3 && W.g[yy][x] == T_RIVER) { yy++; run++; }
            if (run >= 2 && run <= 6 && land_t(W.g[yy][x]) && W.o[yy][x] == O_NONE && land_t(W.g[yy + 1][x])) c[n++] = (Cand){x, y, run, false};
        }
    }
    // shuffle
    for (int i = n - 1; i > 0; i--) { int j = (int)(gr() % (uint32_t)(i + 1)); Cand t = c[i]; c[i] = c[j]; c[j] = t; }
    int made = 0, want = gi(16, 22);
    for (int i = 0; i < n && made < want; i++) {
        Cand *k = &c[i];
        int mx = k->horiz ? k->x + k->run / 2 : k->x, my = k->horiz ? k->y : k->y + k->run / 2;
        if (bridge_near(mx, my, 7.0f)) continue;
        if (k->horiz) {
            // keep it clear of other water on the rows above and below so it is a plain crossing
            for (int x = k->x; x < k->x + k->run; x++) W.g[k->y][x] = T_BRIDGE;
            for (int s = 0; s < 3; s++) { if (W.g[k->y][k->x - 1 - s] != T_BRIDGE && land_t(W.g[k->y][k->x - 1 - s]) && W.g[k->y][k->x - 1 - s] != T_STONE) W.g[k->y][k->x - 1 - s] = T_DIRT; if (land_t(W.g[k->y][k->x + k->run + s]) && W.g[k->y][k->x + k->run + s] != T_STONE) W.g[k->y][k->x + k->run + s] = T_DIRT; }
            if (lamp_spot(k->x - 1, k->y - 1)) W.o[k->y - 1][k->x - 1] = O_LAMP;
            if (lamp_spot(k->x + k->run, k->y + 1)) W.o[k->y + 1][k->x + k->run] = O_LAMP;
        } else {
            for (int y = k->y; y < k->y + k->run; y++) { W.g[y][k->x] = T_BRIDGE; if (is_water(W.g[y][k->x + 1]) && W.g[y][k->x + 1] != T_SEA) W.g[y][k->x + 1] = T_BRIDGE; }
            for (int s = 0; s < 3; s++) {
                for (int dx = 0; dx < 2; dx++) {
                    int ya = k->y - 1 - s, yb = k->y + k->run + s;
                    if (inb(k->x + dx, ya) && land_t(W.g[ya][k->x + dx]) && W.g[ya][k->x + dx] != T_STONE) W.g[ya][k->x + dx] = T_DIRT;
                    if (inb(k->x + dx, yb) && land_t(W.g[yb][k->x + dx]) && W.g[yb][k->x + dx] != T_STONE) W.g[yb][k->x + dx] = T_DIRT;
                }
            }
            if (lamp_spot(k->x - 2, k->y - 1)) W.o[k->y - 1][k->x - 2] = O_LAMP;
            if (lamp_spot(k->x + 3, k->y + k->run)) W.o[k->y + k->run][k->x + 3] = O_LAMP;
        }
        made++; W.nbridge++;
    }
    free(c);
}

// ---------- every piece of land can be reached ----------
static uint8_t *reach_;
static int flood(int sx, int sy) {
    int n = 0;
    int *q = plat_alloc(sizeof(int) * MAP_W * MAP_H);
    if (!q) return 0;
    int qh = 0, qt = 0;
    q[qt++] = sy * MAP_W + sx; reach_[sy * MAP_W + sx] = 1;
    while (qh < qt) {
        int cell = q[qh++], x = cell % MAP_W, y = cell / MAP_W;
        n++;
        for (int d = 0; d < 4; d++) {
            int nx = x + DX4[d], ny = y + DY4[d];
            if (!inb(nx, ny) || reach_[ny * MAP_W + nx] || !walkable(nx, ny)) continue;
            reach_[ny * MAP_W + nx] = 1; q[qt++] = ny * MAP_W + nx;
        }
    }
    free(q);
    return n;
}
// finds land that cannot be reached and lays a bridge across the water to it
static void connect_islands(void) {
    int *par = plat_alloc(sizeof(int) * MAP_W * MAP_H);
    int *q = plat_alloc(sizeof(int) * MAP_W * MAP_H);
    if (!reach_ || !par || !q) return;
    for (int round = 0; round < 80; round++) {
        memset(reach_, 0, MAP_W * MAP_H);
        int sx = W.plaza_x, sy = W.plaza_y + 1;
        flood(sx, sy);
        // find an unreached walkable cell with room around it
        int ux = -1, uy = -1;
        for (int y = 2; y < MAP_H - 2 && ux < 0; y++) for (int x = 2; x < MAP_W - 2; x++) {
            if (reach_[y * MAP_W + x] || !walkable(x, y) || (W.g[y][x] != T_GRASS && W.g[y][x] != T_FOREST && W.g[y][x] != T_DIRT)) continue;
            // count its region
            int cnt = 0;
            for (int yy = y - 2; yy <= y + 2; yy++) for (int xx = x - 4; xx <= x + 4; xx++) if (inb(xx, yy) && walkable(xx, yy) && !reach_[yy * MAP_W + xx]) cnt++;
            if (cnt >= 8) { ux = x; uy = y; break; }
        }
        if (ux < 0) break;
#ifdef MMDEBUG
        fprintf(stderr, "round %d unreached cell %d,%d\n", round, ux, uy);
#endif
        // walk outward from the unreached cell over unreached land and water until a reached cell is touched
        for (int i = 0; i < MAP_W * MAP_H; i++) par[i] = -2;
        int qh = 0, qt = 0, found = -1;
        q[qt++] = uy * MAP_W + ux; par[uy * MAP_W + ux] = -1;
        while (qh < qt && found < 0) {
            int cell = q[qh++], x = cell % MAP_W, y = cell / MAP_W;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX4[d], ny = y + DY4[d];
                if (!inb(nx, ny) || par[ny * MAP_W + nx] != -2) continue;
                int t = W.g[ny][nx];
                if (t == T_SEA) continue;
                if (reach_[ny * MAP_W + nx]) { par[ny * MAP_W + nx] = cell; found = ny * MAP_W + nx; break; }
                if (!is_water(t) && !walkable(nx, ny)) continue;
                par[ny * MAP_W + nx] = cell; q[qt++] = ny * MAP_W + nx;
            }
        }
#ifdef MMDEBUG
        fprintf(stderr, "  found %d\n", found);
#endif
        if (found < 0) {   // an islet in the sea: turn it into water so nothing is stranded
            for (int yy = uy - 3; yy <= uy + 3; yy++) for (int xx = ux - 6; xx <= ux + 6; xx++) if (inb(xx, yy) && !reach_[yy * MAP_W + xx] && walkable(xx, yy)) W.g[yy][xx] = T_POND;
            continue;
        }
        for (int cell = par[found]; cell >= 0; cell = par[cell]) {
            int x = cell % MAP_W, y = cell / MAP_W;
            if (is_water(W.g[y][x])) { W.g[y][x] = T_BRIDGE; }
        }
        W.nbridge++;
    }
    free(q); free(par);
}

// ---------- things growing and lying about ----------
static bool too_close_to_path(int x, int y) {
    for (int yy = y - 1; yy <= y + 1; yy++) for (int xx = x - 2; xx <= x + 2; xx++) if (inb(xx, yy)) { int t = W.g[yy][xx]; if (t == T_DIRT || t == T_STONE || t == T_BRIDGE) return true; }
    return false;
}
static bool too_close_to_bld(int x, int y, int mx, int my) {
    for (int b = 0; b < W.nbld; b++) {
        Building *bd = &W.bld[b];
        if (x >= bd->x - mx && x < bd->x + bd->w + mx && y >= bd->y - my && y < bd->y + bd->h + my + 1) return true;
    }
    return false;
}
static void make_pit(void) {
    // a round clearing of bare earth, away from everything, where small mammals gather at night
    float best = -1; int bx = MAP_W / 4, by = MAP_H / 2;
    for (int t = 0; t < 200; t++) {
        int x = gi(14, MAP_W - 15), y = gi(8, MAP_H - 9);
        bool ok = true;
        for (int yy = y - 4; yy <= y + 4 && ok; yy++) for (int xx = x - 9; xx <= x + 9; xx++) { int g = W.g[yy][xx]; if (!(g == T_GRASS || g == T_FOREST) || W.o[yy][xx] != O_NONE) { ok = false; break; } }
        if (!ok) continue;
        float d = mdist((float)x, (float)y, (float)W.plaza_x, (float)W.plaza_y);
        float md = 1e9f;
        for (int b = 0; b < W.nbld; b++) { float dd = mdist((float)x, (float)y, (float)W.bld[b].x, (float)W.bld[b].y); if (dd < md) md = dd; }
        float score = fminf(d, 30) + fminf(md, 20);
        if (score > best) { best = score; bx = x; by = y; }
    }
    W.pit_x = bx; W.pit_y = by;
    for (int y = by - 3; y <= by + 3; y++) for (int x = bx - 7; x <= bx + 7; x++) {
        float dx = (x - bx) / 6.5f, dy = (y - by) / 2.8f;
        float r = dx * dx + dy * dy;
        if (r <= 1.0f && inb(x, y)) W.g[y][x] = T_DIRT;
        else if (r <= 1.5f && r > 1.2f && inb(x, y) && (hash32((uint32_t)x, (uint32_t)y) & 3) == 0) W.o[y][x] = O_STUMP;   // a ring of stumps for the crowd
    }
}

static void scatter_objects(void) {
    for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
        int t = W.g[y][x];
        if (W.o[y][x] != O_NONE) continue;
        float r = gf();
        if (is_water(t)) {
            if (t == T_RIVER || t == T_POND) {
                bool shore = false;
                for (int d = 0; d < 4; d++) if (land_t(W.g[y + DY4[d]][x + DX4[d]])) shore = true;
                if (shore && r < 0.12f && W.g[y][x] != T_SEA) W.o[y][x] = O_REED;
                else if (t == T_POND && !shore && r < 0.07f) W.o[y][x] = O_LILY;
            }
            continue;
        }
        if (t == T_BRIDGE || t == T_DIRT || t == T_STONE) continue;
        if (too_close_to_path(x, y) || too_close_to_bld(x, y, 2, 1)) continue;
        if (t == T_SAND) { if (r < 0.012f) W.o[y][x] = O_ROCK; continue; }
        float meadow = noise2((float)x, (float)y * 2, 9.0f, 31);
        float grove = noise2((float)x, (float)y * 2, 14.0f, 57);
        if (t == T_FOREST) {
            if (r < 0.26f) W.o[y][x] = (gr() % 10 < 6) ? O_PINE : (gr() & 1 ? O_OAK : O_BIRCH);
            else if (r < 0.30f) W.o[y][x] = O_BUSH;
            else if (r < 0.315f) W.o[y][x] = O_MUSH;
            else if (r < 0.325f) W.o[y][x] = O_ROCK;
            else if (r < 0.332f) W.o[y][x] = O_STUMP;
            continue;
        }
        float treep = 0.014f + 0.07f * grove * grove;
        float flowp = 0.008f + 0.20f * meadow * meadow * meadow;
        if (r < treep) W.o[y][x] = gr() % 10 < 7 ? O_OAK : (gr() & 1 ? O_BIRCH : O_PINE);
        else if (r < treep + 0.022f) W.o[y][x] = O_BUSH;
        else if (r < treep + 0.022f + flowp) W.o[y][x] = O_FLOWER;
        else if (r < treep + 0.022f + flowp + 0.012f) W.o[y][x] = O_ROCK;
        else if (r < treep + 0.022f + flowp + 0.0145f) W.o[y][x] = O_BOULDER;
        else if (r < treep + 0.022f + flowp + 0.0165f) W.o[y][x] = O_STUMP;
    }
    // lamps around the plaza
    for (int k = 0; k < 4; k++) {
        int x = W.plaza_x + (k & 1 ? 10 : -10), y = W.plaza_y + (k & 2 ? 4 : -4);
        if (lamp_spot(x, y)) W.o[y][x] = O_LAMP;
    }
    // a signpost on the plaza
    if (inb(W.plaza_x + 5, W.plaza_y) && W.g[W.plaza_y][W.plaza_x + 5] == T_STONE) W.o[W.plaza_y][W.plaza_x + 5] = O_SIGN;
}

// trees and boulders must not wall anybody in
static void unblock(void) {
    for (int pass = 0; pass < 8; pass++) {
        memset(reach_, 0, MAP_W * MAP_H);
        flood(W.plaza_x, W.plaza_y + 1);
        int changed = 0;
        for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
            if (!blocking_obj(W.o[y][x]) || W.o[y][x] == O_BLD || W.o[y][x] == O_DOOR || W.o[y][x] == O_SHOPDOOR || is_water(W.g[y][x])) continue;
            bool hasr = false, hasu = false;
            for (int d = 0; d < 4; d++) {
                int nx = x + DX4[d], ny = y + DY4[d];
                if (reach_[ny * MAP_W + nx]) hasr = true;
                else if (walkable(nx, ny)) hasu = true;
            }
            if (hasr && hasu) { W.o[y][x] = O_NONE; changed++; }
        }
        if (!changed) break;
    }
}

// Anything that pinches a narrow way shut is taken away, trees and boulders first so a lamp post is kept when it can be.
static void unpinch(void) {
    for (int pass = 0; pass < 6; pass++) {
        int changed = 0;
        for (int tier = 0; tier < 2; tier++)
            for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
                int o = W.o[y][x];
                bool post = o == O_LAMP || o == O_SIGN;
                if (!blocking_obj(o) || o == O_BLD || o == O_DOOR || o == O_SHOPDOOR || is_water(W.g[y][x])) continue;
                if (post != (tier == 1)) continue;
                if (pinches(x, y)) { W.o[y][x] = O_NONE; changed++; }
            }
        if (!changed) break;
    }
}

static void make_skyline(void) {
    float p1 = gf() * 6.28f, p2 = gf() * 6.28f, p3 = gf() * 6.28f;
    for (int i = 0; i < 160; i++) {
        float v = 2.2f + 1.5f * sinf(i * 0.06f + p1) + 1.1f * sinf(i * 0.17f + p2) + 0.7f * sinf(i * 0.41f + p3) + (gf() - 0.5f) * 0.6f;
        if (v < 0) v = 0;
        if (v > 7) v = 7;
        W.sky[i] = (uint8_t)v;
    }
}

// The magic boat floats in the water beside a beach cell that can be reached from the plaza, as near the plaza as there is.
static void place_boat(void) {
    W.boat_x = W.boat_y = W.dock_x = W.dock_y = -1;
    float best = 1e9f;
    for (int y = 2; y < MAP_H - 2; y++) for (int x = 2; x < MAP_W - 2; x++) {
        if (!(W.g[y][x] == T_SEA_SHALLOW || W.g[y][x] == T_SEA) || W.o[y][x] != O_NONE) continue;
        for (int d = 0; d < 4; d++) {
            int sx = x + DX4[d], sy = y + DY4[d];
            if (!inb(sx, sy) || W.g[sy][sx] != T_SAND || !walkable(sx, sy) || !reach_[sy * MAP_W + sx] || W.o[sy][sx] != O_NONE) continue;
            float dd = mdist((float)sx, (float)sy, (float)W.plaza_x, (float)W.plaza_y);
            if (dd < best) { best = dd; W.boat_x = x; W.boat_y = y; W.dock_x = sx; W.dock_y = sy; }
        }
    }
    if (W.boat_x >= 0) W.o[W.boat_y][W.boat_x] = O_BOAT;
}

static bool gen_once(uint32_t seed, int attempt, bool last) {
    memset(&W, 0, sizeof W);
    W.seed = seed ? seed : 1;
    gs = hash32(W.seed, 12345 + (uint32_t)attempt * 977u) | 1;
    for (int i = 0; i < 6; i++) gr();
    town_name_for(W.seed, W.town, sizeof W.town);
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) { W.g[y][x] = T_GRASS; W.v[y][x] = (uint8_t)(hash32((uint32_t)(x * 131 + y * 7), W.seed) >> 8); }
    make_sea();
    make_rivers();
    make_ponds();
    make_forests();
    make_plaza();
    place_buildings();
    make_paths();
    extra_bridges();
    reach_ = plat_alloc(MAP_W * MAP_H);
    connect_islands();
    make_pit();
    scatter_objects();
    if (reach_) unblock();
    unpinch();
    // a ring of trees along the edge of the map, so the town has a visible edge
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if ((x == 0 || y == 0 || x == MAP_W - 1 || y == MAP_H - 1) && !is_water(W.g[y][x])) { W.o[y][x] = O_PINE; if (W.g[y][x] == T_GRASS) W.g[y][x] = T_FOREST; }
    make_skyline();
    int nhouse = 0, ngame = 0;
    for (int b = 0; b < W.nbld; b++) { if (W.bld[b].kind == 0) nhouse++; else if (W.bld[b].kind >= 2) ngame++; }
    bool ok = nhouse >= NVIL - 1 && ngame == 2 && reach_;
    if (reach_) {
        memset(reach_, 0, MAP_W * MAP_H);
        flood(W.plaza_x, W.plaza_y + 1);
        for (int b = 0; b < W.nbld; b++) if (!reach_[W.bld[b].dy * MAP_W + W.bld[b].dx]) ok = false;
        int stranded = 0;
        for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) if (walkable(x, y) && !reach_[y * MAP_W + x]) stranded++;
        if (stranded > 24) ok = false;
        if (ok || last) {   // whatever is left over becomes thick woods
            for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) if (walkable(x, y) && !reach_[y * MAP_W + x]) { W.o[y][x] = O_PINE; W.g[y][x] = T_FOREST; }
        }
        if (ok || last) place_boat();
    }
    free(reach_); reach_ = NULL;
    free(dist_); free(prev_); free(heap_); dist_ = NULL; prev_ = NULL; heap_ = NULL;
    return ok;
}

void world_generate(uint32_t seed) {
    for (int attempt = 0; attempt < 6; attempt++) if (gen_once(seed, attempt, attempt == 5)) return;
}


// ---------- a magic island ----------
// Small on purpose: about 50 cells wide and 25 rows tall, so a visit is short. The same seed makes the same island, but nothing about it is saved.
void island_generate(uint32_t seed, const IsleGen *p) {
    memset(&W, 0, sizeof W);
    W.seed = seed ? seed : 1;
    gs = hash32(W.seed, 4242) | 1;
    for (int i = 0; i < 6; i++) gr();
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) { W.g[y][x] = T_SEA; W.v[y][x] = (uint8_t)(hash32((uint32_t)(x * 131 + y * 7), W.seed) >> 8); }
    float cx = MAP_W / 2 + (float)gi(-6, 6), cy = MAP_H / 2 + (float)gi(-2, 2);
    float R = 11.5f + gf() * 2.0f;
    float p1 = gf() * 6.28f, p2 = gf() * 6.28f, p3 = gf() * 6.28f;
    for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
        float d = mdist((float)x, (float)y, cx, cy);
        float ang = atan2f((float)(y - cy), (x - cx) * ASPECT);
        float edge = R * (1.0f + 0.20f * sinf(3 * ang + p1) + 0.11f * sinf(5 * ang + p2) + 0.06f * sinf(9 * ang + p3));
        if (d < edge - 2.0f) W.g[y][x] = noise2((float)x, (float)y * 2, 8.0f, 91) > 0.62f ? p->alt : p->ground;
        else if (d < edge) W.g[y][x] = T_SAND;
        else if (d < edge + 1.8f) W.g[y][x] = T_SEA_SHALLOW;
    }
    // the dock, on the south side of the island, with the boat in the water below it
    W.boat_x = W.boat_y = W.dock_x = W.dock_y = -1;
    for (int k = 0; k < 24 && W.boat_x < 0; k++) {
        int x = (int)cx + ((k & 1) ? (k + 1) / 2 : -(k / 2));
        for (int y = MAP_H - 3; y > (int)cy; y--) {
            if (W.g[y][x] == T_SEA || W.g[y][x] == T_SEA_SHALLOW) continue;
            if (W.g[y][x] == T_SAND && is_water(W.g[y + 1][x])) { W.dock_x = x; W.dock_y = y; W.boat_x = x; W.boat_y = y + 1; }
            break;
        }
    }
    if (W.boat_x < 0) { W.dock_x = (int)cx; W.dock_y = (int)cy; W.g[W.dock_y][W.dock_x] = T_SAND; W.boat_x = W.dock_x; W.boat_y = W.dock_y + 1; W.g[W.boat_y][W.boat_x] = T_SEA_SHALLOW; }
    W.plaza_x = W.dock_x; W.plaza_y = W.dock_y - 1;
    W.pit_x = W.pit_y = -999;
    W.sea_side = 2;
    for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
        int t = W.g[y][x];
        if (is_water(t) || (abs(x - W.dock_x) <= 1 && abs(y - W.dock_y) <= 1)) continue;
        float r = gf() * 1000.0f;
        if (t == T_SAND) { if (r < 9) W.o[y][x] = O_ROCK; else if (r < 9 + p->bush / 3) W.o[y][x] = O_BUSH; continue; }
        if (t == T_DIRT || t == T_STONE) { if (r < p->rock / 2) W.o[y][x] = O_ROCK; else if (r < p->rock / 2 + p->boulder / 2) W.o[y][x] = O_BOULDER; continue; }
        float acc = p->trees;
        if (r < acc) { W.o[y][x] = p->tree; continue; }
        acc += p->bush; if (r < acc) { W.o[y][x] = O_BUSH; continue; }
        acc += p->flower; if (r < acc) { W.o[y][x] = O_FLOWER; continue; }
        acc += p->rock; if (r < acc) { W.o[y][x] = O_ROCK; continue; }
        acc += p->boulder; if (r < acc) { W.o[y][x] = O_BOULDER; continue; }
        acc += p->mush; if (r < acc) { W.o[y][x] = O_MUSH; continue; }
        acc += p->stump; if (r < acc) { W.o[y][x] = O_STUMP; continue; }
    }
    W.o[W.boat_y][W.boat_x] = O_BOAT;
    // nothing may wall anybody in, and land that cannot be reached becomes rock
    reach_ = plat_alloc(MAP_W * MAP_H);
    if (reach_) {
        for (int pass = 0; pass < 8; pass++) {
            memset(reach_, 0, MAP_W * MAP_H);
            flood(W.dock_x, W.dock_y);
            int changed = 0;
            for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
                if (!blocking_obj(W.o[y][x]) || is_water(W.g[y][x])) continue;
                bool hasr = false, hasu = false;
                for (int d = 0; d < 4; d++) {
                    int nx = x + DX4[d], ny = y + DY4[d];
                    if (reach_[ny * MAP_W + nx]) hasr = true; else if (walkable(nx, ny)) hasu = true;
                }
                if (hasr && hasu) { W.o[y][x] = O_NONE; changed++; }
            }
            if (!changed) break;
        }
        unpinch();
        memset(reach_, 0, MAP_W * MAP_H);
        flood(W.dock_x, W.dock_y);
        for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) if (walkable(x, y) && !reach_[y * MAP_W + x]) W.o[y][x] = O_BOULDER;
        free(reach_); reach_ = NULL;
    }
    make_skyline();
    for (int i = 0; i < 160; i++) W.sky[i] = (uint8_t)(W.sky[i] / 3);   // a low horizon, it is an island in the sea
}
