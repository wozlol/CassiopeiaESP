// Drawing for Scrabtris. Included by scrabtris.c.
// The scenery is drawn into a cache a little at a time. Each frame only the parts that changed are drawn again from the cache and sent.
// The picture reads the copy of the game in S, never the live game.

#define state S.state
#define phase S.phase
#define bw S.bw
#define bx0 S.bx0
#define by0 S.by0
#define bx1 S.bx1
#define by1 S.by1
#define board S.board
#define cur S.cur
#define nextq S.nextq
#define row_flash S.row_flash
#define level S.level
#define lines_total S.lines_total
#define words_total S.words_total
#define score S.score
#define hiscore S.hiscore
#define banner S.banner
#define banner_t S.banner_t
#define banner_life S.banner_life
#define banner_pts S.banner_pts
#define lvl_text S.lvl_text
#define lvl_t S.lvl_t
#define menu_sel S.menu_sel
#define menu_from S.menu_from
#define over_t S.over_t
#define word_idx S.word_idx
#define speed_idx S.speed_idx
#define RB 5                 // width of the cloth ribbon round the board, the same on all four sides

static int cw_built = -1;
static uint16_t blk[NHUE][CELL * CELL];
static uint8_t blk_a[CELL * CELL];

static void blocks_init(void) {
    for (int r = 0; r < CELL; r++) for (int c = 0; c < CELL; c++) {
        int ex = c < CELL - 1 - c ? c : CELL - 1 - c, ey = r < CELL - 1 - r ? r : CELL - 1 - r;
        int e = ex < ey ? ex : ey;
        bool corner = ex < 3 && ey < 3 && (3 - ex) * (3 - ex) + (3 - ey) * (3 - ey) > 5;
        blk_a[r * CELL + c] = (uint8_t)(corner || e < 1 ? 0 : e < 2 ? 20 : 30);
    }
    for (int h = 0; h < NHUE; h++) for (int r = 0; r < CELL; r++) for (int c = 0; c < CELL; c++) {
        float f = 1.0f;   // the middle is one flat color, so the letter on it is easy to read
        if (r <= 2 || c <= 2) f = 1.18f;
        if (r >= CELL - 3 || c >= CELL - 3) f = 0.8f;
        if (r == 1 || c == 1) f = 1.1f;
        if (r == CELL - 2 || c == CELL - 2) f = 0.7f;
        blk[h][r * CELL + c] = rgb((int)(HUES[h][0] * f), (int)(HUES[h][1] * f), (int)(HUES[h][2] * f));
    }
}

static void draw_letter(int x, int y, int ch, bool darktext, int a) {
    const a11_font_t *f = a11_font_get(1, true);
    uint16_t main = darktext ? rgb(14, 18, 38) : rgb(255, 255, 255);
    uint16_t edge = darktext ? rgb(255, 255, 255) : rgb(6, 8, 24);
    int ea = a * (darktext ? 12 : 26) / 32;
    draw_glyph(f, ch, x - 1, y, edge, ea); draw_glyph(f, ch, x + 1, y, edge, ea);
    draw_glyph(f, ch, x, y - 1, edge, ea); draw_glyph(f, ch, x, y + 1, edge, ea);
    draw_glyph(f, ch, x, y, main, a);
}
static void draw_block(int x, int y, int hue, int ch, int whiten, int alpha) {
    if (y + CELL <= band_y0 || y >= band_y1 || x + CELL <= clip_x0 || x >= clip_x1) return;
    for (int r = 0; r < CELL; r++) {
        int yy = y + r;
        if (yy < band_y0 || yy >= band_y1) continue;
        for (int c = 0; c < CELL; c++) {
            int a = blk_a[r * CELL + c];
            int xx = x + c;
            if (!a || !in_clip(xx)) continue;
            uint16_t px = blk[hue][r * CELL + c];
            if (whiten) px = blend565(px, 0xFFFF, whiten);
            a = a * alpha >> 5;
            uint16_t *d = &PIX(xx, yy);
            *d = blend565(*d, px, a);
        }
    }
    if (ch) draw_letter(x + 6, y + 2, ch, whiten > 14 || hue_dark_text(hue), alpha);
}

static void draw_bomb(int x, int y, float t, int alpha) {
    if (y + CELL <= band_y0 || y >= band_y1 || x + CELL <= clip_x0 || x >= clip_x1) return;
    float pulse = 0.65f + 0.35f * sinf(t * 9.0f);
    for (int r = 0; r < CELL; r++) {
        int yy = y + r;
        if (yy < band_y0 || yy >= band_y1) continue;
        for (int c = 0; c < CELL; c++) {
            float dx = c - 9.5f, dy = r - 10.5f;
            float d = sqrtf(dx * dx + dy * dy);
            if (d > 8.0f) continue;
            float sh = 1.0f - d / 9.0f + 0.35f * clampf(1 - sqrtf((dx + 3) * (dx + 3) + (dy + 3) * (dy + 3)) / 5, 0, 1);
            uint16_t px = rgb((int)(70 + 150 * sh * pulse), (int)(30 + 60 * sh), (int)(34 + 30 * sh));
            int xx = x + c;
            if (!in_clip(xx)) continue;
            uint16_t *p = &PIX(xx, yy);
            *p = blend565(*p, px, alpha * (d > 7 ? 14 : 30) >> 5);
        }
    }
    int fx = x + 14, fy = y + 2;
    for (int k = 0; k < 3; k++) {   // fuse and spark
        int yy = fy + k, xx = fx - k / 2;
        if (yy >= band_y0 && yy < band_y1 && in_clip(xx)) PIX(xx, yy) = rgb(150, 120, 80);
    }
    int sx = fx - 1 + (int)(sinf(t * 31) * 1.5f), sy = fy - 1;
    for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
        int yy = sy + dy, xx = sx + dx;
        if (yy < band_y0 || yy >= band_y1 || !in_clip(xx)) continue;
        int v = 255 - (dx * dx + dy * dy) * 55;
        if (v > 0) PIX(xx, yy) = add565(PIX(xx, yy), v, v * 3 / 4, v / 4);
    }
}

static void draw_outline(int x, int y, int hue, int a) {   // the landing hint
    if (y + CELL <= band_y0 || y >= band_y1) return;
    for (int r = 1; r < CELL - 1; r++) {
        int yy = y + r;
        if (yy < band_y0 || yy >= band_y1) continue;
        for (int c = 1; c < CELL - 1; c++) {
            if (r > 2 && r < CELL - 3 && c > 2 && c < CELL - 3) continue;
            int xx = x + c;
            if (!in_clip(xx)) continue;
            uint16_t *p = &PIX(xx, yy);
            *p = blend565(*p, rgb(HUES[hue][0], HUES[hue][1], HUES[hue][2]), a);
        }
    }
}

static int mini_alpha = 30;
static void draw_mini(int x, int y, int cs, int hue, int ch, bool bomb) {
    if (y + cs <= band_y0 || y >= band_y1 || x + cs <= clip_x0 || x >= clip_x1) return;
    uint16_t base = bomb ? rgb(210, 80, 50) : rgb(HUES[hue][0], HUES[hue][1], HUES[hue][2]);
    uint16_t hi = blend565(base, 0xFFFF, 10), lo = blend565(base, 0, 10);
    for (int r = 1; r < cs - 1; r++) {
        int yy = y + r;
        if (yy < band_y0 || yy >= band_y1) continue;
        for (int c = 1; c < cs - 1; c++) {
            int xx = x + c;
            if (!in_clip(xx)) continue;
            uint16_t col = (r == 1 || c == 1) ? hi : (r == cs - 2 || c == cs - 2) ? lo : base;
            uint16_t *p = &PIX(xx, yy);
            *p = blend565(*p, col, mini_alpha);
        }
    }
    if (ch) draw_glyph(a11_font_get(0, true), ch, x + (cs - 6) / 2, y + (cs - 12) / 2, hue_dark_text(hue) ? rgb(14, 18, 38) : rgb(255, 255, 255), mini_alpha + 2 > 32 ? 32 : mini_alpha + 2);
}

static void add_glow(int cx, int cy, int r, int g, int b, int amt /*0..256*/) {
    if (cx + 7 < clip_x0 || cx - 7 >= clip_x1) return;
    for (int dy = -7; dy <= 7; dy++) {
        int yy = cy + dy;
        if (yy < band_y0 || yy >= band_y1) continue;
        for (int dx = -7; dx <= 7; dx++) {
            int xx = cx + dx;
            if (!in_clip(xx)) continue;
            int v = glow[dy + 7][dx + 7] * amt >> 8;
            if (v < 3) continue;
            uint16_t *p = &PIX(xx, yy);
            *p = add565(*p, r * v >> 8, g * v >> 8, b * v >> 8);
        }
    }
}

static inline bool sky_at(int x, int y) { return x >= 0 && x < SW && y >= 0 && y < SH && scene_map[y * SW + x] == 0; }

