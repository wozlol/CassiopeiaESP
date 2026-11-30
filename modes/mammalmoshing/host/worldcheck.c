#include "../main/mm.h"
void *plat_alloc(size_t n) { return calloc(1, n); }
int plat_cols, plat_rows, plat_font;
static int reach_count(void) {
    static uint8_t seen[MAP_H][MAP_W]; static int q[MAP_W * MAP_H]; memset(seen, 0, sizeof seen);
    int qh = 0, qt = 0, n = 0;
    q[qt++] = (W.plaza_y + 1) * MAP_W + W.plaza_x; seen[W.plaza_y + 1][W.plaza_x] = 1;
    while (qh < qt) { int c = q[qh++], x = c % MAP_W, y = c / MAP_W; n++; static const int dx[4] = {1,-1,0,0}, dy[4] = {0,0,1,-1};
        for (int d = 0; d < 4; d++) { int nx = x + dx[d], ny = y + dy[d]; if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H || seen[ny][nx] || !walkable(nx, ny)) continue; seen[ny][nx] = 1; q[qt++] = ny * MAP_W + nx; } }
    return n;
}
// Objects that wall off ground: taking one away would open at least 3 more cells to walk on. Doors and buildings do not count.
static int walls(void) {
    int base = reach_count(), found = 0;
    for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
        int o = W.o[y][x];
        if (!(o == O_OAK || o == O_PINE || o == O_BIRCH || o == O_BOULDER || o == O_STUMP || o == O_LAMP || o == O_SIGN) || is_water(W.g[y][x])) continue;
        W.o[y][x] = O_NONE;
        if (reach_count() - base - 1 >= 3) found++;
        W.o[y][x] = (uint8_t)o;
    }
    return found;
}
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 100, bad = 0; double tb = 0; int minb = 999, maxb = 0;
    for (int s = 1; s <= n; s++) {
        world_generate((uint32_t)s * 2654435761u);
        static uint8_t seen[MAP_H][MAP_W]; memset(seen, 0, sizeof seen);
        static int q[MAP_W * MAP_H]; int qh = 0, qt = 0;
        q[qt++] = (W.plaza_y + 1) * MAP_W + W.plaza_x; seen[W.plaza_y + 1][W.plaza_x] = 1;
        while (qh < qt) { int c = q[qh++], x = c % MAP_W, y = c / MAP_W; static const int dx[4] = {1,-1,0,0}, dy[4] = {0,0,1,-1};
            for (int d = 0; d < 4; d++) { int nx = x + dx[d], ny = y + dy[d]; if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H || seen[ny][nx] || !walkable(nx, ny)) continue; seen[ny][nx] = 1; q[qt++] = ny * MAP_W + nx; } }
        int doors = 0, ok = 0, stranded = 0, land = 0;
        for (int b = 0; b < W.nbld; b++) { doors++; if (seen[W.bld[b].dy][W.bld[b].dx]) ok++; }
        for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if (walkable(x, y) && x > 2 && y > 2 && x < MAP_W - 3 && y < MAP_H - 3) { land++; if (!seen[y][x]) stranded++; }
        int nb = 0; for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if (W.g[y][x] == T_BRIDGE) nb++;
        // count bridges as separate spans: cells whose bridge neighbours are not bridges to the left or above
        int spans = 0; for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if (W.g[y][x] == T_BRIDGE && !(x > 0 && W.g[y][x-1] == T_BRIDGE) && !(y > 0 && W.g[y-1][x] == T_BRIDGE)) spans++;
        tb += spans; if (spans < minb) minb = spans; if (spans > maxb) maxb = spans;
        int game = 0; for (int b = 0; b < W.nbld; b++) if (W.bld[b].kind >= 2) game++;
        if (argc > 2 && s <= 60) { int w = walls(); if (w) { bad++; printf("seed %d: %d things wall off ground\n", s, w); } }
        if (game != 2) { bad++; printf("seed %d: game houses %d\n", s, game); }
        if (ok != doors || stranded > 40 || W.nbld < NVIL) { bad++; printf("seed %d: doors reachable %d of %d, stranded cells %d of %d, buildings %d\n", s, ok, doors, stranded, land, W.nbld); }
    }
    printf("%d towns, %d with a problem, bridge spans avg %.1f min %d max %d\n", n, bad, tb / n, minb, maxb);
    return 0;
}
