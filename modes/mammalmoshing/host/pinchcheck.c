// Counts the objects that pinch a narrow way shut, in many towns. Includes the generator itself to reach its private test.
#include "../main/mm_world.c"
void *plat_alloc(size_t n) { return calloc(1, n); }
int plat_cols, plat_rows, plat_font;
int main(int argc, char **argv) {
    int n = argc > 1 ? atoi(argv[1]) : 100, total = 0, lamps = 0, trees = 0;
    for (int s = 1; s <= n; s++) {
        world_generate((uint32_t)s * 2654435761u);
        for (int y = 1; y < MAP_H - 1; y++) for (int x = 1; x < MAP_W - 1; x++) {
            int o = W.o[y][x];
            if (!blocking_obj(o) || o == O_BLD || o == O_DOOR || o == O_SHOPDOOR || is_water(W.g[y][x])) continue;
            if (pinches(x, y)) { total++; if (o == O_LAMP) lamps++; else trees++; }
        }
    }
    printf("%d towns, %d objects pinch a way shut (%d lamps, %d others)\n", n, total, lamps, trees);
    return 0;
}
