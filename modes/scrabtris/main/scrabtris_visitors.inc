// Visitors: now and then one aircraft, boat or animal crosses the scene, one at a time. Included by scrabtris.c.
// Each is a little picture made of letters: # the body, o a window, r g w the red, green and white lights that blink at night.
// They face right and are turned round when they go the other way.

enum { VF_NIGHT = 1, VF_WATER = 2, VF_RIDGE = 4, VF_TRAIL = 8, VF_BOB = 16, VF_WILD = 32 };
typedef struct { const char *name; int nf; float spd, ymin, ymax; unsigned flags; int weight; const char *rows[2][12]; } Spr;
static const Spr SPRITES[] = {
    {"airliner", 1, 38, 22, 110, VF_TRAIL, 10, {{"..#", "..##", "..####.....##", "##############o#o#o#o#o###", "#########################>#", "...#######################", "......######", ".......####..##"}}},
    {"prop plane", 2, 30, 30, 120, 0, 9, {{"....#", "....##", "#...##.....", "##############", "#.#######o##>", "....##.##.", "....#...#"}, {"....#", "....##", "#...##", "##############", "#.#######o##>", "....##.##.", "....#...#"}}},
    {"biplane", 2, 24, 40, 125, 0, 7, {{"..#.........", "#####.#####..", "..#...#...#.<", "..####o####-.", "#####.#####..", "..#...#"}, {"..#.........", "#####.#####..", "..#...#...#. ", "..####o####|.", "#####.#####..", "..#...#"}}},
    {"jet", 1, 90, 20, 100, VF_TRAIL, 7, {{"#", "##", "####", "####.####", "###########>", "####.####", "..#"}}},
    {"helicopter", 2, 26, 35, 120, 0, 8, {{"..-------------..", "......##.........", "#####.#####.......", "###############..", "##..#####ooo###..", "....#########..", "....#.....#"}, {"....-------.......", "......##.........", "#####.#####.......", "###############..", "##..#####ooo###..", "....#########..", "....#.....#"}}},
    {"airship", 1, 14, 28, 95, VF_BOB, 5, {{"......#########.......", "...#############.......", ".#################....", "###########oooooo####..", ".#################....", "...#############.......", ".....##.##.......#", "........####"}}},
    {"balloon", 1, 9, 40, 120, VF_BOB, 6, {{"...######...", ".##########.", "############", "############", "############", ".##########.", "..########..", "...#.##.#...", "....#..#....", "....####...."}}},
    {"glider", 1, 22, 35, 115, VF_BOB, 6, {{"..................#", "##################################", "..........#######>", "........##"}}},
    {"saucer", 2, 40, 30, 105, VF_NIGHT, 3, {{"....#####....", "..#########..", "#############", ".#r#g#w#g#r#.", "...#######..."}, {"....#####....", "..#########..", "#############", ".#g#w#r#w#g#.", "...#######..."}}},
    {"drone", 2, 28, 50, 130, 0, 3, {{"#.....#", ".#####.", "..#r#..", ".#####.", "#.....#"}, {"-.....-", ".#####.", "..#g#..", ".#####.", "-.....-"}}},
    {"sailboat", 1, 10, 0, 0, VF_WATER | VF_BOB, 9, {{"......#", ".....##", "....###", "....####.....#", "...#####....##", "...######...###", ".###########.####", "#################", ".###############.", "..#############"}}},
    {"ferry", 1, 12, 0, 0, VF_WATER | VF_BOB, 6, {{"..........##", "..........##", "....########.", "....#oooooo#.", "#############", "##############>", ".############."}}},
    {"rowboat", 1, 8, 0, 0, VF_WATER | VF_BOB, 6, {{"...#", "..###", "...#..#", "..###.#", "#########", ".#######."}}},
    {"gulls", 2, 34, 25, 105, VF_WILD, 9, {{"#...#....#...#", ".#.#......#.#.", "..#........#.."}, {"..#........#..", ".#.#......#.#.", "#...#....#...#"}}},
    {"eagle", 2, 20, 25, 100, VF_WILD | VF_BOB, 5, {{"#.....#", ".##.##.", "..###..", "...#..."}, {"..###..", ".#####.", "#..#..#", "...#..."}}},
    {"bat", 2, 30, 35, 120, VF_WILD | VF_NIGHT, 4, {{"#.#.#", ".###.", "..#.."}, {"..#..", "#####", ".#.#."}}},
    {"deer", 2, 12, 0, 0, VF_WILD | VF_RIDGE, 7, {{"..#..#", "..####", "....###...", "...########", "...########", "...#.#..#.#", "...#.#..#.#", "...#.#..#.#"}, {"..#..#", "..####", "....###...", "...########", "...########", "...#..#.#.#", "...#.#...#.#", "...#.#...#.#"}}},
};
#define NSPR ((int)(sizeof SPRITES / sizeof SPRITES[0]))

