// Draws the whole town as a picture, 5 by 5 pixels a cell, for checking the generator on the Mac.
#include "../main/mm.h"
void *plat_alloc(size_t n) { return calloc(1, n); }
int plat_cols, plat_rows, plat_font;
static void px(uint8_t *img, int w, int x, int y, int r, int g, int b, int s) { for (int j = 0; j < s; j++) for (int i = 0; i < s; i++) { uint8_t *p = img + ((y * s + j) * w + x * s + i) * 3; p[0] = r; p[1] = g; p[2] = b; } }
int main(int argc, char **argv) {
    uint32_t seed = argc > 1 ? (uint32_t)strtoul(argv[1], 0, 10) : 1;
    world_generate(seed);
    int S = 6, w = MAP_W * S, h = MAP_H * S * 2;
    uint8_t *img = calloc(1, (size_t)w * h * 3);
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) {
        int r = 0, g = 0, b = 0;
        switch (W.g[y][x]) {
            case T_GRASS: r = 90; g = 170; b = 70; break; case T_FOREST: r = 50; g = 120; b = 50; break; case T_SAND: r = 225; g = 205; b = 140; break;
            case T_DIRT: r = 160; g = 120; b = 80; break; case T_STONE: r = 170; g = 170; b = 175; break; case T_SEA_SHALLOW: r = 70; g = 140; b = 220; break;
            case T_SEA: r = 30; g = 80; b = 170; break; case T_RIVER: r = 60; g = 130; b = 230; break; case T_POND: r = 90; g = 160; b = 240; break;
            case T_BRIDGE: r = 230; g = 120; b = 20; break;
        }
        switch (W.o[y][x]) {
            case O_OAK: case O_BIRCH: r = 20; g = 90; b = 20; break; case O_PINE: r = 10; g = 60; b = 30; break; case O_BUSH: r = 60; g = 140; b = 40; break;
            case O_FLOWER: r = 240; g = 90; b = 160; break; case O_ROCK: case O_BOULDER: r = 120; g = 120; b = 120; break; case O_BLD: r = 200; g = 40; b = 40; break;
            case O_DOOR: case O_SHOPDOOR: r = 255; g = 255; b = 0; break; case O_LAMP: r = 255; g = 255; b = 200; break; case O_STUMP: r = 110; g = 70; b = 40; break;
            case O_REED: g = 150; break; case O_SIGN: r = 255; g = 255; b = 255; break;
        }
        // a cell is half as wide as it is tall, so draw it twice as tall
        for (int k = 0; k < 2; k++) px(img, w, x, y * 2 + k, r, g, b, S / 1);   // rows doubled below
    }
    // px scales both ways by S, so redo with the right shape: S wide, S*2 tall
    memset(img, 0, (size_t)w * h * 3);
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) {
        int r = 0, g = 0, b = 0;
        switch (W.g[y][x]) {
            case T_GRASS: r = 90; g = 170; b = 70; break; case T_FOREST: r = 50; g = 120; b = 50; break; case T_SAND: r = 225; g = 205; b = 140; break;
            case T_DIRT: r = 160; g = 120; b = 80; break; case T_STONE: r = 170; g = 170; b = 175; break; case T_SEA_SHALLOW: r = 70; g = 140; b = 220; break;
            case T_SEA: r = 30; g = 80; b = 170; break; case T_RIVER: r = 60; g = 130; b = 230; break; case T_POND: r = 90; g = 160; b = 240; break;
            case T_BRIDGE: r = 230; g = 120; b = 20; break;
        }
        switch (W.o[y][x]) {
            case O_OAK: case O_BIRCH: r = 20; g = 90; b = 20; break; case O_PINE: r = 10; g = 60; b = 30; break; case O_BUSH: r = 60; g = 140; b = 40; break;
            case O_FLOWER: r = 240; g = 90; b = 160; break; case O_ROCK: case O_BOULDER: r = 120; g = 120; b = 120; break; case O_BLD: r = 200; g = 40; b = 40; break;
            case O_DOOR: case O_SHOPDOOR: r = 255; g = 255; b = 0; break; case O_LAMP: r = 255; g = 255; b = 200; break; case O_STUMP: r = 110; g = 70; b = 40; break;
            case O_REED: g = 150; break; case O_SIGN: r = 255; g = 255; b = 255; break;
        }
        for (int j = 0; j < S * 2; j++) for (int i = 0; i < S; i++) { uint8_t *p = img + ((y * S * 2 + j) * w + x * S + i) * 3; p[0] = r; p[1] = g; p[2] = b; }
    }
    { static uint8_t seen[MAP_H][MAP_W]; static int q[MAP_W * MAP_H]; int qh = 0, qt = 0; static const int dx[4] = {1,-1,0,0}, dy[4] = {0,0,1,-1};
      q[qt++] = (W.plaza_y + 1) * MAP_W + W.plaza_x; seen[W.plaza_y + 1][W.plaza_x] = 1;
      while (qh < qt) { int c = q[qh++], x = c % MAP_W, y = c / MAP_W; for (int d = 0; d < 4; d++) { int nx = x + dx[d], ny = y + dy[d]; if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H || seen[ny][nx] || !walkable(nx, ny)) continue; seen[ny][nx] = 1; q[qt++] = ny * MAP_W + nx; } }
      for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if (walkable(x, y) && !seen[y][x]) for (int j = 0; j < S * 2; j++) for (int i = 0; i < S; i++) { uint8_t *p = img + ((y * S * 2 + j) * w + x * S + i) * 3; p[0] = 255; p[1] = 0; p[2] = 255; } }
    printf("seed %u town %s sea side %d bridges %d buildings %d plaza %d,%d pit %d,%d\n", seed, W.town, W.sea_side, W.nbridge, W.nbld, W.plaza_x, W.plaza_y, W.pit_x, W.pit_y);
    int nb = 0; for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) if (W.g[y][x] == T_BRIDGE) nb++;
    printf("bridge cells %d\n", nb);
    FILE *f = fopen(argc > 2 ? argv[2] : "/tmp/world.ppm", "wb");
    fprintf(f, "P6\n%d %d\n255\n", w, h); fwrite(img, 1, (size_t)w * h * 3, f); fclose(f);
    return 0;
}