// ---------- the sun, the moon and the clouds travel over the scenery. They are drawn fresh over the palette picture, only where they are.
static int moon_x, moon_y, sun_x, sun_y, sun_warm;     // positions in pixels, sun_warm 0 white to 32 orange
static float moon_a, sun_a;                            // how much of each there is, in sixteenth steps
static uint16_t cl_col;                                 // the color clouds lean toward
static float cl_k;                                      // how thick they look
static int cl_sig;
#define MOON_H(r) ((int)((r) * 1.8f))
#define SUN_R 15
#define SUN_H 46
static float streak_t;                                 // the ripples on the water move in half second steps
static void bodies_update(float t) {
    streak_t = floorf(t * 2.0f) / 2.0f;
    float h = hours, hm = h < 12 ? h + 24 : h;
    float um = (hm - 17.0f) / 14.0f, us = (h - 5.0f) / 14.0f;
    float vm = um > 0 && um < 1 ? sk_moon * smooth01(um * 10) * smooth01((1 - um) * 10) : 0;
    float vs = us > 0 && us < 1 ? smooth01(us * 10) * smooth01((1 - us) * 10) : 0;
    moon_a = floorf(vm * pfade * 16.0f) / 16.0f;
    sun_a = floorf(vs * pfade * 16.0f) / 16.0f;
    float cm = clampf(um, 0, 1), cs = clampf(us, 0, 1);
    moon_x = (int)(40 + cm * (SW - 80)); moon_y = (int)(170 - sinf(PI_F * cm) * 115);
    sun_x = (int)(40 + cs * (SW - 80)); sun_y = (int)(170 - sinf(PI_F * cs) * 115);
    sun_warm = (int)(32 * (1.0f - clampf(sinf(PI_F * cs) * 1.6f, 0, 1)));
    int q = (int)(sk_amb * 16);
    int sig = q * 4096 + ((int)sk_hor[0] >> 4) * 256 + ((int)sk_hor[1] >> 4) * 16 + ((int)sk_hor[2] >> 4);
    if (sig != cl_sig) {   // the cloud color and thickness follow the light in coarse steps
        cl_sig = sig;
        cl_col = rgb((int)(sk_hor[0] * 0.6f + 40), (int)(sk_hor[1] * 0.6f + 40), (int)(sk_hor[2] * 0.6f + 48));
        cl_k = 32.0f * (0.4f + 0.6f * (q / 16.0f)) / 255.0f;
    }
}
static void draw_moon(void) {
    if (moon_a <= 0.01f || moon_y + 60 < band_y0 || moon_y - 60 >= band_y1) return;
    int R = moon_R, N = 2 * R + 1, H = MOON_H(R);
    for (int y = band_y0; y < band_y1; y++) {
        int dy = y - moon_y;
        if (dy < -H || dy > H) continue;
        for (int x = moon_x - H > clip_x0 ? moon_x - H : clip_x0; x <= moon_x + H && x < clip_x1; x++) {
            int dx = x - moon_x, d2 = dx * dx + dy * dy;
            if (d2 > H * H || !sky_at(x, y)) continue;
            if (abs(dx) <= R && abs(dy) <= R && d2 <= R * R) {
                // The moon is solid and in front: it is drawn over plain sky, not over what the picture holds here, so nothing behind it can show,
                // not even through its dark side.
                uint16_t sky = pal_c[IDX_SKY + (y < 252 ? y : 251) / 4][((y & 3) << 2) | (x & 3)];
                int al = (int)(moon_spr[(dy + R) * N + (dx + R)] * moon_a) >> 3;
                uint16_t m = blend565(add565(sky, 18, 20, 24), rgb(244, 238, 216), al > 32 ? 32 : al);
                int v = bg_idx[y * SW + x];
                if (v >= IDX_AUR) {   // northern lights are far nearer than the moon, so they glow over it: add what the lights add to the sky here
                    uint16_t a = pal_c[v][((y & 3) << 2) | (x & 3)];
                    int dr = (a >> 11) - (sky >> 11), dg = ((a >> 5) & 63) - ((sky >> 5) & 63), db = (a & 31) - (sky & 31);
                    int R = (m >> 11) + (dr > 0 ? dr : 0), G = ((m >> 5) & 63) + (dg > 0 ? dg : 0), B = (m & 31) + (db > 0 ? db : 0);
                    m = (uint16_t)(((R > 31 ? 31 : R) << 11) | ((G > 63 ? 63 : G) << 5) | (B > 31 ? 31 : B));
                }
                PIX(x, y) = m;
            } else {
                float d = sqrtf((float)d2), q = (d - R) / (float)(H - R);
                int v = (int)(34 * moon_a * (1 - q) * (1 - q));
                if (v > 1) PIX(x, y) = add565(PIX(x, y), v * 5 / 6, v * 5 / 6, v);
            }
        }
    }
}
static void draw_sun(void) {
    if (sun_a <= 0.01f || sun_y + SUN_H < band_y0 || sun_y - SUN_H >= band_y1) return;
    uint16_t disc = blend565(rgb(255, 238, 190), rgb(255, 140, 70), sun_warm);
    int gr = 200 + (255 - 200) * (32 - sun_warm) / 32, gg = 170 - 60 * sun_warm / 32, gb = 90 - 40 * sun_warm / 32;
    for (int y = band_y0; y < band_y1; y++) {
        int dy = y - sun_y;
        if (dy < -SUN_H || dy > SUN_H) continue;
        for (int x = sun_x - SUN_H > clip_x0 ? sun_x - SUN_H : clip_x0; x <= sun_x + SUN_H && x < clip_x1; x++) {
            int dx = x - sun_x, d2 = dx * dx + dy * dy;
            if (d2 > SUN_H * SUN_H || !sky_at(x, y)) continue;
            if (d2 <= SUN_R * SUN_R) { PIX(x, y) = blend565(PIX(x, y), disc, sun_a >= 0.25f ? 32 : (int)(sun_a * 128)); continue; }   // the sun is solid, it only thins out as it rises and sets
            float q = (sqrtf((float)d2) - SUN_R) / (float)(SUN_H - SUN_R), g = 70 * sun_a * (1 - q) * (1 - q);
            int v = (int)g;
            if (v > 1) PIX(x, y) = add565(PIX(x, y), gr * v >> 8, gg * v >> 8, gb * v >> 8);
        }
    }
}
static void draw_streak(void) {
    float t = streak_t;   // the moon's light on the water
    if (water_y >= SH || moon_a < 0.1f) return;
    for (int y = band_y0 > water_y ? band_y0 : water_y; y < band_y1; y++) {
        float dd = (float)(y - water_y), cx = moon_x + 2.5f * sinf(y * 0.7f + t * 1.1f);
        float hw = 3 + dd * 0.22f + moon_R * 0.25f, fade = moon_a * (1 - dd / (SH - water_y)) * 0.8f;
        float rip = 0.45f + 0.55f * sinf(y * 1.9f + t * 1.6f + sinf(y * 0.3f) * 4);
        if (rip < 0.25f) continue;
        for (int x = (int)(cx - hw); x <= (int)(cx + hw); x++) {
            if (!in_clip(x)) continue;
            int v = (int)(90 * fade * (1 - fabsf(x - cx) / hw) * rip);
            if (v > 2) PIX(x, y) = add565(PIX(x, y), v, v, v * 9 / 10);
        }
    }
}
// The clouds are drawn over the sun and the moon. Where one is near a body its light catches the edge of the cloud, a silver or warm lining.
static void draw_clouds(void) {
    int mq = (int)(moon_a * 16), sq = (int)(sun_a * 16);
    for (int i = 0; i < ncloud; i++) {
        int cx = (int)clouds[i].x, cy = (int)clouds[i].y;
        if (cy + 41 <= band_y0 || cy - 40 >= band_y1 || cx + 100 <= clip_x0 || cx - 100 >= clip_x1) continue;
        const uint8_t *spr = cloud_spr + (size_t)i * CLW * CLH;
        float k = cl_k * clouds[i].dens * pfade;
        for (int y = band_y0 > cy - 40 ? band_y0 : cy - 40; y < band_y1 && y <= cy + 40; y++) {
            const uint8_t *row = spr + (y - (cy - 40)) * CLW;
            for (int x = cx - 100 > clip_x0 ? cx - 100 : clip_x0; x < cx + 100 && x < clip_x1; x++) {
                int a = row[x - (cx - 100)];
                if (a < 8 || !sky_at(x, y)) continue;
                int al = (int)(a * k);
                if (!al) continue;
                uint16_t px = blend565(PIX(x, y), cl_col, al);
                if (mq) {   // moonlight on the cloud, brighter where the cloud is thin, so a veil glows
                    int dx = x - moon_x, dy = y - moon_y, t = RMM * RMM - dx * dx - dy * dy;
                    if (t > 0) { int q = t * 256 / (RMM * RMM); int v = (q * q >> 8) * mq * (300 - a) / (256 * 16 * 3); px = add565(px, v * 4 / 5, v * 4 / 5, v); }
                }
                if (sq) {   // sunlight, warm
                    int dx = x - sun_x, dy = y - sun_y, t = RMS * RMS - dx * dx - dy * dy;
                    if (t > 0) { int q = t * 256 / (RMS * RMS); int v = (q * q >> 8) * sq * (300 - a) / (256 * 16 * 2); px = add565(px, v, v * 4 / 5, v / 2); }
                }
                PIX(x, y) = px;
            }
        }
    }
}
// Beams of light from the sun and the moon, from a picture made once for the land.
static void draw_rays(int cxp, int cyp, int R, const uint8_t *spr, float a, int cr, int cg, int cb) {
    if (a <= 0.02f || cyp + R < band_y0 || cyp - R >= band_y1 || cxp + R < clip_x0 || cxp - R >= clip_x1) return;
    int W = 2 * R + 1, ia = (int)(a * 256);
    for (int y = band_y0 > cyp - R ? band_y0 : cyp - R; y < band_y1 && y <= cyp + R; y++) {
        const uint8_t *row = spr + (y - cyp + R) * W;
        for (int x = cxp - R > clip_x0 ? cxp - R : clip_x0; x <= cxp + R && x < clip_x1; x++) {
            int v = row[x - cxp + R];
            if (v < 6 || !sky_at(x, y)) continue;
            int amt = v * ia >> 8;
            PIX(x, y) = add565(PIX(x, y), cr * amt >> 8, cg * amt >> 8, cb * amt >> 8);
        }
    }
}
static void draw_beams(void) {   // not every land has them, and a land that does keeps them for as long as the sun or the moon is up, they never switch on and off
    if (rays_sun) draw_rays(sun_x, sun_y, RMS, ray_sun, sun_a * (0.3f + 0.7f * sun_warm / 32.0f) * 0.5f, 255, 222, 165);   // stronger when the sun is low
    if (rays_moon) draw_rays(moon_x, moon_y, RMM, ray_moon, moon_a * 0.32f, 170, 190, 255);
}