static struct { bool on; int type; float x, y, dir, age; int w, h, trail; } vis;
static float vis_wait = 25.0f;   // seconds until the next one may come
static int vis_last = -1;

static void spr_size(const Spr *s, int *w, int *h) {
    int ww = 0, hh = 0;
    for (int r = 0; r < 12 && s->rows[0][r]; r++) { int l = (int)strlen(s->rows[0][r]); if (l > ww) ww = l; hh = r + 1; }
    *w = ww; *h = hh;
}
// Boats need water, the deer needs a hillside, the bat comes at night, the rest fly in any climate.
static bool spr_ok(const Spr *s) {
    if ((s->flags & VF_WATER) && water_y >= SH) return false;
    if ((s->flags & VF_NIGHT) && sk_stars < 0.5f) return false;
    if ((s->flags & VF_RIDGE) && water_y < SH) return false;
    return true;
}
static void visitor_start(int type) {
    const Spr *s = &SPRITES[type];
    vis.on = true; vis.type = type; vis.age = 0;
    spr_size(s, &vis.w, &vis.h);
    vis.dir = sirange(0, 1) ? 1.0f : -1.0f;
    vis.trail = (s->flags & VF_TRAIL) ? 50 : 0;
    vis.x = vis.dir > 0 ? (float)(-vis.w - vis.trail - 4) : (float)(SW + vis.trail + 4);
    if (s->flags & VF_WATER) vis.y = (float)(water_y + sirange(6, 30) - vis.h);
    else if (s->flags & VF_RIDGE) vis.y = 0;
    else vis.y = sfrange(s->ymin, s->ymax);
    vis_last = type;
}
static void visitor_update(float dt) {
    if (!vis.on) {
        vis_wait -= dt;
        if (vis_wait > 0 || quality > 0 || frame_ms_ema >= 30.0f) return;
        int total = 0;
        for (int i = 0; i < NSPR; i++) if (spr_ok(&SPRITES[i]) && i != vis_last) total += SPRITES[i].weight;
        if (total <= 0) { vis_wait = 20; return; }
        int t = sirange(0, total - 1);
        for (int i = 0; i < NSPR; i++) {
            if (!spr_ok(&SPRITES[i]) || i == vis_last) continue;
            t -= SPRITES[i].weight;
            if (t < 0) { visitor_start(i); break; }
        }
        return;
    }
    const Spr *s = &SPRITES[vis.type];
    vis.age += dt;
    vis.x += vis.dir * s->spd * dt;
    if ((s->flags & VF_RIDGE)) {   // follow the near hillside
        int cx = (int)(vis.x + vis.w / 2);
        cx = cx < 0 ? 0 : cx >= SW ? SW - 1 : cx;
        vis.y = (float)(ridge_top[nlayer - 1][cx] - vis.h + 2);
    }
    if ((vis.dir > 0 && vis.x > SW + 8) || (vis.dir < 0 && vis.x < -vis.w - vis.trail - 8)) { vis.on = false; vis_wait = sfrange(50, 150); }
}

