// Runs the game on a computer. Three ways: shots (pictures of many situations), bot (plays by itself and checks nothing breaks),
// play (the real game in a terminal, arrows, space, enter, tab, esc).
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <termios.h>
#include <unistd.h>
#include "../main/mm.h"
#include "../main/mm_ui.h"
#include "../../../components/a11_font/include/a11_font.h"

int plat_cols = 60, plat_rows = 20, plat_font = 1;
static Cell frame[100 * 40];
static float held[256];
static char savedir[256];
static bool use_save;
void *plat_alloc(size_t n) { return calloc(1, n); }
bool plat_down(uint16_t hid) { return hid < 256 && held[hid] > 0; }
uint32_t plat_seed(void) { static uint32_t s = 0x1234567; return s += 0x9E3779B1u; }
const char *plat_save_dir(void) { return use_save ? savedir : NULL; }
void plat_set_font(int idx) {
    static const int FW[] = {6, 8, 10, 12}, FH[] = {12, 16, 18, 24};
    plat_font = idx; plat_cols = 480 / FW[idx]; plat_rows = 320 / FH[idx];
}
int plat_font_count(void) { return 4; }
static bool quit_asked;
void plat_quit(void) { quit_asked = true; }
bool plat_launch(const char *project) { (void)project; return false; }
void plat_power_off(void) {}
void plat_bright(int s) { (void)s; }
void plat_log(const char *s) { fprintf(stderr, "%s\n", s); }
void plat_present(const Cell *c) { (void)c; }

// ---------- pictures ----------
static void rgb(uint16_t c, uint8_t *o) { o[0] = (uint8_t)c_r(c); o[1] = (uint8_t)c_g(c); o[2] = (uint8_t)c_b(c); }
static void save_ppm(const char *path) {
    static const int FW[] = {6, 8, 10, 12}, FH[] = {12, 16, 18, 24};
    int fw = FW[plat_font], fh = FH[plat_font];
    int W_ = plat_cols * fw, H_ = plat_rows * fh;
    uint8_t *img = calloc(1, (size_t)W_ * H_ * 3);
    for (int r = 0; r < plat_rows; r++) for (int c = 0; c < plat_cols; c++) {
        const Cell *cell = &frame[r * plat_cols + c];
        uint16_t fg = cell->fg, bg = cell->bg;
        if (cell->at & AT_REV) { uint16_t t = fg; fg = bg; bg = t; }
        const a11_font_t *f = a11_font_get(plat_font, (cell->at & AT_BOLD) != 0);
        const uint8_t *g = a11_font_glyph(f, cell->cp ? cell->cp : ' ');
        uint8_t fc[3], bc[3]; rgb(fg, fc); rgb(bg, bc);
        for (int y = 0; y < fh; y++) for (int x = 0; x < fw; x++) {
            bool on = g && ((g[y * f->row_bytes + x / 8] >> (7 - x % 8)) & 1);
            memcpy(img + ((size_t)(r * fh + y) * W_ + c * fw + x) * 3, on ? fc : bc, 3);
        }
    }
    FILE *fp = fopen(path, "wb");
    fprintf(fp, "P6\n%d %d\n255\n", W_, H_); fwrite(img, 1, (size_t)W_ * H_ * 3, fp); fclose(fp); free(img);
}
static void shot(const char *dir, const char *name) {
    mm_render(frame);
    char p[300]; snprintf(p, sizeof p, "%s/%s.ppm", dir, name);
    save_ppm(p);
}

// ---------- stepping ----------
static void step(float dt) {
    for (int i = 0; i < 256; i++) if (held[i] > 0) held[i] -= dt;
    mm_update(dt);
}
static void run(float secs) { for (float t = 0; t < secs; t += 1.0f / 30) step(1.0f / 30); }
static void tap(uint16_t hid) { mm_key(hid, true); held[hid] = 0.05f; run(0.07f); }
static void hold(uint16_t hid, float secs) { mm_key(hid, true); held[hid] = secs; run(secs); }
static void set_time(int day, float hour, int wx) {
    SKY.day = day; SKY.hour = hour; SKY.wx = wx; SKY.wx_left = 20; SKY.wx_next = wx;
    static const float COV[WX_N] = {0.12f, 0.72f, 0.9f, 1.0f, 0.55f, 0.85f};
    SKY.cover = COV[wx]; SKY.wetness = (wx == WX_RAIN || wx == WX_SNOW) ? 0.8f : wx == WX_STORM ? 1.0f : 0;
    sky_update(0);
}
static void teleport(float x, float y) { SV.px = x; SV.py = y; }