// ---------- things that move over the scenery, drawn fresh each frame
static int flies_shown(void) { return quality == 0 ? nfly : quality == 1 ? (nfly > 1 ? 1 : nfly) : 0; }
static inline void bug_px(int x, int y, uint16_t col) { if (y >= band_y0 && y < band_y1 && in_clip(x)) PIX(x, y) = col; }
// After dark the flyers are fireflies, a soft blinking glow. By day each is a small bug of its own kind.
static void draw_flies(void) {
    bool dark = star_vis >= 0.3f;
    for (int i = 0; i < flies_shown(); i++) {
        int cx = (int)flies[i].x, cy = (int)flies[i].y;
        if (cy + 7 < band_y0 || cy - 7 >= band_y1) continue;
        if (dark) {
            float s = sinf(flies[i].ph);
            float b = s > 0 ? s * s * s : 0;
            b = clampf(b + fly_excite * 0.45f * (0.5f + 0.5f * sinf(flies[i].ph * 2.3f)), 0, 1);
            if (b < 0.04f) continue;
            const float *c = FLYC[fly_variant][flies[i].col];
            add_glow(cx, cy, (int)c[0], (int)c[1], (int)c[2], (int)(b * 256));
            continue;
        }
        int flap = ((int)(flies[i].ph * 3.0f)) & 1;
        float face = cosf(flies[i].ang);
        switch (flies[i].type) {
            case BUG_BUTTERFLY: {   // two wings that beat, in orange, yellow or pale blue
                static const uint16_t WING[3] = {0xFD20, 0xFFE0, 0xAEFF};
                uint16_t w = WING[flies[i].col % 3], body = rgb(40, 30, 30);
                int up = flap ? -1 : 1;
                bug_px(cx - 2, cy + up, w); bug_px(cx - 1, cy + up, w); bug_px(cx + 1, cy + up, w); bug_px(cx + 2, cy + up, w);
                bug_px(cx - 1, cy, w); bug_px(cx + 1, cy, w);
                bug_px(cx, cy, body); bug_px(cx, cy + 1, body);
                break;
            }
            case BUG_BEE: {   // yellow and dark stripes, wings a blur above
                uint16_t y = rgb(255, 205, 40), k = rgb(40, 28, 10);
                int d = face >= 0 ? 1 : -1;
                bug_px(cx - d, cy, y); bug_px(cx, cy, k); bug_px(cx + d, cy, y); bug_px(cx - d, cy + 1, y); bug_px(cx, cy + 1, k); bug_px(cx + d, cy + 1, y);
                bug_px(cx, cy - 1 - flap, rgb(235, 240, 255)); bug_px(cx + d, cy - 1 - flap, rgb(235, 240, 255));
                break;
            }
            case BUG_DRAGONFLY: {   // a long thin body, four wings that shimmer
                uint16_t b = rgb(40, 190, 200), w = rgb(210, 235, 245);
                int d = face >= 0 ? 1 : -1;
                for (int k = -3; k <= 3; k++) bug_px(cx + k * d, cy, k == 3 ? rgb(30, 60, 70) : b);
                bug_px(cx + d, cy - 1 - flap, w); bug_px(cx + 2 * d, cy - 1 - flap, w); bug_px(cx + d, cy + 1 + flap, w); bug_px(cx - d, cy - 1 - (1 - flap), w);
                break;
            }
            case BUG_BEETLE: {   // a small red shell
                uint16_t r = rgb(210, 40, 30), k = rgb(30, 20, 20);
                bug_px(cx - 1, cy, r); bug_px(cx, cy, k); bug_px(cx + 1, cy, r); bug_px(cx - 1, cy + 1, r); bug_px(cx, cy + 1, k); bug_px(cx + 1, cy + 1, r); bug_px(cx, cy - 1, k);
                break;
            }
            default: {   // gnats: a few dots shaken about
                uint16_t g = rgb(70, 70, 80);
                for (int k = 0; k < 4; k++) bug_px(cx + (int)(sinf(flies[i].ph * 9.0f + k * 1.9f) * 4), cy + (int)(cosf(flies[i].ph * 11.0f + k * 2.7f) * 3), g);
                break;
            }
        }
    }
}
static void draw_weather(void) {
    for (int i = 0; i < NWX; i++) {
        const Wx *w = &wx[i];
        if (w->life <= 0) continue;
        int x = (int)w->x, y = (int)w->y;
        if (y + 8 < band_y0 || y - 8 >= band_y1) continue;
        float f = clampf(w->age / 1.0f, 0, 1) * clampf((w->life - w->age) / 1.5f, 0, 1);
        int v = (int)(220 * f * (0.4f + 0.6f * clampf(sk_amb + 0.3f, 0, 1)));
        if (wx_kind == 1) {   // flakes
            for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) {
                int yy = y + dy, xx = x + dx;
                if (yy >= band_y0 && yy < band_y1 && in_clip(xx)) PIX(xx, yy) = add565(PIX(xx, yy), v, v, v);
            }
        } else if (wx_kind == 2) {   // drops, thin slanted streaks
            for (int k = 0; k < 6; k++) {
                int yy = y - k, xx = x + k / 2;
                if (yy >= band_y0 && yy < band_y1 && in_clip(xx)) PIX(xx, yy) = add565(PIX(xx, yy), v * (6 - k) / 12, v * (6 - k) / 11, v * (6 - k) / 8);
            }
        } else {   // leaves
            for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 3; dx++) {
                int yy = y + dy, xx = x + dx;
                if (yy >= band_y0 && yy < band_y1 && in_clip(xx)) PIX(xx, yy) = blend565(PIX(xx, yy), rgb(210, 110 + (i & 3) * 12, 40), (int)(26 * f));
            }
        }
    }
}
static void draw_shoot(void) {
    if (shoot_t <= 0) return;
    float f = shoot_t / 0.9f;
    for (int k = 0; k < 18; k++) {
        float tt = k * 0.012f;
        int xx = (int)(shoot_x - shoot_vx * tt), yy = (int)(shoot_y - shoot_vy * tt);
        int v = (int)(220 * f * (1 - k / 18.0f) * star_vis);
        if (v > 4 && yy >= band_y0 && yy < band_y1 && in_clip(xx) && sky_at(xx, yy)) PIX(xx, yy) = add565(PIX(xx, yy), v, v, v);
    }
}