static int vis_py(void) {   // the picture's top row, with a little bob
    const Spr *s = &SPRITES[vis.type];
    float bob = (s->flags & VF_BOB) ? sinf(vis.age * 2.4f) * 1.6f : 0;
    return (int)(vis.y + bob);
}
static void draw_visitor(float t) {
    if (!vis.on) return;
    const Spr *s = &SPRITES[vis.type];
    int py = vis_py(), px = (int)vis.x;
    if (py + vis.h + 2 < band_y0 || py - 3 >= band_y1) return;
    int fr = s->nf > 1 ? ((int)(vis.age * 6.0f) & 1) : 0;
    bool night = sk_stars > 0.3f;
    float lum = (sk_hor[0] + sk_hor[1] + sk_hor[2]) / 3.0f;
    uint16_t body;   // dark against a bright sky, a little lighter than the sky when it is dark, so the shape still shows
    if (lum > 60) body = rgb((int)(sk_hor[0] * 0.3f + 8), (int)(sk_hor[1] * 0.3f + 9), (int)(sk_hor[2] * 0.3f + 16));
    else body = rgb((int)(sk_hor[0] * 0.5f + 26), (int)(sk_hor[1] * 0.5f + 28), (int)(sk_hor[2] * 0.5f + 40));
    if (s->flags & VF_WATER) body = lum > 60 ? rgb((int)(sk_hor[0] * 0.22f + 6), (int)(sk_hor[1] * 0.22f + 7), (int)(sk_hor[2] * 0.22f + 12)) : rgb((int)(sk_hor[0] * 0.4f + 22), (int)(sk_hor[1] * 0.4f + 24), (int)(sk_hor[2] * 0.4f + 34));
    uint16_t win = night ? rgb(240, 210, 120) : blend565(body, 0xFFFF, 8);
    bool blink = ((int)(t * 2.0f) & 1) != 0, strobe = ((int)(t * 8.0f) & 7) == 0;
    if (s->flags & VF_TRAIL) {   // a thin trail behind that fades
        int tx = vis.dir > 0 ? px + 1 : px + vis.w - 2;
        int ty = py + vis.h / 2;
        for (int k = 0; k < vis.trail; k++) {
            int xx = tx - (int)vis.dir * k, v = (vis.trail - k) * 14 / vis.trail;
            if (ty >= band_y0 && ty < band_y1 && in_clip(xx)) PIX(xx, ty) = add565(PIX(xx, ty), v * 3, v * 3, v * 3);
        }
    }
    for (int r = 0; r < vis.h; r++) {
        int yy = py + r;
        if (yy < band_y0 || yy >= band_y1) continue;
        const char *row = s->rows[fr][r] ? s->rows[fr][r] : s->rows[0][r];
        if (!row) continue;
        for (int c = 0; row[c]; c++) {
            char ch = row[c];
            if (ch == '.' || ch == ' ') continue;
            int xx = vis.dir > 0 ? px + c : px + vis.w - 1 - c;
            if (!in_clip(xx)) continue;
            uint16_t col = body;
            if (ch == 'o') col = win;
            else if (ch == 'r') { if (!night) col = body; else col = blink ? rgb(255, 70, 60) : body; }
            else if (ch == 'g') { if (!night) col = body; else col = !blink ? rgb(70, 255, 100) : body; }
            else if (ch == 'w') { if (!night) col = body; else col = strobe ? rgb(255, 255, 255) : body; }
            else if (ch == '-' || ch == '|') col = blend565(PIX(xx, yy), body, 14);   // a spinning rotor, only a blur
            else if (ch == '>' || ch == '<') col = night ? (strobe ? rgb(255, 255, 255) : body) : body;
            PIX(xx, yy) = col;
        }
    }
}