// ---------- a bot that plays ----------
static int bot_stat[16];
static int bfs_next(int tx, int ty, int *dir) {   // first step of a shortest walk to (tx,ty), -1 if none
    static int dist[MAP_H][MAP_W]; static int q[MAP_W * MAP_H]; static const int DX[4] = {1, -1, 0, 0}, DY[4] = {0, 0, 1, -1};
    for (int y = 0; y < MAP_H; y++) for (int x = 0; x < MAP_W; x++) dist[y][x] = -1;
    int qh = 0, qt = 0; q[qt++] = ty * MAP_W + tx; dist[ty][tx] = 0;
    int sx = (int)SV.px, sy = (int)SV.py;
    while (qh < qt) {
        int c = q[qh++], x = c % MAP_W, y = c / MAP_W;
        if (x == sx && y == sy) break;
        for (int d = 0; d < 4; d++) { int nx = x + DX[d], ny = y + DY[d]; if (nx < 0 || ny < 0 || nx >= MAP_W || ny >= MAP_H || dist[ny][nx] >= 0) continue; if (!walkable(nx, ny) && !(nx == sx && ny == sy)) continue; dist[ny][nx] = dist[y][x] + 1; q[qt++] = ny * MAP_W + nx; }
    }
    if (dist[sy][sx] < 0) return -1;
    for (int d = 0; d < 4; d++) { int nx = sx + DX[d], ny = sy + DY[d]; if (nx >= 0 && ny >= 0 && nx < MAP_W && ny < MAP_H && dist[ny][nx] == dist[sy][sx] - 1) { *dir = d; return 0; } }
    return -1;
}
static void check_invariants(void) {
    if (state == ST_TITLE) return;
    if (!walkable((int)SV.px, (int)SV.py)) { fprintf(stderr, "player is standing somewhere blocked at %d,%d\n", (int)SV.px, (int)SV.py); exit(1); }
    if (bag_total() > bag_cap()) { fprintf(stderr, "bag over capacity\n"); exit(1); }
    for (int i = 0; i < NCRIT; i++) if (CR[i].alive && (CR[i].x < -1 || CR[i].y < -1 || CR[i].x > MAP_W || CR[i].y > MAP_H)) { fprintf(stderr, "creature out of the map\n"); exit(1); }
}
static float bot_t, bot_end;
static void frame_step(void) { step(1.0f / 30); bot_t += 1.0f / 30; mm_render(frame); check_invariants(); bot_stat[1]++; }
static bool nav_to(int tx, int ty, float limit) {
    static const uint16_t K[4] = {K_RIGHT, K_LEFT, K_DOWN, K_UP};
    float t0 = bot_t;
    while (bot_t < bot_end && bot_t - t0 < limit) {
        if ((int)SV.px == tx && (int)SV.py == ty) return true;
        if (state != ST_PLAY) { mm_key(K_ESC, true); frame_step(); continue; }
        int d;
        if (bfs_next(tx, ty, &d) < 0) return false;
        int ox = (int)SV.px, oy = (int)SV.py;
        mm_key(K[d], true); held[K[d]] = 0.4f;
        for (int i = 0; i < 40 && (int)SV.px == ox && (int)SV.py == oy; i++) frame_step();
        held[K[d]] = 0;
        if ((int)SV.px == ox && (int)SV.py == oy) { for (int i = 0; i < 10; i++) frame_step(); }   // something is in the way, a villager maybe
    }
    return (int)SV.px == tx && (int)SV.py == ty;
}
static void wait_secs(float s) { float t0 = bot_t; while (bot_t < bot_end && bot_t - t0 < s) frame_step(); }
static void bot_tap(uint16_t k) { mm_key(k, true); held[k] = 0.05f; for (int i = 0; i < 3; i++) frame_step(); }
static void end_dialogs(void) { for (int i = 0; i < 40 && state == ST_DIALOG; i++) { bot_tap(K_SPACE); wait_secs(0.2f); } }
static void face(int d) { static const uint16_t K[4] = {K_RIGHT, K_LEFT, K_DOWN, K_UP}; bot_tap(K[d]); }
static void bot_talk_mole(void) {
    Vil *m = &VIL[0];
    for (int tries = 0; tries < 6 && state == ST_PLAY && !SV.has_shovel; tries++) {
        if (nav_to((int)m->x - 1, (int)m->y, 20)) { face(0); bot_tap(K_SPACE); end_dialogs(); bot_stat[2]++; }
        wait_secs(0.5f);
    }
}
static void bot_dig(int n) {
    if (!SV.has_shovel) return;
    int done = 0;
    for (int i = 0; i < glint_count() && done < n && bot_t < bot_end; i++) {
        int gx, gy; glint_pos(i, &gx, &gy);
        if (gx < 0 || !glint_here(gx, gy)) continue;
        if (!nav_to(gx - 1, gy, 40)) continue;
        bot_tap(K_1 + 2); face(0); bot_tap(K_SPACE); wait_secs(0.9f); end_dialogs(); done++; bot_stat[3]++;
    }
}
static void bot_fish(int n) {
    int fx = -1, fy = -1, best = 1 << 30;
    for (int y = 3; y < MAP_H - 3; y++) for (int x = 3; x < MAP_W - 3; x++) if (walkable(x, y) && is_water(W.g[y][x + 1]) && W.g[y][x + 1] != T_SEA) { int d = abs(x - (int)SV.px) + abs(y - (int)SV.py); if (d < best) { best = d; fx = x; fy = y; } }
    if (fx < 0 || !nav_to(fx, fy, 60)) return;
    bot_tap(K_1 + 1); face(0);
    for (int k = 0; k < n && bot_t < bot_end; k++) {
        bot_tap(K_SPACE);
        float t0 = bot_t;
        while (bot_t < bot_end && bot_t - t0 < 40 && FS.st != FS_NONE && state == ST_PLAY) {
            if (FS.st == FS_BITE) bot_tap(K_SPACE);
            if (FS.st == FS_FIGHT) held[K_SPACE] = (FS.phase == 0 || (FS.phase == 1 && FS.tension < 60)) ? 0.1f : 0;
            frame_step();
        }
        held[K_SPACE] = 0; end_dialogs(); bot_stat[4]++;
        wait_secs(0.5f);
        if (bag_total() >= bag_cap()) break;
    }
}
static void bot_net(int n) {
    bot_tap(K_1);
    for (int k = 0; k < n && bot_t < bot_end; k++) {
        int best = -1, bd = 1 << 30;
        for (int i = 0; i < NCRIT; i++) if (CR[i].alive && !CR[i].air && SP[CR[i].kind].mv != M_SWIM) { int d = abs((int)CR[i].x - (int)SV.px) + abs((int)CR[i].y - (int)SV.py); if (d < bd) { bd = d; best = i; } }
        if (best < 0) { wait_secs(2); continue; }
        int tx = (int)CR[best].x - 1, ty = (int)CR[best].y;
        if (!walkable(tx, ty)) continue;
        nav_to(tx, ty, 25);
        face(0); bot_tap(K_SPACE); wait_secs(0.6f); end_dialogs(); bot_stat[5]++;
    }
}
static void bot_shop(void) {
    if (isle_theme >= 0) return;
    Vil *sk = &VIL[1];
    if (sk->state == 0) return;
    if (!nav_to((int)sk->x, (int)sk->y + 1, 80)) return;
    face(3); bot_tap(K_SPACE); wait_secs(0.3f); end_dialogs();
    if (state == ST_SHOP) { bot_tap('s' - 'a' + 4); bot_tap('u' - 'a' + 4); bot_tap('u' - 'a' + 4); bot_tap('w' - 'a' + 4); bot_tap(K_ESC); bot_stat[6]++; }
}
// stands on the beach, faces the boat and presses Space
static bool bot_boat(void) {
    if (W.boat_x < 0) return false;
    if (!nav_to(W.dock_x, W.dock_y, 90)) return false;
    int d = W.boat_x > W.dock_x ? 0 : W.boat_x < W.dock_x ? 1 : W.boat_y > W.dock_y ? 2 : 3;
    for (int i = 0; i < 10 && SV.face != d; i++) { face(d); wait_secs(0.2f); }
    bot_tap(K_SPACE);
    return state == ST_MENU;
}
static int isle_caught[8], isle_ex[8];
static void bot_isle(int pick) {
    if (isle_theme >= 0) return;
    if (!bot_boat()) return;
    bot_tap((uint16_t)(K_1 + pick)); wait_secs(3.0f);
    if (isle_theme < 0) return;
    bot_stat[7]++;
    int t = isle_theme, before = bag_total();
    bot_tap(K_1 + 2);
    bot_dig(12); bot_net(3); bot_fish(2);
    isle_caught[t] += bag_total() - before;
    for (int i = 0; i < NSP; i++) if (SV.bag[i] && SP[i].price >= 1500 && SP[i].rar >= 4) isle_ex[t] += SV.bag[i];
    if (bot_boat()) { bot_tap('h' - 'a' + 4); wait_secs(3.0f); }
}
static void bot_chaos(float secs) {
    float t0 = bot_t;
    while (bot_t < bot_end && bot_t - t0 < secs) {
        int r = rand() % 100;
        static const uint16_t K[4] = {K_RIGHT, K_LEFT, K_DOWN, K_UP};
        if (state == ST_PLAY) {
            if (r < 40) { uint16_t k = K[rand() % 4]; mm_key(k, true); held[k] = 0.1f + (rand() % 6) * 0.1f; for (int i = 0; i < 8; i++) frame_step(); }
            else if (r < 60) bot_tap(K_SPACE);
            else if (r < 70) bot_tap(K_TAB);
            else if (r < 78) bot_tap(K_1 + rand() % 3);
            else if (r < 80) bot_tap('x' - 'a' + 4);
            else if (r < 82) bot_tap(K_ESC);
            else if (r < 85) bot_tap('b' - 'a' + 4);
            else if (r < 88) bot_tap('g' - 'a' + 4);
            else if (r < 91) bot_tap('e' - 'a' + 4);
            else if (r < 94) { held[K_LSHIFT] = 0.5f; }
            else { mm_key(K_SPACE, true); held[K_SPACE] = 1.0f + (rand() % 20) * 0.1f; for (int i = 0; i < 30; i++) frame_step(); }
        } else {
            int r2 = rand() % 8;
            uint16_t k = r2 < 2 ? K_DOWN : r2 < 3 ? K_UP : r2 < 4 ? K_LEFT : r2 < 5 ? K_RIGHT : r2 < 6 ? K_ENTER : K_ESC;
            if (state == ST_TITLE) k = K_ENTER;
            if (state == ST_CONFIRM) k = K_ESC;
            if (state == ST_SHOP && r2 == 7) k = (uint16_t)('s' - 'a' + 4);
            bot_tap(k);
        }
        if (quit_asked) { quit_asked = false; if (state == ST_TITLE) { bot_tap(K_ENTER); } }
        frame_step();
    }
}
static void bot_play(float secs, unsigned seed) {
    srand(seed);
    bot_end = secs; bot_t = 0;
    while (bot_t < bot_end) {
        if (state != ST_PLAY) { bot_chaos(3); continue; }
        int r = rand() % 10;
        if (!SV.has_shovel) bot_talk_mole();
        else if (r < 2) bot_dig(2 + rand() % 3);
        else if (r < 4) bot_fish(1 + rand() % 3);
        else if (r < 6) bot_net(2 + rand() % 3);
        else if (r < 8) bot_shop();
        else if (r == 8) bot_isle(rand() % 3);
        else bot_chaos(8 + rand() % 20);
        if (bag_total() >= bag_cap() - 1) bot_shop();
    }
}