// ---------- cloth: woven, plaid, diamond, herringbone, knit, houndstooth and basket patterns made from the pixel position
static int fab_val(int x, int y, int st, int *which) {
    int v = 0;
    *which = 0;
    int n = (int)(hash2((uint32_t)x * 7u + 3u, (uint32_t)y * 13u + 1u) & 15);   // thread grain
    switch (st) {
        case 0: { int d = (x + y) & 3; v = d == 0 ? 170 : d == 1 ? 90 : 25; if ((y & 1) == 0 && d == 2) v = 70; *which = (x >> 3) & 1; break; }   // twill
        case 1: {   // plaid, wide and thin stripes across each other
            int a = x % 32, b = y % 32, sx = 0, sy = 0;
            if (a < 6) sx = 150; else if (a >= 10 && a < 12) { sx = 200; *which = 1; }
            if (b < 6) sy = 150; else if (b >= 10 && b < 12) { sy = 200; *which = 1; }
            v = sx > sy ? sx : sy;
            if (sx && sy) v = 225;
            v += ((x + y) & 1) * 14;
            break;
        }
        case 2: {   // diamonds
            int u = x % 24, w = y % 24, d = abs(u - 12) + abs(w - 12);
            if (d < 8) v = 120; else if (d == 9 || d == 10) { v = 210; *which = 1; } else v = 30;
            if (d < 2) { v = 230; *which = 1; }
            break;
        }
        case 3: { int row = y >> 2, ry = y & 3, shift = (row & 1) ? ry : 3 - ry; int col = (x + shift) & 7; v = col < 4 ? 170 : 45; *which = row & 1; break; }   // herringbone
        case 4: { int u = x % 6, w = y % 6; v = (u == 2 - (w >> 1) || u == 3 + (w >> 1)) ? 200 : 50; *which = (y / 6) & 1; break; }   // knit stitches
        case 5: { int a = (x & 7) + (y & 7); bool in = (a & 7) < 4; if ((((x >> 3) + (y >> 3)) & 1)) in = !in; v = in ? 170 : 40; break; }   // houndstooth
        default: { int blk = ((x / 6) + (y / 6)) & 1; v = blk ? ((x & 1) ? 170 : 60) : ((y & 1) ? 170 : 60); *which = blk; break; }   // basket weave
    }
    return v + n > 255 ? 255 : v + n;
}
// Fills a rectangle with cloth over what is there. The pattern is fixed to the rectangle so it does not swim when a part is drawn again.
static void fabric_rect(int x0, int y0, int x1, int y1, int style, int cloth_a32, int strength32, bool stitched) {
    int ya = y0 < band_y0 ? band_y0 : y0, yb = y1 > band_y1 ? band_y1 : y1;
    int xa = x0 < clip_x0 ? clip_x0 : x0, xb = x1 > clip_x1 ? clip_x1 : x1;
    for (int y = ya; y < yb; y++) {
        uint16_t *row = &PIX(0, y);
        for (int x = xa; x < xb; x++) {
            int w;
            int v = fab_val(x - x0, y - y0, style, &w);
            const uint8_t *ac = w ? cloth_b : cloth_a;
            int k = v * strength32 >> 5;
            int r = cloth_base[0] + (((int)ac[0] - cloth_base[0]) * k >> 9);
            int g = cloth_base[1] + (((int)ac[1] - cloth_base[1]) * k >> 9);
            int b = cloth_base[2] + (((int)ac[2] - cloth_base[2]) * k >> 9);
            uint16_t px = rgb(r, g, b);
            if (stitched) {
                int d = x - x0, d2 = x1 - 1 - x, d3 = y - y0, d4 = y1 - 1 - y;
                int e = d < d2 ? d : d2, e2 = d3 < d4 ? d3 : d4;
                if (e2 < e) e = e2;
                if (e == 0) px = blend565(px, 0, 20);
                else if (e == 3 && (((x + y) % 6) < 3)) px = blend565(px, rgb(cloth_a[0], cloth_a[1], cloth_a[2]), 20);
            }
            row[x] = blend565(row[x], px, cloth_a32);
        }
    }
}
static void draw_tri(int tipx, int cy, int s, int dir /*0 left, 1 right, 2 down*/, uint16_t col, int a) {
    for (int i = -s; i <= s; i++) for (int j = 0; j <= s - abs(i); j++) {
        int px, py;
        if (dir == 0) { px = tipx + abs(i) + j; py = cy + i; }
        else if (dir == 1) { px = tipx - abs(i) - j; py = cy + i; }
        else if (dir == 2) { px = tipx + i; py = cy - abs(i) - j; }
        else { px = tipx + i; py = cy + abs(i) + j; }   // pointing up
        if (py < band_y0 || py >= band_y1 || !in_clip(px)) continue;
        uint16_t *p = &PIX(px, py);
        *p = blend565(*p, col, a);
    }
}

// ---------- the board, with its cloth ribbon and the lights that show a key was pressed
static void draw_ribbon_and_lights(void) {
    int top = by0 - RB, bot = by1 + RB;
    fabric_rect(bx0 - RB, top, bx0, bot, fab_ribbon, 31, 26, false);
    fabric_rect(bx1, top, bx1 + RB, bot, fab_ribbon, 31, 26, false);
    fabric_rect(bx0 - RB, top, bx1 + RB, by0, fab_ribbon, 31, 26, false);
    fabric_rect(bx0 - RB, by1, bx1 + RB, bot, fab_ribbon, 31, 26, false);
    shade_rect(bx0 - 1, by0, 1, by1 - by0, 0, 18);
    shade_rect(bx1, by0, 1, by1 - by0, 0, 18);
}

static int shk_x, shk_y;   // how far the board is thrown this frame
static void draw_board_inner(float t) {
    draw_ribbon_and_lights();
    if (S.optv[O_TINT]) shade_rect(bx0, by0, bw * CELL, BROWS * CELL, rgb(2, 4, 12), 17);   // dim glass behind the blocks, a setting
    if (S.optv[O_DOTS]) for (int y = by0 + CELL; y < by1; y += CELL) {
        if (y < band_y0 || y >= band_y1) continue;
        for (int x = bx0 + CELL; x < bx1; x += CELL) if (in_clip(x)) PIX(x, y) = blend565(PIX(x, y), 0xFFFF, 4);
    }
    for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) {
        const Cell *c = &board[y][x];
        if (!c->ch) continue;
        draw_block(bx0 + x * CELL, by0 + y * CELL - (int)(c->off * CELL), c->hue, c->ch, (int)(c->flash * 32), 32);
    }
    for (int y = 0; y < BROWS; y++) if (row_flash[y] > 0) shade_rect(bx0, by0 + y * CELL, bw * CELL, CELL, 0xFFFF, (int)(row_flash[y] * row_flash[y] * 20));
    if ((state == ST_PLAY || state == ST_PAUSE || state == ST_MENU) && phase == PH_DROP) {   // the piece in the air, and a hint where it will land
        const Shape *s = &shapes[cur.shape];
        float frac = S.grounded ? 0 : clampf(S.fall_t / S.fall_iv, 0, 0.98f);
        int sx = (int)S.slide_x, wh = (int)(S.rot_flash * 10);
        if (S.optv[O_GHOST] && S.ghost_y > cur.py) for (int i = 0; i < s->n; i++) draw_outline(bx0 + (cur.px + s->c[cur.rot][i].x) * CELL, by0 + (S.ghost_y + s->c[cur.rot][i].y) * CELL, cur.hue, 10);
        for (int i = 0; i < s->n; i++) {
            int px = bx0 + (cur.px + s->c[cur.rot][i].x) * CELL + sx + (int)S.flip_x[i], py = by0 + (int)((cur.py + s->c[cur.rot][i].y + frac) * CELL);
            if (cur.bomb) draw_bomb(px, py, t, 32); else draw_block(px, py, cur.hue, cur.letters[i], wh, 32);
        }
    }
}

static void draw_board_band(float t) {
    bx0 += shk_x; bx1 += shk_x; by0 += shk_y; by1 += shk_y;   // these are the board rectangle in the copy S
    draw_board_inner(t);
    bx0 -= shk_x; bx1 -= shk_x; by0 -= shk_y; by1 -= shk_y;
}

static void draw_effects_band(void) {
    for (int i = 0; i < NPART; i++) {
        const Part *p = &parts[i];
        if (p->life <= 0) continue;
        float f = p->age / p->life;
        int cy = (int)p->y;
        if (p->kind == 0) {
            if (cy + 2 < band_y0 || cy >= band_y1) continue;
            int v = (int)(255 * (1 - f) * (1 - f));
            for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) {
                int xx = (int)p->x + dx, yy = cy + dy;
                if (yy >= band_y0 && yy < band_y1 && in_clip(xx)) PIX(xx, yy) = add565(PIX(xx, yy), p->r * v >> 8, p->g * v >> 8, p->b * v >> 8);
            }
        } else {
            if (cy + 7 < band_y0 || cy - 7 >= band_y1) continue;
            float env = sinf(PI_F * f);
            float s = sinf(p->age * 4.5f + p->ph);
            float b = env * (0.55f + 0.45f * (s > 0 ? s : 0));
            add_glow((int)p->x, cy, p->r, p->g, p->b, (int)(b * 256));
        }
    }
    for (int i = 0; i < 4; i++) {
        if (rings[i].life <= 0) continue;
        float f = rings[i].age / rings[i].life, ro = rings[i].r, ri = ro - 7 * (1 - f) - 2;
        int v = (int)(230 * (1 - f) * (1 - f));
        for (int y = band_y0; y < band_y1; y++) {
            float dy = y - rings[i].y;
            if (fabsf(dy) > ro) continue;
            float xo = sqrtf(ro * ro - dy * dy), xi = fabsf(dy) < ri ? sqrtf(ri * ri - dy * dy) : 0;
            for (int s = -1; s <= 1; s += 2) {
                int a = (int)(rings[i].x + s * xi), b = (int)(rings[i].x + s * xo);
                if (a > b) { int q = a; a = b; b = q; }
                for (int x = a; x <= b; x++) if (in_clip(x)) PIX(x, y) = add565(PIX(x, y), v, v * 8 / 10, v / 2);
            }
        }
    }
}

