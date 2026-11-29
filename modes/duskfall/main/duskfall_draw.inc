// Drawing for Duskfall. Included by duskfall.c.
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
#define RB 7                 // width of the cloth ribbon round the board

static uint16_t blk[NHUE][CELL * CELL];
static uint8_t blk_a[CELL * CELL];
static uint16_t *bg_cache;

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
            *p = blend565(*p, col, 30);
        }
    }
    if (ch) draw_glyph(a11_font_get(0, true), ch, x + (cs - 6) / 2, y + (cs - 12) / 2, hue_dark_text(hue) ? rgb(14, 18, 38) : rgb(255, 255, 255), 32);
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

// ---------- the scenery, drawn into the cache one band at a time. No fireflies, weather or shooting stars here, those move too fast for a cache.
static void draw_bg_band(float t) {
    for (int y = band_y0; y < band_y1; y++) {
        uint16_t *row = &PIX(0, y);
        const uint8_t *m = &scene_map[y * SW];
        const uint16_t *sk = skyrow[y];
        for (int x = 0; x < SW; x++) row[x] = m[x] ? lut[m[x] & 63] : sk[x & 3];
    }
    if (star_vis > 0.02f) {
        for (int i = 0; i < NSTARS; i++) {
            int sy = (int)stars[i].y;
            if (sy < band_y0 - 1 || sy > band_y1) continue;
            int sx = (int)stars[i].x;
            float tw = 0.62f + 0.38f * sinf(t * stars[i].sp + stars[i].ph);
            int v = (int)(stars[i].b * tw * star_vis);
            if (v < 6) continue;
            int r = v, g = v, b = v;
            if (stars[i].tint == 1) { r = v * 9 / 10; b = v; } else if (stars[i].tint == 2) { b = v * 8 / 10; g = v * 95 / 100; }
            if (sy >= band_y0 && sy < band_y1 && sky_at(sx, sy)) PIX(sx, sy) = add565(PIX(sx, sy), r, g, b);
            if (stars[i].b > 200) {
                static const int8_t N[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (int k = 0; k < 4; k++) {
                    int xx = sx + N[k][0], yy = sy + N[k][1];
                    if (yy >= band_y0 && yy < band_y1 && sky_at(xx, yy)) PIX(xx, yy) = add565(PIX(xx, yy), r / 3, g / 3, b / 3);
                }
            }
        }
    }
    if (aurora_on && star_vis > 0.55f && band_y0 < 180) {
        float vis = (star_vis - 0.55f) * 2.2f;
        for (int x = 0; x < SW; x++) {
            float c = aur_c[x], kk = aur_k[x] * vis * 62;
            if (kk < 2) continue;
            for (int y = band_y0; y < band_y1; y++) {
                float dy = (y - c) * (1.0f / 26.0f);
                float d2 = dy * dy;
                float k = 1.0f / (1.0f + d2 * d2);
                if (dy < 0) k *= 0.6f + 0.4f * clampf(1 + dy / 2.2f, 0, 1);
                int v = (int)(k * kk);
                if (v < 2 || !sky_at(x, y)) continue;
                float h = aur_hue + (y - c) * 0.004f;
                int r = (int)(v * (0.25f + 0.7f * (h > 0.55f ? 1 : 0.2f))), g = v, b = (int)(v * (0.5f + 0.5f * h));
                PIX(x, y) = add565(PIX(x, y), r, g, b);
            }
        }
    }
    if (moon_vis > 0.02f) {
        int R = moon_R, N = 2 * R + 1, H = (int)(R * 2.3f);
        for (int y = band_y0; y < band_y1; y++) {
            int dy = y - moon_cy;
            if (dy < -H || dy > H) continue;
            for (int x = moon_cx - H; x <= moon_cx + H; x++) {
                if (x < 0 || x >= SW) continue;
                int dx = x - moon_cx;
                float d = sqrtf((float)(dx * dx + dy * dy));
                if (d > H) continue;
                int v = 0;
                if (d >= R) { float q = (d - R) / (float)(H - R); v = (int)(34 * moon_vis * (1 - q) * (1 - q)); }
                if (d <= R && abs(dx) <= R && abs(dy) <= R) {
                    int a = moon_spr[(dy + R) * N + (dx + R)];
                    if (a && sky_at(x, y)) {
                        int al = (int)(a * moon_vis) >> 3;
                        PIX(x, y) = blend565(add565(PIX(x, y), 18, 20, 24), rgb(244, 238, 216), al > 32 ? 32 : al);
                    }
                    continue;
                }
                if (v > 1 && sky_at(x, y)) PIX(x, y) = add565(PIX(x, y), v * 5 / 6, v * 5 / 6, v);
            }
        }
    }
    for (int i = 0; i < ncloud; i++) {
        int cy = (int)clouds[i].y;
        if (cy + 60 < band_y0 || cy - 60 >= band_y1) continue;
        int x0 = (int)clouds[i].x - 100, x1 = (int)clouds[i].x + 100;
        if (x0 < 0) x0 = 0;
        if (x1 > SW) x1 = SW;
        float lr = sk_hor[0] * 0.6f + 40, lg = sk_hor[1] * 0.6f + 40, lb = sk_hor[2] * 0.6f + 48;
        uint16_t cc = rgb((int)lr, (int)lg, (int)lb);
        for (int y = band_y0; y < band_y1; y++) {
            if (y < cy - 40 || y > cy + 40) continue;
            for (int x = x0; x < x1; x++) {
                float a = 0;
                for (int j = 0; j < 4; j++) {
                    float dx = (x - clouds[i].x - clouds[i].ox[j]) / clouds[i].rx[j], dy = (y - cy - clouds[i].oy[j]) / clouds[i].ry[j];
                    float d2 = dx * dx + dy * dy;
                    if (d2 < 1) a += (1 - d2) * (1 - d2);
                }
                if (a < 0.03f || !sky_at(x, y)) continue;
                int al = (int)(clampf(a, 0, 1) * clouds[i].dens * 32 * (0.4f + 0.6f * sk_amb));
                if (al) PIX(x, y) = blend565(PIX(x, y), cc, al);
            }
        }
    }
    if (water_y < SH && moon_vis > 0.1f) {   // the moon on the water
        for (int y = band_y0 > water_y ? band_y0 : water_y; y < band_y1; y++) {
            float dd = (float)(y - water_y);
            float cx = moon_cx + 2.5f * sinf(y * 0.7f + t * 1.1f);
            float hw = 3 + dd * 0.22f + moon_R * 0.25f;
            float fade = moon_vis * (1 - dd / (SH - water_y)) * 0.8f;
            float rip = 0.45f + 0.55f * sinf(y * 1.9f + t * 1.6f + sinf(y * 0.3f) * 4);
            if (rip < 0.25f) continue;
            for (int x = (int)(cx - hw); x <= (int)(cx + hw); x++) {
                if (x < 0 || x >= SW) continue;
                float q = 1 - fabsf(x - cx) / hw;
                int v = (int)(90 * fade * q * rip);
                if (v > 2) PIX(x, y) = add565(PIX(x, y), v, v, v * 9 / 10);
            }
        }
    }
}

// ---------- things that move over the scenery, drawn fresh each frame
static int flies_shown(void) { return quality == 0 ? nfly : quality == 1 ? (nfly > 1 ? 1 : nfly) : 0; }
static void draw_flies(void) {
    for (int i = 0; i < flies_shown(); i++) {
        float s = sinf(flies[i].ph);
        float b = s > 0 ? s * s * s : 0;
        b = clampf(b + fly_excite * 0.45f * (0.5f + 0.5f * sinf(flies[i].ph * 2.3f)), 0, 1);
        if (b < 0.04f) continue;
        int cy = (int)flies[i].y;
        if (cy + 7 < band_y0 || cy - 7 >= band_y1) continue;
        const float *c = FLYC[fly_variant][flies[i].col];
        add_glow((int)flies[i].x, cy, (int)c[0], (int)c[1], (int)c[2], (int)(b * 256));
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
        else { px = tipx + i; py = cy - abs(i) - j; }
        if (py < band_y0 || py >= band_y1 || !in_clip(px)) continue;
        uint16_t *p = &PIX(px, py);
        *p = blend565(*p, col, a);
    }
}

// ---------- the board, with its cloth ribbon and the lights that show a key was pressed
static void draw_ribbon_and_lights(void) {
    int top = by0 - 5, bot = by1 + RB - 1;
    fabric_rect(bx0 - RB, top, bx0, bot, fab_ribbon, 31, 26, false);
    fabric_rect(bx1, top, bx1 + RB, bot, fab_ribbon, 31, 26, false);
    fabric_rect(bx0 - RB, top, bx1 + RB, by0, fab_ribbon, 31, 26, false);
    fabric_rect(bx0 - RB, by1, bx1 + RB, bot, fab_ribbon, 31, 26, false);
    shade_rect(bx0 - 1, by0, 1, by1 - by0, 0, 18);
    shade_rect(bx1, by0, 1, by1 - by0, 0, 18);
    const Shape *s = &shapes[cur.shape];
    bool live = state == ST_PLAY && phase == PH_DROP;
    int ycen = by0 + (cur.py * 2 + s->h[cur.rot]) * CELL / 2, xcen = bx0 + (cur.px * 2 + s->w[cur.rot]) * CELL / 2;
    if (ycen < by0 + 10) ycen = by0 + 10;
    if (ycen > by1 - 10) ycen = by1 - 10;
    if (xcen < bx0 + 10) xcen = bx0 + 10;
    if (xcen > bx1 - 10) xcen = bx1 - 10;
    if (S.fx_l > 0.02f) {
        uint16_t c = S.fx_l_bad ? rgb(255, 96, 88) : rgb(255, 244, 200);
        int a = (int)(S.fx_l * 30);
        shade_rect(bx0 - RB, by0, RB, by1 - by0, c, a * 8 / 32);
        if (live) draw_tri(bx0 - RB + 1, ycen, 5, 0, c, a);
    }
    if (S.fx_r > 0.02f) {
        uint16_t c = S.fx_r_bad ? rgb(255, 96, 88) : rgb(255, 244, 200);
        int a = (int)(S.fx_r * 30);
        shade_rect(bx1, by0, RB, by1 - by0, c, a * 8 / 32);
        if (live) draw_tri(bx1 + RB - 2, ycen, 5, 1, c, a);
    }
    if (S.fx_d > 0.02f) {
        uint16_t c = rgb(200, 236, 255);
        int a = (int)(S.fx_d * 30);
        shade_rect(bx0, by1, bx1 - bx0, RB - 1, c, a * 8 / 32);
        if (live) draw_tri(xcen, by1 + RB - 3, 4, 2, c, a);
    }
}

static void draw_board_band(float t) {
    draw_ribbon_and_lights();
    shade_rect(bx0, by0, bw * CELL, BROWS * CELL, rgb(2, 4, 12), 17);   // glass behind the blocks
    for (int y = by0 + CELL; y < by1; y += CELL) {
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
        if (S.ghost_y > cur.py) for (int i = 0; i < s->n; i++) draw_outline(bx0 + (cur.px + s->c[cur.rot][i].x) * CELL, by0 + (S.ghost_y + s->c[cur.rot][i].y) * CELL, cur.hue, 10);
        for (int i = 0; i < s->n; i++) {
            int px = bx0 + (cur.px + s->c[cur.rot][i].x) * CELL + sx, py = by0 + (int)((cur.py + s->c[cur.rot][i].y + frac) * CELL);
            if (cur.bomb) draw_bomb(px, py, t, 32); else draw_block(px, py, cur.hue, cur.letters[i], wh, 32);
        }
    }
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
static void panel_l(int *x0, int *y0, int *x1, int *y1) { *x1 = bx0 - RB - 6; *x0 = *x1 - 92; if (*x0 < 2) *x0 = 2; *y0 = 6; *y1 = 258; }
static void panel_r(int *x0, int *y0, int *x1, int *y1) {
    *x0 = bx1 + RB + 6; *x1 = *x0 + 92; if (*x1 > SW - 4) *x1 = SW - 4;
    int h = 34;
    for (int n = 0; n < 3; n++) h += shapes[nextq[n].shape].h[nextq[n].rot] * 13 + 12;
    *y0 = 6; *y1 = 6 + h;
}

static void draw_hud_band(void) {
    uint16_t dim = rgb(196, 206, 232), br = rgb(246, 248, 255);
    int px0, py0, px1, py1;
    panel_l(&px0, &py0, &px1, &py1);
    fabric_rect(px0, py0, px1, py1, fab_panel, 30, 22, true);
    int lx = px0 + 9;
    draw_text_sh(F_S, lx, 12, "LEVEL", dim, 30);
    draw_text_sh(F_L, lx, 24, fmt_int(level), br, 32);
    uint16_t nc = lvl_t > 0 ? rgb(255, 226, 150) : rgb(176, 188, 220);   // the place name glows for a few seconds when a level begins
    char l1[20], l2[20];
    const char *sp = strchr(S.scene_name, ' ');
    snprintf(l1, sizeof l1, "%.*s", sp ? (int)(sp - S.scene_name) : 12, S.scene_name);
    snprintf(l2, sizeof l2, "%s", sp ? sp + 1 : "");
    draw_text_sh(F_S, px0 + 5, 60, l1, nc, 30);
    draw_text_sh(F_S, px0 + 5, 73, l2, nc, 30);
    draw_text_sh(F_S, lx, 100, "SCORE", dim, 30);
    draw_text_sh(F_M, lx, 114, fmt_int(score), br, 32);
    draw_text_sh(F_S, lx, 142, "LINES", dim, 30);
    draw_text_sh(F_M, lx, 156, fmt_int(lines_total), br, 32);
    draw_text_sh(F_S, lx, 182, "WORDS", dim, 30);
    draw_text_sh(F_M, lx, 196, fmt_int(words_total), br, 32);
    draw_text_sh(F_S, lx, 222, "BEST", dim, 30);
    draw_text_sh(F_M, lx, 236, fmt_int(score > hiscore ? score : hiscore), br, 32);
    panel_r(&px0, &py0, &px1, &py1);
    fabric_rect(px0, py0, px1, py1, fab_panel, 30, 22, true);
    int rx = px0 + 6;
    draw_text_sh(F_S, rx, 14, "NEXT", dim, 30);
    int y = 32;
    for (int n = 0; n < 3; n++) {
        const Piece *p = &nextq[n];
        const Shape *s = &shapes[p->shape];
        int cs = 13;
        for (int i = 0; i < s->n; i++) draw_mini(rx + s->c[p->rot][i].x * cs, y + s->c[p->rot][i].y * cs, cs, p->hue, p->bomb ? 0 : p->letters[i], p->bomb);
        y += s->h[p->rot] * cs + 12;
    }
    if (banner_t > 0 && banner[0]) {   // the word that just cleared, big, fading
        float f = banner_t / banner_life;
        int a = (int)(32 * clampf(f * 3, 0, 1));
        char pts[16];
        snprintf(pts, sizeof pts, "+%d", banner_pts);
        const a11_font_t *bf = text_w(F_L, banner) > bw * CELL - 8 ? F_M : F_L;   // a narrow board gets the smaller letters
        int cx = (bx0 + bx1) / 2, by = by0 + 28 - (int)((1 - f) * 14), bh = bf->h;
        shade_rect(cx - text_w(bf, banner) / 2 - 8, by - 4, text_w(bf, banner) + 16, bh + 38, rgb(2, 4, 12), a * 18 / 32);
        draw_text_center_sh(bf, cx, by, banner, rgb(255, 236, 170), a);
        if (banner_pts >= 0) draw_text_center_sh(F_M, cx, by + bh + 4, pts, rgb(255, 214, 120), a * 26 / 32);
    }
}

static void draw_title_band(float t) {
    int cx = SW / 2;
    fabric_rect(cx - 160, 14, cx + 160, 258, fab_panel, 31, 24, true);
    shade_rect(cx - 150, 24, 300, 224, rgb(2, 4, 12), 15);
    const char *title = "DUSKFALL";
    for (int i = 0; title[i]; i++) {
        float b = 0.85f + 0.15f * sinf(t * 0.9f + i * 0.7f);
        draw_glyph(F_L, title[i], cx - 8 * 20 / 2 + i * 20 + 2, 38, rgb((int)(255 * b), (int)(226 * b), (int)(168 * b)), 32);
    }
    draw_text_center_sh(F_S, cx, 78, "letters fall at dusk", rgb(196, 206, 232), 28);
    int y = 100;
    static const char *LAB[3] = {"Width", "Words", "Speed"};
    for (int i = 0; i < 3; i++) {
        bool sel = menu_sel == i;
        uint16_t col = sel ? rgb(255, 238, 196) : rgb(190, 200, 226);
        draw_text_sh(F_M, cx - 110, y, LAB[i], col, 32);
        char v[24];
        if (i == 0) snprintf(v, sizeof v, "%d", S.bw_next);
        else if (i == 1) { if (WORD_MIN[word_idx] == 0) snprintf(v, sizeof v, "Off"); else snprintf(v, sizeof v, "%d letters+", WORD_MIN[word_idx]); }
        else snprintf(v, sizeof v, "%s", SPEED_NAME[speed_idx]);
        if (sel) { draw_text_sh(F_M, cx + 4, y, "<", col, 32); draw_text_sh(F_M, cx + 118, y, ">", col, 32); }
        draw_text_center_sh(F_M, cx + 61, y, v, col, 32);
        if (i == 0) for (int k = 0; k < S.bw_next; k++) shade_rect(cx - 110 + k * 7 + (14 - S.bw_next) * 3, y + 20, 5, 5, rgb(200, 226, 255), sel ? 26 : 16);
        y += 38;
    }
    bool sel = menu_sel == 3;
    uint16_t pc = sel ? rgb(255, 238, 196) : rgb(190, 200, 226);
    draw_text_center_sh(F_M, cx, y + 6, "Play", pc, 32);
    if (sel) { draw_text_sh(F_M, cx - 44, y + 6, ">", pc, 32); draw_text_sh(F_M, cx + 36, y + 6, "<", pc, 32); }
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
        static const char *ITEM[6] = {"Resume", "Width", "Words", "Speed", "New game", "Mode 1"};
        for (int i = 0; i < 6; i++) {
            bool sel = menu_sel == i;
            bool off = i == 0 && menu_from == ST_OVER;
            uint16_t col = sel ? rgb(255, 238, 196) : rgb(190, 200, 226);
            int y = 86 + i * 28;
            draw_text_sh(F_M, cx - 100, y, ITEM[i], col, off ? 14 : 32);
            char v[24];
            v[0] = 0;
            if (i == 1) snprintf(v, sizeof v, "%d", S.bw_next);
            else if (i == 2) { if (WORD_MIN[word_idx]) snprintf(v, sizeof v, "%d+", WORD_MIN[word_idx]); else snprintf(v, sizeof v, "Off"); }
            else if (i == 3) snprintf(v, sizeof v, "%s", SPEED_NAME[speed_idx]);
            if (v[0]) draw_text_center_sh(F_M, cx + 64, y, v, col, 32);
            if (i == 1 && S.bw_next != bw) draw_text_center_sh(F_S, cx + 64, y + 15, "next game", rgb(160, 172, 200), 26);
            if (sel) { draw_text_sh(F_M, cx - 118, y, ">", col, 32); if (i >= 1 && i <= 3) { draw_text_sh(F_M, cx + 20, y, "<", col, 32); draw_text_sh(F_M, cx + 100, y, ">", col, 32); } }
        }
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
static int bg_next_band;
static uint32_t last_hud_sig;
static int last_state = -1, last_menu_sig;
static uint16_t *sendbuf;
static int last_panels[8] = {-1};
static float last_fade = 1.0f, qfade = 1.0f;   // the fade moves in sixteenth steps so a screen is not sent for every tiny change
static int last_quality, bg_tick;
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
    draw_flies();
    draw_weather();
    draw_shoot();
    if (state != ST_TITLE) draw_board_band(t);
    draw_effects_band();
    if (state == ST_TITLE) draw_title_band(t); else draw_hud_band();
    draw_overlay_band(t);
}
static void compose_span(int b, int x0, int x1, float t, uint16_t *out) {   // out is a packed rectangle, or NULL to leave the result in the band
    band_y0 = b * BH; band_y1 = band_y0 + BH;
    clip_x0 = x0; clip_x1 = x1;
    for (int y = band_y0; y < band_y1; y++) memcpy(&PIX(x0, y), &bg_cache[y * SW + x0], (size_t)(x1 - x0) * 2);
    if (qfade < 0.999f) {   // the light goes down and comes back when a new land begins
        int a = (int)(qfade * 32);
        for (int y = band_y0; y < band_y1; y++) for (int x = x0; x < x1; x++) PIX(x, y) = blend565(0, PIX(x, y), a);
    }
    draw_all(t);
    if (out) for (int y = 0; y < BH; y++) {
        const uint16_t *src = &PIX(x0, band_y0 + y);
        uint16_t *dst = out + y * (x1 - x0);
        for (int x = 0; x < x1 - x0; x++) dst[x] = __builtin_bswap16(src[x]);
    }
}
static bool bg_refresh_band(int b, float t, int *cx0, int *cx1) {   // true when the band looks different now, and which columns differ
    band_y0 = b * BH; band_y1 = band_y0 + BH;
    clip_x0 = 0; clip_x1 = SW;
    draw_bg_band(t);
    int lo = SW, hi = -1;
    uint16_t *old = &bg_cache[band_y0 * SW];
    for (int y = 0; y < BH; y++) {
        const uint16_t *a = old + y * SW, *n = bb + y * SW;
        int x = 0;
        while (x < SW && a[x] == n[x]) x++;
        if (x < SW) { if (x < lo) lo = x; int e = SW - 1; while (e > x && a[e] == n[e]) e--; if (e > hi) hi = e; }
    }
    if (hi < 0) return false;
    memcpy(old, bb, (size_t)SW * BH * 2);
    *cx0 = lo; *cx1 = hi + 1;
    return true;
}

static void part_rects(void) {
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
static void board_rects(void) {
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
            int px = bx0 + (cur.px + s->c[cur.rot][i].x) * CELL + sx, py = by0 + (int)((cur.py + s->c[cur.rot][i].y + frac) * CELL);
            x0 = px < x0 ? px : x0; y0 = py < y0 ? py : y0; x1 = px + CELL > x1 ? px + CELL : x1; y1 = py + CELL > y1 ? py + CELL : y1;
            int gx = bx0 + (cur.px + s->c[cur.rot][i].x) * CELL, gy = by0 + (S.ghost_y + s->c[cur.rot][i].y) * CELL;
            gx0 = gx < gx0 ? gx : gx0; gy0 = gy < gy0 ? gy : gy0; gx1 = gx + CELL > gx1 ? gx + CELL : gx1; gy1 = gy + CELL > gy1 ? gy + CELL : gy1;
        }
        mark_rect(x0 - 3, y0 - 3, x1 + 4, y1 + 3);
        if (S.ghost_y > cur.py) mark_rect(gx0, gy0, gx1, gy1);
    }
    if (S.fx_l > 0.02f) mark_rect(bx0 - RB, by0 - 5, bx0, by1 + RB);
    if (S.fx_r > 0.02f) mark_rect(bx1, by0 - 5, bx1 + RB, by1 + RB);
    if (S.fx_d > 0.02f) mark_rect(bx0 - RB, by1, bx1 + RB, by1 + RB);
}

static void render_frame(float t_anim) {
    float t = t_anim;
    F_S = a11_font_get(0, false); F_M = a11_font_get(1, true); F_L = a11_font_get(5, true);
    scene_prepare(t);
    spans_clear();
    uint32_t hud = (uint32_t)level * 31u + (uint32_t)score * 7u + (uint32_t)lines_total * 131u + (uint32_t)words_total * 17u + (uint32_t)hiscore * 3u + (uint32_t)bw;
    for (const char *c = S.scene_name; *c; c++) hud = hud * 31u + (uint32_t)*c;
    hud += lvl_t > 0 ? 7777u : 0u;
    for (int n = 0; n < 3; n++) hud = hud * 33u + nextq[n].shape * 5u + nextq[n].rot * 3u + nextq[n].hue + nextq[n].letters[0] * 7u + nextq[n].letters[1] * 11u + nextq[n].letters[2] * 13u + nextq[n].bomb;
    int msig = state == ST_MENU ? menu_sel * 1000 + S.bw_next * 10 + word_idx + speed_idx * 100 + 100000 * (menu_from + 1) : 0;
    qfade = scene_fade >= 0.999f ? 1.0f : floorf(scene_fade * 16.0f) / 16.0f;
    bool full = force_full || r_overflow || state != last_state || msig != last_menu_sig || bg_all_dirty || qfade != last_fade || quality != last_quality;
    last_fade = qfade; last_quality = quality;
    if (state == ST_OVER && over_t < 6) full = true;   // the end screen fades in and its prompt breathes
    // the scenery, a couple of bands per frame
    int cx0, cx1;
    if (bg_all_dirty || force_full) { for (int b = 0; b < NBANDS; b++) bg_refresh_band(b, t, &cx0, &cx1); bg_all_dirty = false; full = true; }
    else {   // one band now and then, less often as the play gets busier, so the scenery never takes time from the keys
        static const int EVERY[4] = {1, 3, 10, 20};
        if (++bg_tick >= EVERY[quality]) {
            bg_tick = 0;
            if (bg_refresh_band(bg_next_band, t, &cx0, &cx1)) add_span(cx0, bg_next_band * BH, cx1, bg_next_band * BH + BH);
            bg_next_band = (bg_next_band + 1) % NBANDS;
        }
    }
    if (full) add_span(0, 0, SW, SH);
    for (int i = 0; i < nprev; i++) add_span(prev_r[i].x0, prev_r[i].y0, prev_r[i].x1, prev_r[i].y1);
    ncur = 0; r_overflow = false;
    part_rects();
    if (state == ST_TITLE) { mark_rect(SW / 2 - 160, 14, SW / 2 + 160, 258); last_panels[0] = -1; }
    else {
        board_rects();
        if (state == ST_OVER) mark_rect(SW / 2 - 120, SH / 2 + 52, SW / 2 + 120, SH / 2 + 76);
        if (hud != last_hud_sig) {   // the panels are not drawn every frame, so where they were is remembered here
            int a, b, c, d;
            if (last_panels[0] >= 0) { mark_rect(last_panels[0], last_panels[1], last_panels[2], last_panels[3]); mark_rect(last_panels[4], last_panels[5], last_panels[6], last_panels[7]); }
            panel_l(&a, &b, &c, &d); mark_rect(a, b, c + 1, d + 1); last_panels[0] = a; last_panels[1] = b; last_panels[2] = c + 1; last_panels[3] = d + 1;
            panel_r(&a, &b, &c, &d); mark_rect(a, b, c + 1, d + 1); last_panels[4] = a; last_panels[5] = b; last_panels[6] = c + 1; last_panels[7] = d + 1;
        }
        if (banner_t > 0) mark_rect((bx0 + bx1) / 2 - 130, by0 + 10, (bx0 + bx1) / 2 + 130, by0 + 110);
    }
    last_hud_sig = hud; last_state = state; last_menu_sig = msig;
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