static void print_stats(void) {
    int bugs = 0, others = 0, el = 0;
    for (int i = 0; i < NITEMS; i++) if (SV.seen[i]) { if (i >= NSP_MAX) el++; else others++; }
    (void)bugs;
    printf("talks %d, digs %d, fishing %d, nets %d, shop %d. played %d frames, species found %d, elements found %d, acorns %d, caught total %d, bag %d/%d, day %d %02d:%02d\n", bot_stat[2], bot_stat[3], bot_stat[4], bot_stat[5], bot_stat[6], bot_stat[1], others, el, SV.money, SV.caught_total, bag_total(), bag_cap(), SKY.day, (int)SKY.hour, (int)((SKY.hour - (int)SKY.hour) * 60));
}

// ---------- the terminal game ----------
static struct termios oldt;
static void restore_term(void) { tcsetattr(0, TCSANOW, &oldt); printf("\x1b[0m\x1b[?25h\x1b[?1049l"); fflush(stdout); }
static void ansi_present(void) {
    static char out[200000]; int n = 0;
    n += snprintf(out + n, sizeof out - n, "\x1b[H");
    uint16_t lf = 0xFFFF, lb = 0xFFFF;
    for (int r = 0; r < plat_rows; r++) {
        for (int c = 0; c < plat_cols; c++) {
            const Cell *cell = &frame[r * plat_cols + c];
            uint16_t fg = cell->fg, bg = cell->bg;
            if (cell->at & AT_REV) { uint16_t t = fg; fg = bg; bg = t; }
            if (fg != lf) { n += snprintf(out + n, sizeof out - n, "\x1b[38;2;%d;%d;%dm", c_r(fg), c_g(fg), c_b(fg)); lf = fg; }
            if (bg != lb) { n += snprintf(out + n, sizeof out - n, "\x1b[48;2;%d;%d;%dm", c_r(bg), c_g(bg), c_b(bg)); lb = bg; }
            uint16_t cp = cell->cp ? cell->cp : ' ';
            if (cp < 0x80) out[n++] = (char)cp;
            else if (cp < 0x800) { out[n++] = (char)(0xC0 | (cp >> 6)); out[n++] = (char)(0x80 | (cp & 63)); }
            else { out[n++] = (char)(0xE0 | (cp >> 12)); out[n++] = (char)(0x80 | ((cp >> 6) & 63)); out[n++] = (char)(0x80 | (cp & 63)); }
        }
        n += snprintf(out + n, sizeof out - n, "\x1b[0m\r\n"); lf = lb = 0xFFFF;
    }
    fwrite(out, 1, (size_t)n, stdout); fflush(stdout);
}
static void play_terminal(void) {
    tcgetattr(0, &oldt); atexit(restore_term);
    struct termios t = oldt; t.c_lflag &= ~(ICANON | ECHO); t.c_cc[VMIN] = 0; t.c_cc[VTIME] = 0; tcsetattr(0, TCSANOW, &t);
    printf("\x1b[?1049h\x1b[?25l"); fflush(stdout);
    plat_set_font(0);   // 80 by 26
    mm_init();
    struct timeval a, b; gettimeofday(&a, NULL);
    for (;;) {
        unsigned char buf[16]; ssize_t n = read(0, buf, sizeof buf);
        for (ssize_t i = 0; i < n; i++) {
            unsigned char ch = buf[i]; uint16_t hid = 0;
            if (ch == 27) { if (i + 2 < n && buf[i + 1] == '[') { char d = (char)buf[i + 2]; hid = d == 'A' ? K_UP : d == 'B' ? K_DOWN : d == 'C' ? K_RIGHT : d == 'D' ? K_LEFT : 0; i += 2; } else hid = K_ESC; }
            else if (ch == ' ') hid = K_SPACE; else if (ch == '\r' || ch == '\n') hid = K_ENTER; else if (ch == '\t') hid = K_TAB; else if (ch == 127) hid = K_BKSP;
            else if (ch >= 'a' && ch <= 'z') hid = (uint16_t)(4 + ch - 'a'); else if (ch >= 'A' && ch <= 'Z') { hid = (uint16_t)(4 + ch - 'A'); held[K_LSHIFT] = 0.3f; }
            else if (ch >= '1' && ch <= '9') hid = (uint16_t)(30 + ch - '1'); else if (ch == 3) return;
            if (hid) { held[hid] = 0.16f; mm_key(hid, true); }
        }
        gettimeofday(&b, NULL);
        float dt = (b.tv_sec - a.tv_sec) + (b.tv_usec - a.tv_usec) / 1e6f; a = b;
        step(dt > 0.1f ? 0.1f : dt);
        mm_render(frame); ansi_present();
        if (quit_asked) return;
        usleep(25000);
    }
}