// ---------- the number panels, on cloth
static const a11_font_t *F_S, *F_M, *F_L;
static char numbuf[16];
static const char *fmt_int(int32_t v) { snprintf(numbuf, sizeof numbuf, "%ld", (long)v); return numbuf; }
static void panel_l(int *x0, int *y0, int *x1, int *y1) { *x1 = bx0 - RB - 6; *x0 = *x1 - 92; if (*x0 < 2) *x0 = 2; *y0 = 5; *y1 = SH - 5; }
static void panel_r(int *x0, int *y0, int *x1, int *y1) { *x0 = bx1 + RB + 6; *x1 = *x0 + 92; if (*x1 > SW - 4) *x1 = SW - 4; *y0 = 5; *y1 = SH - 5; }

// The words made so far are listed on the left. Everything else, level, score, the place, and what comes next, is on the right.
// Packs the three next pieces into a small grid of cells without overlap, scanning from the top and starting from the right for every second piece.
// gap 1 asks for an empty cell between pieces, gap 0 lets them touch. Returns false if they do not all fit.
static bool next_pack(int cs, int gw, int gh, int gap, int pos[3][2]) {
    (void)cs;
    static bool occ[12][8];
    if (gw > 8 || gh > 12 || gw < 1) return false;
    memset(occ, 0, sizeof occ);
    int ymin = 0;
    for (int n = 0; n < 3; n++) {
        const Piece *p = &nextq[n];
        const Shape *s = &shapes[p->shape];
        int w = s->w[p->rot], h = s->h[p->rot];
        bool placed = false;
        for (int y = ymin; y + h <= gh && !placed; y++) for (int xi = 0; xi + w <= gw && !placed; xi++) {
            int x = (n & 1) ? gw - w - xi : xi;
            bool fit = true;
            for (int i = 0; i < s->n && fit; i++) {
                int cx = x + s->c[p->rot][i].x, cy = y + s->c[p->rot][i].y;
                if (occ[cy][cx]) { fit = false; break; }
                if (gap) {
                    static const int8_t N[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                    for (int k = 0; k < 4; k++) { int nx = cx + N[k][0], ny = cy + N[k][1]; if (nx >= 0 && nx < gw && ny >= 0 && ny < gh && occ[ny][nx]) fit = false; }
                }
            }
            if (!fit) continue;
            for (int i = 0; i < s->n; i++) occ[y + s->c[p->rot][i].y][x + s->c[p->rot][i].x] = true;
            pos[n][0] = x; pos[n][1] = y; placed = true;
        }
        if (!placed) return false;
        ymin = pos[n][1];   // the next one starts no higher than this one, so they stay in order
    }
    return true;
}

static void draw_hud_band(void) {
    uint16_t dim = rgb(196, 206, 232), br = rgb(246, 248, 255);
    int px0, py0, px1, py1;
    panel_l(&px0, &py0, &px1, &py1);
    fabric_rect(px0, py0, px1, py1, fab_panel, 30, 22, true);
    char hdr[24];
    snprintf(hdr, sizeof hdr, "WORDS %d", S.wlog_total);
    draw_text_sh(F_S, px0 + 9, 12, hdr, dim, 30);
    for (int i = 0; i < S.wlog_n; i++) {
        uint16_t col = i == 0 ? rgb(255, 232, 160) : br;
        draw_text_sh(F_M, px0 + 9, 30 + i * 17, S.wlog[i], col, i == 0 ? 32 : 28);
    }
    panel_r(&px0, &py0, &px1, &py1);
    fabric_rect(px0, py0, px1, py1, fab_panel, 30, 22, true);
    int lx = px0 + 7, rx = px1 - 7;
    static const char *LAB[5] = {"LEVEL", "SCORE", "LINES", "WORDS", "BEST"};
    int32_t val[5] = {level, score, lines_total, words_total, score > hiscore ? score : hiscore};
    for (int i = 0; i < 5; i++) {
        int y = 10 + i * 17;
        draw_text_sh(F_S, lx, y + 2, LAB[i], dim, 30);
        const char *v = fmt_int(val[i]);
        draw_text_sh(F_M, rx - text_w(F_M, v), y, v, br, 32);
    }
    uint16_t nc = lvl_t > 0 ? rgb(255, 226, 150) : rgb(176, 188, 220);   // the place name glows for a few seconds when a level begins
    char l1[20], l2[20];
    const char *sp = strchr(S.scene_name, ' ');
    snprintf(l1, sizeof l1, "%.*s", sp ? (int)(sp - S.scene_name) : 12, S.scene_name);
    snprintf(l2, sizeof l2, "%s", sp ? sp + 1 : "");
    draw_text_sh(F_S, lx, 98, l1, nc, 30);
    draw_text_sh(F_S, lx, 110, l2, nc, 30);
    draw_text_sh(F_S, lx, 126, "NEXT", dim, 30);
    {   // the three next pieces, with their letters, packed into the free space so they never overlap, in order from the top and staggered left and right
        int aw = rx - lx, ah = 262 - 138, pos[3][2], cs = 12, gw = 0;
        bool ok = false;
        for (cs = 13; cs >= 7 && !ok; cs--) {
            gw = aw / cs;
            for (int gap = 1; gap >= 0 && !ok; gap--) ok = next_pack(cs, gw, ah / cs, gap, pos);
            if (ok) break;
        }
        if (!ok) { cs = 7; gw = aw / cs; next_pack(cs, gw, ah / cs, 0, pos); }
        int used = 0, gh = ah / cs;   // spread the pieces down the free space, so there is no empty gap under them
        for (int n = 0; n < 3; n++) { int e = pos[n][1] + shapes[nextq[n].shape].h[nextq[n].rot]; if (e > used) used = e; }
        for (int n = 1; n < 3; n++) pos[n][1] += (gh - used) * n / 2;
        int ox = lx + (aw - gw * cs) / 2;
        for (int n = 0; n < 3; n++) {
            const Piece *p = &nextq[n];
            const Shape *s = &shapes[p->shape];
            for (int i = 0; i < s->n; i++) draw_mini(ox + (pos[n][0] + s->c[p->rot][i].x) * cs, 138 + (pos[n][1] + s->c[p->rot][i].y) * cs, cs, p->hue, (p->bomb || cs < 11) ? 0 : p->letters[i], p->bomb);
        }
    }
    {   // the bank, lower right, loose: the piece with a faint copy behind it up and to the left, like a second layer, no plates
        draw_text_sh(F_S, lx, 270, "BANK", dim, S.bank_used ? 16 : 26);
        if (S.bank_has) {
            const Shape *s = &shapes[S.bank.shape];
            int bcs = 52 / s->h[S.bank.rot];
            int wfit = (rx - lx) / s->w[S.bank.rot];
            bcs = bcs > wfit ? wfit : bcs; bcs = bcs > 12 ? 12 : bcs < 6 ? 6 : bcs;
            int bx = rx - s->w[S.bank.rot] * bcs, by = SH - 13 - s->h[S.bank.rot] * bcs;
            mini_alpha = S.bank_used ? 7 : 12;
            for (int i = 0; i < s->n; i++) draw_mini(bx - 6 + s->c[S.bank.rot][i].x * bcs, by - 6 + s->c[S.bank.rot][i].y * bcs, bcs, S.bank.hue, 0, S.bank.bomb);
            mini_alpha = S.bank_used ? 16 : 30;
            for (int i = 0; i < s->n; i++) draw_mini(bx + s->c[S.bank.rot][i].x * bcs, by + s->c[S.bank.rot][i].y * bcs, bcs, S.bank.hue, (S.bank.bomb || bcs < 11) ? 0 : S.bank.letters[i], S.bank.bomb);
            mini_alpha = 30;
        }
    }
    if (banner_t > 0 && banner[0]) {   // the word that just cleared, big, fading
        float f = banner_t / banner_life;
        int a = (int)(32 * clampf(f * 3, 0, 1));
        char pts[16];
        snprintf(pts, sizeof pts, "+%d", banner_pts);
        const a11_font_t *bf = text_w(F_L, banner) > bw * CELL - 8 ? F_M : F_L;   // a narrow board gets the smaller letters
        int cx = (bx0 + bx1) / 2, by = by0 + 28 - (int)((1 - f) * 14), bh = bf->h;
        shade_rect(cx - text_w(bf, banner) / 2 - 8, by - 4, text_w(bf, banner) + 16, bh + (banner_pts >= 0 ? 4 + F_M->h + 7 : 8), rgb(2, 4, 12), a * 18 / 32);   // the box ends right under the points line
        draw_text_center_sh(bf, cx, by, banner, rgb(255, 236, 170), a);
        if (banner_pts >= 0) draw_text_center_sh(F_M, cx, by + bh + 4, pts, rgb(255, 214, 120), a * 26 / 32);
    }
}

// One row of a list: its name and, for a setting, its value with arrows when it is the chosen row.
static void list_row(int cx, int y, int i, int sel, bool game_menu) {
    bool on = i == sel;
    uint16_t col = on ? rgb(255, 238, 196) : rgb(190, 200, 226);
    int opt = i - 1;                           // which setting this row is, or out of range for a button: Resume or Play come first in both lists
    const char *label = NULL;
    if (opt >= 0 && opt < NOPT) label = OPTS[opt].label;
    else if (game_menu) label = i == 0 ? "Resume" : i == NOPT + 1 ? "New Game" : "Quit";
    else label = "Play";
    bool dim = game_menu && i == 0 && menu_from == ST_OVER;
    if (!(opt >= 0 && opt < NOPT)) {   // a button
        draw_text_center_sh(F_M, cx, y, label, col, dim ? 14 : 32);
        if (on && !dim) { draw_text_sh(F_M, cx - text_w(F_M, label) / 2 - 22, y, ">", col, 32); draw_text_sh(F_M, cx + text_w(F_M, label) / 2 + 14, y, "<", col, 32); }
        return;
    }
    if (on) shade_rect(cx - 124, y - 3, 248, 22, rgb(255, 238, 196), 5);   // a soft bar marks the chosen setting
    draw_text_sh(F_M, cx - 118, y, label, col, 32);
    const OptDef *o = &OPTS[opt];
    char v[24];
    int val = S.optv[opt];
    if (opt == O_START) snprintf(v, sizeof v, "%d  %.1fs", val, start_seconds(val));   // the number, and what it means: seconds a block waits before it drops a row
    else if ((opt == O_REDO || opt == O_LONG) && val == 0) snprintf(v, sizeof v, "Off");
    else if (opt == O_DAY) { if (val == 0) snprintf(v, sizeof v, "Frozen"); else snprintf(v, sizeof v, "%d min", val); }
    else if (o->names) snprintf(v, sizeof v, "%s", o->names[val - o->lo]); else snprintf(v, sizeof v, "%d", val);
    draw_text_center_sh(F_M, cx + 62, y, v, col, 32);
    if (opt == O_WIDTH && game_menu && S.bw_next != bw) draw_text_sh(F_S, cx - 118, y + 14, "next game", rgb(160, 172, 200), 22);
}
// A list that scrolls: the chosen row stays on screen, and arrows show there is more above or below.
static void list_draw(int cx, int y0, int vis, int step, int n, int sel, bool game_menu) {
    int top = sel - vis / 2;
    if (top > n - vis) top = n - vis;
    if (top < 0) top = 0;
    for (int r = 0; r < vis && top + r < n; r++) list_row(cx, y0 + r * step, top + r, sel, game_menu);
    uint16_t dm = rgb(200, 210, 236);   // a matching pair of small triangles, up and down
    if (top > 0) draw_tri(cx + 132, y0 - 2, 5, 3, dm, 26);
    if (top + vis < n) draw_tri(cx + 132, y0 + (vis - 1) * step + 17, 5, 2, dm, 26);
}

static void draw_title_band(float t) {
    int cx = SW / 2;
    fabric_rect(cx - 160, 14, cx + 160, 258, fab_panel, 31, 24, true);
    shade_rect(cx - 150, 24, 300, 224, rgb(2, 4, 12), 15);
    const char *title = "SCRABTRIS";
    for (int i = 0; title[i]; i++) {
        float b = 0.85f + 0.15f * sinf(t * 0.9f + i * 0.7f);
        draw_glyph(F_L, title[i], cx - (int)strlen(title) * 20 / 2 + i * 20 + 2, 38, rgb((int)(255 * b), (int)(226 * b), (int)(168 * b)), 32);
    }
    list_draw(cx, 84, 6, 24, NOPT + 1, menu_sel, false);
    if (hiscore > 0) { char b[24]; snprintf(b, sizeof b, "best %ld", (long)hiscore); draw_text_center_sh(F_S, cx, 241, b, rgb(196, 206, 232), 26); }
}

static void draw_overlay_band(float t) {
    int cx = SW / 2;
    if (state == ST_PAUSE) {
        shade_rect(0, 0, SW, SH, rgb(2, 4, 12), 14);
        fabric_rect(cx - 90, SH / 2 - 34, cx + 90, SH / 2 + 34, fab_panel, 31, 24, true);
        draw_text_center_sh(F_L, cx, SH / 2 - 16, "Paused", rgb(246, 248, 255), 32);
    } else if (state == ST_OVER) {
        int a = (int)(32 * clampf(over_t / 1.5f, 0, 1));
        shade_rect(0, 0, SW, SH, rgb(2, 4, 12), a / 2);
        draw_text_center_sh(F_L, cx, SH / 2 - 44, "The night settles", rgb(246, 248, 255), a);
        char b[40];
        snprintf(b, sizeof b, "%ld", (long)score);
        draw_text_center_sh(F_M, cx, SH / 2 + 4, b, rgb(255, 226, 160), a);
        if (score >= hiscore && score > 0) draw_text_center_sh(F_S, cx, SH / 2 + 28, "new best", rgb(190, 232, 160), a);
        draw_text_center_sh(F_M, cx, SH / 2 + 56, "Enter plays again", rgb(190, 200, 226), (int)(a * (0.65f + 0.35f * sinf(t * 2.2f))));
    } else if (state == ST_MENU) {
        shade_rect(0, 0, SW, SH, rgb(2, 4, 12), 12);
        fabric_rect(cx - 130, 50, cx + 130, 262, fab_panel, 31, 24, true);
        shade_rect(cx - 120, 60, 240, 192, rgb(2, 4, 12), 14);
        draw_text_center_sh(F_M, cx, 68, "GAME MENU", rgb(255, 226, 160), 32);
        list_draw(cx, 92, 6, 24, NOPT + 3, menu_sel, true);
    }
}

// ---------- only what changed is drawn and sent
#define MAXR 300
typedef struct { int16_t x0, y0, x1, y1; } Rect;
static Rect prev_r[MAXR], cur_r[MAXR];
static int nprev, ncur;
static bool r_overflow, force_full = true;
#define TW 32
#define NT ((SW + TW - 1) / TW)
static int16_t span_x0[NBANDS][NT], span_x1[NBANDS][NT];   // for each band and 32 pixel tile, the columns that must be sent
static uint32_t last_hud_sig, last_wsig;
static int last_state = -1, last_menu_sig;
static uint16_t *sendbuf;
static int last_panels[8] = {-1};
static float last_fade = 1.0f, qfade = 1.0f;   // the fade moves in eighth steps so a screen is not sent for every tiny change
static int last_quality;
static void emit_rect(int x, int y, int w, int h, uint16_t *buf);

static void spans_clear(void) {
    for (int b = 0; b < NBANDS; b++) for (int t = 0; t < NT; t++) { span_x0[b][t] = SW; span_x1[b][t] = 0; }
}
static void add_span(int x0, int y0, int x1, int y1) {
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > SW) x1 = SW;
    if (y1 > SH) y1 = SH;
    if (x0 >= x1 || y0 >= y1) return;
    for (int b = y0 / BH; b <= (y1 - 1) / BH; b++) for (int t = x0 / TW; t <= (x1 - 1) / TW; t++) {
        int lo = x0 > t * TW ? x0 : t * TW, hi = x1 < t * TW + TW ? x1 : t * TW + TW;
        if (lo < span_x0[b][t]) span_x0[b][t] = (int16_t)lo;
        if (hi > span_x1[b][t]) span_x1[b][t] = (int16_t)hi;
    }
}
static void mark_rect(int x0, int y0, int x1, int y1) {   // changes now, and wipes whatever was there last frame
    add_span(x0, y0, x1, y1);
    if (ncur < MAXR) cur_r[ncur++] = (Rect){(int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1};
    else r_overflow = true;
}

static void draw_all(float t) {
    draw_beams();   // the beams come from behind the sun and the moon, so they are drawn first
    draw_sun();
    draw_moon();
    draw_streak();
    draw_clouds();
    draw_visitor(t);
    draw_flies();
    draw_weather();
    draw_shoot();
    if (state == ST_PAUSE) { draw_effects_band(); return; }   // pause is an open window: only the scenery and its magic, no board, no panels, no words
    if (state != ST_TITLE) draw_board_band(t);
    draw_effects_band();
    if (state == ST_TITLE) draw_title_band(t); else draw_hud_band();
    draw_overlay_band(t);
}
static void compose_span(int b, int x0, int x1, float t, uint16_t *out) {   // out is a packed rectangle, or NULL to leave the result in the band
    band_y0 = b * BH; band_y1 = band_y0 + BH;
    clip_x0 = x0; clip_x1 = x1;
    for (int y = band_y0; y < band_y1; y++) {   // the scenery: each pixel is a color number, the palette says what it looks like now
        const uint8_t *ip = &bg_idx[y * SW + x0];
        uint16_t *dst = &PIX(x0, y);
        int dy = (y & 3) << 2, n = x1 - x0;
        for (int i = 0; i < n; i++) dst[i] = pal_c[ip[i]][dy | ((x0 + i) & 3)];
    }
    draw_all(t);
    if (out) for (int y = 0; y < BH; y++) {
        const uint16_t *src = &PIX(x0, band_y0 + y);
        uint16_t *dst = out + y * (x1 - x0);
        for (int x = 0; x < x1 - x0; x++) dst[x] = __builtin_bswap16(src[x]);
    }
}
// The screen follows the palette a little at a time, so no frame has to send everything. The sky goes a few rows per frame, the hills now and then,
// the stars twinkle in groups, the moon, clouds and aurora slowly. Only the tiles that hold a changed number are sent.
static uint8_t chg_bits[32];
static int ptick, sky_rr;
static bool commit_range(int a, int b) {
    bool any = false;
    for (int i = a; i < b; i++) if (memcmp(pal_c[i], pal_n[i], sizeof pal_c[i]) != 0) { memcpy(pal_c[i], pal_n[i], sizeof pal_c[i]); chg_bits[i >> 3] |= (uint8_t)(1 << (i & 7)); any = true; }
    return any;
}
static void palette_step(bool commit_all, float t) {
    memset(chg_bits, 0, sizeof chg_bits);
    if (commit_all) { pal_compute(t); commit_range(0, 256); return; }
    ptick++;
    bool slow = frame_ms_ema >= 30.0f;
    if (slow && (ptick & 1)) return;   // slow frames: the colors go at half rate, they do not stop
    if (ptick % 3 == 0 || ptick == 1) pal_compute(t);   // the light is worked out every third frame, the screen only follows it
    static const int NB[4] = {16, 8, 4, 2};   // sky rows of four, so the whole sky follows in a few frames and the change reads as one wipe down
    int nb = NB[quality], a = IDX_SKY + sky_rr, b = a + nb > IDX_SKY + 63 ? IDX_SKY + 63 : a + nb;
    commit_range(a, b);
    sky_rr += nb; if (sky_rr >= 63) sky_rr = 0;
    if (ptick % 8 == 0) {   // one layer of hills, the water, or the lights, in turn
        int grp = (ptick / 8) % 9, lo = grp < 8 ? (grp + 1) * 8 : 56;
        commit_range(lo, grp < 8 ? lo + 8 : 64);
    }
    if (quality < 2 && ptick % 3 == 0) {   // one group of stars twinkles, only their own few pixels are sent
        int g = (ptick / 3) & 3;
        bool ch = false;
        for (int bk = 0; bk < 4; bk++) { int c0 = bk * 4 + g; ch |= commit_range(IDX_STAR + c0, IDX_STAR + c0 + 1); ch |= commit_range(IDX_STAR + 16 + c0, IDX_STAR + 16 + c0 + 1); }
        if (ch) for (int i = g; i < NSTARS; i += 4) add_span((int)stars[i].x - 1, (int)stars[i].y - 1, (int)stars[i].x + 2, (int)stars[i].y + 2);
    }
    if (aurora_on && quality < 2 && ptick % 24 == 12) commit_range(IDX_AUR, 256);
}
static void palette_tiles(void) {   // mark every tile that holds a number whose color just changed
    for (int b = 0; b < NBANDS; b++) for (int t = 0; t < BG_NT; t++) {
        const uint8_t *tb = tile_bits[b][t];
        bool hit = false;
        for (int k = 0; k < 32 && !hit; k++) hit = (tb[k] & chg_bits[k]) != 0;
        if (hit) add_span(t * 32, b * BH, t * 32 + 32, b * BH + BH);
    }
}

static Rect last_moon_r, last_sun_r, last_cloud_r[NCLOUD];
static int last_moon_x = 240, last_streak_sig = -1;
static int last_moon_sig = -1, last_sun_sig = -1, last_cloud_sig[NCLOUD], last_cl_sig = -1;
// The sun, moon and clouds change the screen only when they have moved a pixel or their light has changed a step: send where they were and where they are.
static void body_rects(void) {
    int ms = moon_x * 100003 + moon_y * 131 + (int)(moon_a * 16), ss = sun_x * 100003 + sun_y * 131 + (int)(sun_a * 16) + sun_warm * 7;
    if (ms != last_moon_sig) {
        int H = RMM;
        add_span(last_moon_r.x0, last_moon_r.y0, last_moon_r.x1, last_moon_r.y1);
        last_moon_r = (Rect){(int16_t)(moon_x - H), (int16_t)(moon_y - H), (int16_t)(moon_x + H + 1), (int16_t)(moon_y + H + 1)};
        add_span(last_moon_r.x0, last_moon_r.y0, last_moon_r.x1, last_moon_r.y1);
        if (water_y < SH) {   // the moon's light on the water, where it was and where it is
            int w = 3 + (SH - water_y) * 22 / 100 + moon_R / 4 + 6, lo = last_moon_x < moon_x ? last_moon_x : moon_x, hi = last_moon_x < moon_x ? moon_x : last_moon_x;
            add_span(lo - w, water_y, hi + w + 1, SH);
        }
        last_moon_sig = ms; last_moon_x = moon_x;
    }
    int rs = water_y < SH && moon_a >= 0.1f ? (int)(streak_t * 2.0f) + 1 : 0;
    if (rs != last_streak_sig) {
        int w = 3 + (SH - water_y) * 22 / 100 + moon_R / 4 + 6;
        add_span(moon_x - w, water_y, moon_x + w + 1, SH);
        last_streak_sig = rs;
    }
    if (ss != last_sun_sig) {
        add_span(last_sun_r.x0, last_sun_r.y0, last_sun_r.x1, last_sun_r.y1);
        last_sun_r = (Rect){(int16_t)(sun_x - RMS), (int16_t)(sun_y - RMS), (int16_t)(sun_x + RMS + 1), (int16_t)(sun_y + RMS + 1)};
        add_span(last_sun_r.x0, last_sun_r.y0, last_sun_r.x1, last_sun_r.y1);
        last_sun_sig = ss;
    }
    for (int i = 0; i < ncloud; i++) {
        int cs = (int)clouds[i].x * 1009 + (int)clouds[i].y;
        if (cs != last_cloud_sig[i] || cl_sig != last_cl_sig) {
            add_span(last_cloud_r[i].x0, last_cloud_r[i].y0, last_cloud_r[i].x1, last_cloud_r[i].y1);
            last_cloud_r[i] = (Rect){(int16_t)((int)clouds[i].x - 100), (int16_t)((int)clouds[i].y - 40), (int16_t)((int)clouds[i].x + 100), (int16_t)((int)clouds[i].y + 41)};
            add_span(last_cloud_r[i].x0, last_cloud_r[i].y0, last_cloud_r[i].x1, last_cloud_r[i].y1);
            last_cloud_sig[i] = cs;
        }
    }
    last_cl_sig = cl_sig;
}

static void visitor_rects(void) {
    if (!vis.on) return;
    int py = vis_py(), x0 = (int)vis.x - (vis.dir > 0 ? vis.trail : 0) - 2, x1 = (int)vis.x + vis.w + (vis.dir < 0 ? vis.trail : 0) + 2;
    mark_rect(x0, py - 3, x1, py + vis.h + 3);
}

static void part_rects(void) {
    visitor_rects();
    for (int i = 0; i < flies_shown(); i++) mark_rect((int)flies[i].x - 8, (int)flies[i].y - 8, (int)flies[i].x + 9, (int)flies[i].y + 9);
    for (int i = 0; i < NPART; i++) if (parts[i].life > 0) { int m = parts[i].kind ? 8 : 3; mark_rect((int)parts[i].x - m, (int)parts[i].y - m, (int)parts[i].x + m + 1, (int)parts[i].y + m + 1); }
    for (int i = 0; i < 4; i++) if (rings[i].life > 0) { int r = (int)rings[i].r + 3; mark_rect((int)rings[i].x - r, (int)rings[i].y - r, (int)rings[i].x + r, (int)rings[i].y + r); }
    for (int i = 0; i < NWX; i++) if (wx[i].life > 0) mark_rect((int)wx[i].x - 3, (int)wx[i].y - 8, (int)wx[i].x + 6, (int)wx[i].y + 4);
    if (shoot_t > 0) {
        int xa = (int)shoot_x, xb = (int)(shoot_x - shoot_vx * 0.22f), ya = (int)shoot_y, yb = (int)(shoot_y - shoot_vy * 0.22f);
        mark_rect((xa < xb ? xa : xb) - 3, (ya < yb ? ya : yb) - 3, (xa > xb ? xa : xb) + 4, (ya > yb ? ya : yb) + 4);
    }
}

static Cell prev_board[BROWS][MAXW];
// Only the rows of the board that changed, the piece and where it will land, and the ribbon while a key light is on.
static bool was_shaking;
static void board_rects(void) {
    bool shaking = S.shake > 0.5f;
    if (shaking || was_shaking) mark_rect(bx0 - RB - 20, 0, bx1 + RB + 20, SH);   // the whole board is thrown about, send all of it and wipe where it was
    was_shaking = shaking;
    for (int y = 0; y < BROWS; y++) {
        bool dirty = memcmp(board[y], prev_board[y], sizeof(Cell) * MAXW) != 0 || row_flash[y] > 0;
        int up = 0;
        for (int x = 0; x < bw; x++) {
            const Cell *c = &board[y][x];
            if (c->ch && (c->flash > 0 || c->off > 0)) { dirty = true; int u = (int)ceilf(c->off); if (u > up) up = u; }
        }
        if (dirty) { int ya = y - up; if (ya < 0) ya = 0; mark_rect(bx0, by0 + ya * CELL, bx1, by0 + (y + 1) * CELL); }
    }
    memcpy(prev_board, board, sizeof prev_board);
    if (state == ST_PLAY && phase == PH_DROP) {
        const Shape *s = &shapes[cur.shape];
        float frac = S.grounded ? 0 : clampf(S.fall_t / S.fall_iv, 0, 0.98f);
        int sx = (int)S.slide_x, x0 = SW, y0 = SH, x1 = 0, y1 = 0, gx0 = SW, gy0 = SH, gx1 = 0, gy1 = 0;
        for (int i = 0; i < s->n; i++) {
            int px = bx0 + (cur.px + s->c[cur.rot][i].x) * CELL + sx + (int)S.flip_x[i], py = by0 + (int)((cur.py + s->c[cur.rot][i].y + frac) * CELL);
            x0 = px < x0 ? px : x0; y0 = py < y0 ? py : y0; x1 = px + CELL > x1 ? px + CELL : x1; y1 = py + CELL > y1 ? py + CELL : y1;
            int gx = bx0 + (cur.px + s->c[cur.rot][i].x) * CELL, gy = by0 + (S.ghost_y + s->c[cur.rot][i].y) * CELL;
            gx0 = gx < gx0 ? gx : gx0; gy0 = gy < gy0 ? gy : gy0; gx1 = gx + CELL > gx1 ? gx + CELL : gx1; gy1 = gy + CELL > gy1 ? gy + CELL : gy1;
        }
        mark_rect(x0 - 3, y0 - 3, x1 + 4, y1 + 3);
        if (S.optv[O_GHOST] && S.ghost_y > cur.py) mark_rect(gx0, gy0, gx1, gy1);
    }
}

static void render_frame(float t_anim) {
    float t = t_anim;
    F_S = a11_font_get(0, false); F_M = a11_font_get(1, true); F_L = a11_font_get(5, true);
    if (S.cw != cw_built) { colorway_build(S.cw); blocks_init(); cw_built = S.cw; force_full = true; }   // a new colorway repaints the blocks
    {   // the shake: a new throw every frame, hard at first and dying away
        int a = (int)S.shake;
        shk_x = a > 0 ? sirange(-a, a) : 0; shk_y = a > 0 ? sirange(-a, a) : 0;
    }
    qfade = scene_fade >= 0.999f ? 1.0f : floorf(scene_fade * 8.0f) / 8.0f;
    pfade = qfade;
    spans_clear();
    uint32_t hud = (uint32_t)level * 31u + (uint32_t)score * 7u + (uint32_t)lines_total * 131u + (uint32_t)words_total * 17u + (uint32_t)hiscore * 3u + (uint32_t)bw;
    for (const char *c = S.scene_name; *c; c++) hud = hud * 31u + (uint32_t)*c;
    hud += lvl_t > 0 ? 7777u : 0u;
    for (int n = 0; n < 3; n++) hud = hud * 33u + nextq[n].shape * 5u + nextq[n].rot * 3u + nextq[n].hue + nextq[n].letters[0] * 7u + nextq[n].letters[1] * 11u + nextq[n].letters[2] * 13u + nextq[n].bomb;
    uint32_t wsig = (uint32_t)S.wlog_total * 977u;
    for (const char *c = S.wlog[0]; *c; c++) wsig = wsig * 31u + (uint32_t)*c;
    int msig = state == ST_MENU || state == ST_TITLE ? menu_sel * 1000 + 100000 * (menu_from + 1) : 0;
    for (int i = 0; i < NOPT; i++) msig = msig * 7 + S.optv[i];
    bool fade_changed = qfade != last_fade;
    bool full = force_full || r_overflow || state != last_state || msig != last_menu_sig || bg_all_dirty || fade_changed || quality != last_quality;
    last_fade = qfade; last_quality = quality;
    if (state == ST_OVER && over_t < 6) full = true;   // the end screen fades in and its prompt breathes
    // the scenery: the palette moves, the screen follows
    bool all = bg_all_dirty || force_full || fade_changed;
    palette_step(all, t);
    if (all) { bg_all_dirty = false; full = true; }
    if (full) add_span(0, 0, SW, SH); else palette_tiles();
    for (int i = 0; i < nprev; i++) add_span(prev_r[i].x0, prev_r[i].y0, prev_r[i].x1, prev_r[i].y1);
    ncur = 0; r_overflow = false;
    part_rects();
    if (frame_ms_ema < 30.0f || force_full) bodies_update(t);
    body_rects();
    {   // the moon disc is drawn over the sky color itself, so when a sky row changes color the moon's square must be sent too
        bool sky_changed = false;
        for (int k = IDX_SKY / 8; k < (IDX_SKY + 63) / 8 + 1 && !sky_changed; k++) sky_changed = chg_bits[k] != 0;
        if (sky_changed && moon_a > 0.01f) add_span(moon_x - RMM, moon_y - RMM, moon_x + RMM + 1, moon_y + RMM + 1);
    }
    if (state == ST_TITLE) { mark_rect(SW / 2 - 160, 14, SW / 2 + 160, 258); last_panels[0] = -1; }
    else if (state == ST_PAUSE) { /* nothing of the game is drawn */ }
    else {
        board_rects();
        if (state == ST_OVER) mark_rect(SW / 2 - 120, SH / 2 + 52, SW / 2 + 120, SH / 2 + 76);
        if (hud != last_hud_sig) { int a, b, c, e; panel_r(&a, &b, &c, &e); add_span(a, b, c + 1, e + 1); }
        if (wsig != last_wsig) { int a, b, c, e; panel_l(&a, &b, &c, &e); add_span(a, b, c + 1, e + 1); }
        if (banner_t > 0) mark_rect((bx0 + bx1) / 2 - 130, by0 + 10, (bx0 + bx1) / 2 + 130, by0 + 110);
    }
    last_hud_sig = hud; last_wsig = wsig; last_state = state; last_menu_sig = msig;
    memcpy(prev_r, cur_r, sizeof(Rect) * (size_t)ncur);
    nprev = ncur;
    force_full = false;
    for (int b = 0; b < NBANDS; b++) {
        int t = 0;
        while (t < NT) {
            if (span_x0[b][t] >= span_x1[b][t]) { t++; continue; }
            int xa = span_x0[b][t], xb = span_x1[b][t];
            while (t + 1 < NT && span_x0[b][t + 1] < span_x1[b][t + 1]) { t++; xb = span_x1[b][t]; }   // neighbouring tiles go as one send
            t++;
            compose_span(b, xa, xb, t_anim, sendbuf);
            emit_rect(xa, b * BH, xb - xa, BH, sendbuf);
        }
    }
}

#undef state
#undef phase
#undef bw
#undef bx0
#undef by0
#undef bx1
#undef by1
#undef board
#undef cur
#undef nextq
#undef row_flash
#undef level
#undef lines_total
#undef words_total
#undef score
#undef hiscore
#undef banner
#undef banner_t
#undef banner_life
#undef banner_pts
#undef lvl_text
#undef lvl_t
#undef menu_sel
#undef menu_from
#undef over_t
#undef word_idx
#undef speed_idx