int main(int argc, char **argv) {
    const char *mode = argc > 1 ? argv[1] : "shots";
    const char *dir = argc > 2 ? argv[2] : "/tmp/mmtest";
    snprintf(savedir, sizeof savedir, "%s/saves", dir);
    mkdir(dir, 0777);
    if (!strcmp(mode, "play")) { snprintf(savedir, sizeof savedir, "%s/.mammalmoshing", getenv("HOME")); use_save = true; play_terminal(); return 0; }
    if (!strcmp(mode, "bot")) {
        float secs = argc > 3 ? (float)atof(argv[3]) : 600;
        unsigned seed = argc > 4 ? (unsigned)atoi(argv[4]) : 1;
        use_save = true; plat_set_font(seed % 3);
        mm_init(); run(0.2f);
        new_game(0);
        if (argc > 5) { set_time(atoi(argv[5]), 6.0f, WX_CLEAR); run(0.5f); }
        bot_play(secs, seed);
        print_stats();
        mm_flush();
        // load it back and compare
        Save before = SV; mm_init(); load_game(0);
        if (memcmp(before.bag, SV.bag, sizeof SV.bag) || before.money != SV.money || before.seed != SV.seed || before.magic != SV.magic || before.stretch != SV.stretch) { fprintf(stderr, "SAVE MISMATCH\n"); return 1; }
        printf("save and load agree\n");
        return 0;
    }
    if (!strcmp(mode, "houses")) {   // the two game houses: roofs over the sky, the door question, and what happens when the program is not installed
        plat_set_font(argc > 3 ? atoi(argv[3]) : 1); mm_init(); run(0.2f);
        new_game(-1); set_time(0, argc > 4 ? (float)atof(argv[4]) : 12.0f, WX_CLEAR); run(0.3f);
        for (int b = 0; b < W.nbld; b++) {
            if (W.bld[b].kind < 2) continue;
            const Building *bd = &W.bld[b];
            SV.px = (float)(bd->x + 3); SV.py = (float)(bd->y + 2 + view_rows / 2); SV.face = 3; run(0.2f);
            char nm[40]; snprintf(nm, sizeof nm, "house%d_roof_in_sky", bd->kind); shot(dir, nm);
            SV.px = (float)bd->dx; SV.py = (float)bd->dy; SV.face = 3; run(0.2f);
            snprintf(nm, sizeof nm, "house%d_door", bd->kind); shot(dir, nm);
            bot_tap(K_SPACE); run(0.2f);
            snprintf(nm, sizeof nm, "house%d_ask", bd->kind); shot(dir, nm);
            bot_tap(K_ENTER); run(0.2f);
            snprintf(nm, sizeof nm, "house%d_after", bd->kind); shot(dir, nm);
            printf("kind %d state %d\n", bd->kind, (int)state);
        }
        return 0;
    }
    if (!strcmp(mode, "isle")) {
        use_save = true; plat_set_font(1); mm_init(); run(0.2f);
        new_game(0); SV.has_shovel = true; SV.money = 30000; bot_end = 1e9f; bot_t = 0;
        srand(5);
        run(20); printf("shopkeeper state %d at %.0f,%.0f, hour %.1f\n", VIL[1].state, VIL[1].x, VIL[1].y, SKY.hour);
        // buy the Magic Bag at the shop, stretch it, check the size
        bot_shop();
        printf("magic %d, bag holds %d\n", SV.magic, bag_cap());
        if (!SV.magic) { fprintf(stderr, "the Magic Bag was not bought\n"); return 1; }
        int c1 = bag_cap(); bag_stretch_next(); int c2 = bag_cap(); bag_stretch_next(); int c4 = bag_cap(); bag_stretch_next();
        printf("sizes %d %d %d then %d\n", c1, c2, c4, bag_cap());
        if (c2 != 2 * c1 || c4 != 4 * c1 || bag_cap() != c1) { fprintf(stderr, "stretch sizes are wrong\n"); return 1; }
        for (int round = 0; round < 10; round++) {
            Save keep = SV;
            World homew = W;
            if (!bot_boat()) { fprintf(stderr, "no boat menu in round %d, boat %d,%d dock %d,%d player %.0f,%.0f state %d face %d front obj %d\n", round, W.boat_x, W.boat_y, W.dock_x, W.dock_y, SV.px, SV.py, state, SV.face, W.o[W.boat_y][W.boat_x]); return 1; }
            bot_tap((uint16_t)(K_1 + round % 3)); if (round == 0) { wait_secs(1.0f); shot(dir, "sail"); } wait_secs(3.0f);
            if (isle_theme < 0) { fprintf(stderr, "did not arrive\n"); return 1; }
            printf("round %d: %s, a %s island, boat %d,%d dock %d,%d\n", round, isle_name, isle_kind(isle_theme), W.boat_x, W.boat_y, W.dock_x, W.dock_y);
            if (W.boat_x < 0 || (int)SV.px != W.dock_x || (int)SV.py != W.dock_y) { fprintf(stderr, "not on the dock\n"); return 1; }
            char nm[40]; snprintf(nm, sizeof nm, "island%d", round); set_time(SKY.day, round % 2 ? 10.5f : 22.0f, WX_CLEAR); run(0.3f); MSG_T = 0; shot(dir, nm);
            int gl = 0; for (int i = 0; i < glint_count(); i++) { int gx, gy; glint_pos(i, &gx, &gy); if (gx >= 0) gl++; }
            printf("  glints %d\n", gl);
            int before = bag_total();
            bot_tap(K_1 + 2); bot_dig(12); bot_net(3); bot_fish(2);
            printf("  found %d things, bag %d of %d\n", bag_total() - before, bag_total(), bag_cap());
            // a save while away keeps the spot on the home beach
            mm_flush(); { Save away = SV; save_read(0); if ((int)SV.px != homew.dock_x || (int)SV.py != homew.dock_y) { fprintf(stderr, "the save kept the island spot, %d,%d\n", (int)SV.px, (int)SV.py); return 1; } SV = away; }
            if (!bot_boat()) { fprintf(stderr, "no way home in round %d\n", round); return 1; }
            bot_tap('h' - 'a' + 4); wait_secs(3.0f);
            if (isle_theme >= 0 || memcmp(&homew.g, &W.g, sizeof W.g)) { fprintf(stderr, "home is not the same after round %d\n", round); return 1; }
            if (memcmp(keep.holes, SV.holes, sizeof SV.holes) && SV.nholes != keep.nholes) { fprintf(stderr, "home holes changed\n"); return 1; }
            bot_tap(K_ESC);   // shows the top and bottom
            printf("  home again at %d,%d, %d acorns\n", (int)SV.px, (int)SV.py, SV.money);
        }
        // the exclusives never turn up at home
        int bad = 0; for (int i = 0; i < 6000; i++) { run(0.1f); for (int k = 0; k < NCRIT; k++) if (CR[k].alive && SP[CR[k].kind].price >= 1500 && SP[CR[k].kind].rar >= 4 && CR[k].kind >= NSP - 10) bad++; if (i > 300) break; }
        printf("island creatures seen at home: %d\n", bad);
        if (bad) return 1;
        mm_flush(); Save before2 = SV; mm_init(); load_game(0);
        if (before2.magic != SV.magic || before2.stretch != SV.stretch || memcmp(before2.bag, SV.bag, sizeof SV.bag)) { fprintf(stderr, "SAVE MISMATCH\n"); return 1; }
        printf("isle test passed, magic %d stretch %d\n", SV.magic, SV.stretch);
        return 0;
    }
    if (!strcmp(mode, "nettest")) {
        use_save = false; plat_set_font(1); mm_init(); new_game(-1);
        bool sneak = argc > 3 && atoi(argv[3]);
        bot_end = 1e9f; bot_t = 0;
        int tries[C_NCAT] = {0}, hits[C_NCAT] = {0};
        for (int round = 0; round < 60; round++) {
            set_time(2, 9.0f + (round % 12), WX_CLEAR);
            int cx = 20 + (round * 37) % 90, cy = 10 + (round * 17) % 40;
            for (int tt = 0; tt < 20 && !walkable(cx, cy); tt++) { cx++; cy++; }
            if (!walkable(cx, cy)) continue;
            SV.px = (float)cx; SV.py = (float)cy; SV.tool = TOOL_NET;
            for (int i = 0; i < NCRIT; i++) CR[i].alive = false;
            for (int i = 0; i < 60; i++) frame_step();
            for (int k = 0; k < 3; k++) {
                int best = -1, bd = 1 << 30;
                for (int i = 0; i < NCRIT; i++) if (CR[i].alive && !CR[i].air && SP[CR[i].kind].mv != M_SWIM && SP[CR[i].kind].cat != C_BIRD) { int d = abs((int)CR[i].x - (int)SV.px) + abs((int)CR[i].y - (int)SV.py); if (d < bd && d < 30) { bd = d; best = i; } }
                if (best < 0) break;
                int kind = CR[best].kind;
                int bag0 = bag_total();
                held[K_LSHIFT] = sneak ? 1000 : 0;
                int tx = (int)CR[best].x - 4, ty = (int)CR[best].y;
                if (!walkable(tx, ty)) { CR[best].alive = false; continue; }
                nav_to(tx, ty, 20);
                // swing at whatever is still there
                face(0); bot_tap(K_SPACE); wait_secs(0.6f); end_dialogs();
                tries[SP[kind].cat]++; if (bag_total() > bag0) hits[SP[kind].cat]++;
                for (int i = 0; i < NITEMS; i++) SV.bag[i] = 0;
            }
        }
        printf("%s walking: ", sneak ? "tiptoe" : "normal");
        static const char *CN[] = {"bugs", "reptiles", "amphibians", "mammals", "birds", "water"};
        for (int c = 0; c < C_BIRD; c++) printf("%s %d of %d  ", CN[c], hits[c], tries[c]);
        printf("\n");
        return 0;
    }
    if (!strcmp(mode, "alarm")) {
        use_save = false; plat_set_font(1); mm_init(); new_game(-1);
        bot_end = 1e9f; bot_t = 0;
        // an open stretch of grass: find 14 walkable cells in a row
        int ax = -1, ay = -1;
        for (int y = 5; y < MAP_H - 5 && ax < 0; y++) for (int x = 5; x < MAP_W - 20; x++) { bool ok = true; for (int k = 0; k < 16; k++) if (!walkable(x + k, y) || W.g[y][x + k] != T_GRASS) ok = false; if (ok) { ax = x; ay = y; break; } }
        printf("arena at %d,%d\n", ax, ay);
        const char *names[] = {"Field Cricket", "Garter Snake", "Green Frog", "Chipmunk", "Cottontail", "Honey Bee", "American Crow"};
        for (unsigned n = 0; n < sizeof names / sizeof names[0]; n++) {
            int sp = -1; for (int i = 0; i < NSP; i++) if (!strcmp(SP[i].name, names[n])) sp = i;
            for (int sn = 0; sn < 2; sn++) {
                set_time(2, 12.0f, WX_CLEAR);
                for (int i = 0; i < NCRIT; i++) CR[i].alive = false;
                memset(&CR[0], 0, sizeof CR[0]); CR[0].alive = true; CR[0].kind = (uint8_t)sp; CR[0].x = (float)(ax + 14); CR[0].y = (float)ay; CR[0].tx = CR[0].x; CR[0].ty = CR[0].y; CR[0].timer = 999;
                SV.px = (float)ax; SV.py = (float)ay; SV.face = 0; SV.tool = TOOL_NET;
                held[K_LSHIFT] = sn ? 1000 : 0;
                int dist_alert = -1;
                for (int i = 0; i < 400 && dist_alert < 0; i++) {
                    mm_key(K_RIGHT, true); held[K_RIGHT] = 0.3f;
                    if (SV.px + 1 >= CR[0].x) held[K_RIGHT] = 0;
                    frame_step();
                    if (CR[0].state == 5 || CR[0].state == 2 || CR[0].state == 3) dist_alert = (int)(CR[0].x - SV.px);
                }
                printf("%-14s skit %d, %-6s alarm when %d cells away (net reaches 4)\n", names[n], SP[sp].skit, sn ? "tiptoe" : "normal", dist_alert);
            }
        }
        return 0;
    }
    if (!strcmp(mode, "census")) {
        use_save = false; plat_set_font(1); mm_init(); new_game(-1);
        // which creatures are around at each hour of a summer day, sampled over many fresh populations
        static const float HRS[] = {3, 6.5f, 10, 14, 18.5f, 21, 23.5f};
        for (int season = 0; season < 4; season++) {
            printf("== %s\n", SEASON_NAME[season]);
            for (unsigned hi = 0; hi < sizeof HRS / sizeof HRS[0]; hi++) {
                int cnt[C_NCAT] = {0}, total = 0; int kinds[NSP_MAX] = {0};
                for (int rep = 0; rep < 12; rep++) {
                    set_time(season * SEASON_DAYS + 3 + rep % 3, HRS[hi], rep % 4 == 0 ? WX_RAIN : WX_CLEAR);
                    SV.px = (float)(20 + rep * 7 % 80); SV.py = (float)(10 + rep * 11 % 40);
                    if (!walkable((int)SV.px, (int)SV.py)) { SV.px = (float)W.plaza_x; SV.py = (float)W.plaza_y + 1; }
                    for (int i = 0; i < NCRIT; i++) CR[i].alive = false;
                    for (int i = 0; i < 40; i++) { SV.px += 0; step(0.4f); }
                    for (int i = 0; i < NCRIT; i++) if (CR[i].alive) { cnt[SP[CR[i].kind].cat]++; total++; kinds[CR[i].kind]++; }
                }
                int nk = 0; for (int i = 0; i < NSP; i++) if (kinds[i]) nk++;
                printf("  %4.1fh: %3d creatures over 12 samples (bug %d rept %d amph %d mam %d bird %d water %d), %d different kinds\n", HRS[hi], total, cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5], nk);
            }
        }
        return 0;
    }
    if (!strcmp(mode, "villagers")) {
        use_save = false; plat_set_font(1); mm_init(); new_game(-1);
        for (int i = 0; i < vil_count(); i++) printf("%d: %s the %s, %s, likes %s, house %d, awake %.1f to %.1f%s\n", i, VIL[i].name, VSP[VIL[i].species].name, PERS_NAME[VIL[i].pers], TOPICS[VIL[i].topic], VIL[i].house, VIL[i].wake, VIL[i].sleep, VIL[i].night ? " (night owl)" : "");
        for (float h = 5; h < 30; h += 1.5f) {
            float hh = fmodf(h, 24.0f);
            set_time(1, hh, WX_CLEAR); run(25);
            int out = 0, inside = 0; for (int i = 0; i < vil_count(); i++) { if (VIL[i].state) out++; else inside++; }
            int lit = 0; for (int b = 0; b < W.nbld; b++) if (house_lit(b)) lit++;
            printf("%4.1fh: %d out, %d inside, %d windows lit\n", hh, out, inside, lit);
        }
        return 0;
    }
    if (!strcmp(mode, "pit")) {
        use_save = false; plat_set_font(1); mm_init(); new_game(-1);
        set_time(2, 22.5f, WX_CLEAR); SV.px = (float)W.pit_x - 12; SV.py = (float)W.pit_y; if (!walkable((int)SV.px, (int)SV.py)) printf("(start not walkable)\n");
        run(8); int n = 0; for (int i = 0; i < NCRIT; i++) if (CR[i].alive && CR[i].flag == 1) n++;
        printf("moshers at the pit after 8 s: %d, pit at %d,%d, player %d,%d\n", n, W.pit_x, W.pit_y, (int)SV.px, (int)SV.py);
        shot(dir, "pit");
        return 0;
    }
    if (!strcmp(mode, "dig")) {
        use_save = false; plat_set_font(1); mm_init(); new_game(-1);
        SV.has_shovel = true; SV.tool = TOOL_SHOVEL; set_time(1, 10.0f, WX_CLEAR); run(0.2f);
        int gotel = 0, tried = 0;
        for (int day = 0; day < 3; day++) {
            for (int i = 0; i < glint_count(); i++) {
                int gx, gy; glint_pos(i, &gx, &gy);
                if (gx < 0) continue;
                for (int k = 0; k < NITEMS; k++) SV.bag[k] = 0;
                SV.px = (float)(gx - 1); SV.py = (float)gy; SV.face = 0;
                if (!walkable(gx - 1, gy)) { SV.px = (float)(gx + 1); SV.face = 1; if (!walkable(gx + 1, gy)) continue; }
                tried++; tap(K_SPACE); run(1.0f);
                while (state == ST_DIALOG) { tap(K_SPACE); run(0.3f); }
                for (int z = 0; z < 118; z++) if (SV.bag[el_item(z + 1)]) gotel++;
                run(0.7f);
            }
            set_time(SKY.day + 1, 6.5f, WX_CLEAR); run(0.5f);
        }
        printf("glints dug %d, elements found %d (should be equal), distinct elements seen so far %d\n", tried, gotel, ({ int n = 0; for (int z = 1; z <= 118; z++) if (SV.seen[el_item(z)]) n++; n; }));
        return 0;
    }
    if (!strcmp(mode, "fish")) {
        use_save = false; plat_set_font(1); mm_init(); new_game(-1);
        set_time(1, 12.0f, WX_CLEAR);
        int fx = -1, fy = -1;
        for (int y = 3; y < MAP_H - 3 && fx < 0; y++) for (int x = 3; x < MAP_W - 3; x++) if (walkable(x, y) && W.g[y][x + 1] == T_RIVER && W.g[y][x + 2] == T_RIVER) { fx = x; fy = y; break; }
        printf("shore at %d,%d\n", fx, fy);
        int wins = 0, snaps = 0, escapes = 0, missed = 0, nobite = 0;
        for (int trial = 0; trial < 40; trial++) {
            while (FS.st != FS_NONE) { tap(K_ESC); } run(0.5f);
            SV.px = (float)fx; SV.py = (float)fy; SV.face = 0; SV.tool = TOOL_ROD; for (int i = 0; i < NITEMS; i++) SV.bag[i] = 0; MSG[0] = 0;
            tap(K_SPACE);
            float t = 0; int last = -1; float tbite = -1;
            while (t < 40 && state == ST_PLAY) {
                if (FS.st != last) { last = FS.st; if (FS.st == FS_BITE) tbite = t; }
                if (FS.st == FS_BITE && t - tbite > 0.25f) { tap(K_SPACE); }
                if (FS.st == FS_FIGHT) held[K_SPACE] = (FS.phase == 0 || (FS.phase == 1 && FS.tension < 60)) ? 0.1f : 0;
                step(1.0f / 30); t += 1.0f / 30;
                if (getenv("FISHDBG") && trial == 4 && ((int)(t * 30) % 60 == 0)) printf("  t=%.1f st=%d fish=%d wait=%.2f ft=%.1f tens=%.0f prog=%.0f phase=%d\n", t, FS.st, FS.fish, FS.wait, FS.t, FS.tension, FS.progress, FS.phase);
                if (FS.st == FS_NONE) break;
            }
            int sp = -1; for (int i = 0; i < NITEMS; i++) if (SV.bag[i]) sp = i;
            if (sp >= 0) { wins++; printf("trial %2d: caught %-16s in %.1fs\n", trial, SP[sp].name, t); }
            else printf("trial %2d: no catch after %.1fs, message: %s\n", trial, t, MSG), (tbite < 0 ? nobite++ : 0);
            run(1);
        }
        printf("wins %d of 40, no bite %d\n", wins, nobite);
        return 0;
    }
    // pictures
    use_save = false;
    plat_set_font(argc > 3 ? atoi(argv[3]) : 1);
    mm_init();
    set_time(0, 17.2f, WX_CLEAR); run(1);
    shot(dir, "title");
    set_time(0, 6.0f, WX_CLEAR); run(0.1f); shot(dir, "title_dawn");
    new_game(-1);

    MSG_T = 0;
    static const struct { const char *n; int day; float h; int wx; } SC[] = {
        {"a_dawn", 0, 6.3f, WX_CLEAR}, {"b_morning", 0, 9.5f, WX_CLEAR}, {"c_noon", 0, 12.5f, WX_CLEAR}, {"d_golden", 0, 17.4f, WX_CLEAR}, {"e_dusk", 0, 18.9f, WX_CLEAR},
        {"f_night", 0, 22.0f, WX_CLEAR}, {"g_fullmoon", 3, 23.0f, WX_CLEAR}, {"h_rain", 0, 13.0f, WX_RAIN}, {"i_storm", 0, 19.5f, WX_STORM}, {"j_fog", 0, 8.0f, WX_FOG},
        {"k_summer", 14, 12.0f, WX_CLEAR}, {"l_autumn", 27, 15.0f, WX_CLOUDY}, {"m_winter", 40, 12.0f, WX_SNOW}, {"n_winter_night", 40, 21.0f, WX_CLEAR},
    };
    for (unsigned i = 0; i < sizeof SC / sizeof SC[0]; i++) {
        set_time(SC[i].day, SC[i].h, SC[i].wx);
        SKY.rainbow = 0; run(0.3f); MSG_T = 0; shot(dir, SC[i].n);
    }
    // ---- screens and tools ----
    set_time(1, 10.5f, WX_CLEAR); run(0.2f);
    for (int i = 0; i < 40; i++) step(0.05f);
    { Vil *m = &VIL[0]; teleport(m->x - 1, m->y); SV.face = 0; run(0.1f); tap(K_SPACE); run(0.6f); shot(dir, "s1_dialog"); tap(K_SPACE); tap(K_SPACE); run(1.5f); shot(dir, "s2_dialog_shovel"); while (state == ST_DIALOG) { tap(K_SPACE); run(2); } }
    for (int i = 0; i < NSP; i += 5) { SV.bag[i] = 1 + i % 3; SV.seen[i] = 1; }
    SV.bag[el_item(79)] = 1; SV.seen[el_item(79)] = 1; SV.bag[el_item(8)] = 2; SV.seen[el_item(8)] = 1; SV.seen[el_item(26)] = 1; SV.seen[el_item(1)] = 1; SV.seen[el_item(92)] = 1;
    SV.money = 1240;
    tap('b' - 'a' + 4); run(0.1f); shot(dir, "s3_bag"); tap(K_ESC);
    { Vil *sk = &VIL[1]; teleport(sk->x, sk->y + 1); SV.face = 3; run(0.1f); tap(K_SPACE); run(2); while (state == ST_DIALOG) { tap(K_SPACE); run(1.5f); } shot(dir, "s4_shop"); tap('m' - 'a' + 4); run(0.1f); shot(dir, "s5_shop_menu"); tap(K_ESC); tap(K_ESC); }
    tap('g' - 'a' + 4); run(0.1f); shot(dir, "s6_guide"); tap(K_RIGHT); tap(K_RIGHT); tap(K_RIGHT); tap(K_DOWN); run(0.1f); shot(dir, "s6b_guide_mammals"); tap(K_ESC);
    tap('e' - 'a' + 4); run(0.1f); shot(dir, "s7_elements"); tap(K_DOWN); tap(K_RIGHT); run(0.1f); shot(dir, "s7b_elements"); tap(K_ESC);
    run(5); MSG_T = 0; shot(dir, "s8a_bars_away"); tap(K_ESC); run(0.1f); shot(dir, "s8b_esc_once"); tap(K_ESC); run(0.1f); shot(dir, "s8_menu"); tap(K_ESC);
    say("Caught a Monarch! Worth 280."); run(0.1f); shot(dir, "s8c_message"); mm_key(K_1 + 1, true); run(0.1f); shot(dir, "s8d_tool_over_message"); run(2.0f); shot(dir, "s8e_back_to_message"); MSG_T = 0; mm_key(K_LCTRL, true); mm_key(K_LCTRL, false); run(0.1f); shot(dir, "s8f_ctrl_tool"); run(2.0f);
    {
        int fx = -1, fy = -1;
        for (int y = 3; y < MAP_H - 3 && fx < 0; y++) for (int x = 3; x < MAP_W - 3; x++) if (walkable(x, y) && W.g[y][x + 1] == T_RIVER && W.g[y][x + 2] == T_RIVER && W.g[y][x + 3] == T_RIVER && abs(x - W.plaza_x) < 40) { fx = x; fy = y; break; }
        if (fx < 0) for (int y = 3; y < MAP_H - 3 && fx < 0; y++) for (int x = 3; x < MAP_W - 3; x++) if (walkable(x, y) && W.g[y][x + 1] == T_POND && W.g[y][x + 2] == T_POND) { fx = x; fy = y; break; }
        if (fx >= 0) {
            teleport((float)fx, (float)fy); SV.face = 0; SV.tool = TOOL_ROD; run(1.0f);
            tap(K_SPACE); run(0.15f); shot(dir, "f1_cast");
            run(1.5f); shot(dir, "f2_wait");
            for (int i = 0; i < 400 && FS.st != FS_BITE; i++) step(0.05f);
            shot(dir, "f3_bite");
            tap(K_SPACE); mm_key(K_SPACE, true); held[K_SPACE] = 9;
            run(0.4f); shot(dir, "f4_fight");
            held[K_SPACE] = 0;
            printf("fishing: state %d\n", FS.st);
        } else printf("no shore found\n");
    }
    teleport((float)W.plaza_x - 6, (float)W.plaza_y); SV.tool = TOOL_NET; SV.face = 0;
    for (int i = 0; i < NCRIT; i++) CR[i].alive = false;
    { int k = 0; for (int s = 0; s < NSP && k < 1; s++) if (SP[s].cat == C_BUG && SP[s].mv == M_STILL) { memset(&CR[0], 0, sizeof CR[0]); CR[0].alive = true; CR[0].kind = (uint8_t)s; CR[0].x = SV.px + 2; CR[0].y = SV.py; CR[0].tx = CR[0].x; CR[0].ty = CR[0].y; CR[0].timer = 99; k++; } }
    run(0.1f); tap(K_SPACE); run(0.12f); shot(dir, "n1_net"); run(1.0f); shot(dir, "n2_after"); printf("bag after net: %d\n", bag_total());
    { int gx, gy; glint_pos(0, &gx, &gy); if (gx > 0) { teleport((float)gx - 1, (float)gy); SV.face = 0; SV.tool = TOOL_SHOVEL; run(0.2f); shot(dir, "d1_glint"); tap(K_SPACE); run(0.3f); shot(dir, "d2_dig"); run(0.5f); while (state == ST_DIALOG) { run(0.5f); shot(dir, "d3_found"); tap(K_SPACE); run(0.3f); } shot(dir, "d4_after"); } }
    return 0;
}
