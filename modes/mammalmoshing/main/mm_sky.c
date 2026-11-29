// The sky. A day is DAY_SECONDS of real time. Day length follows the season, the Moon goes through eight phases and rises
// later each day, the weather changes through the day, and everything on the ground is tinted by the light of the moment.
// The sky strip at the top of the screen is a small picture made of half blocks, two picture rows to a text row.
#include "mm.h"

Sky SKY;
const char *const SEASON_NAME[] = {"Spring", "Summer", "Autumn", "Winter"};
const char *const WX_NAME[] = {"Clear", "Cloudy", "Rain", "Storm", "Fog", "Snow"};

static float clampf(float v, float a, float b) { return v < a ? a : v > b ? b : v; }
static float lerpf(float a, float b, float t) { return a + (b - a) * t; }
static float smooth(float a, float b, float v) { float t = clampf((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t); }

static void recompute_clock(void) {
    SKY.season = (SKY.day / SEASON_DAYS) % 4;
    SKY.dom = SKY.day % SEASON_DAYS;
    float dayf = (float)(SKY.day % YEAR_DAYS) + SKY.hour / 24.0f;
    float dl = 12.0f + 2.7f * sinf(6.2831853f * (dayf - 6.0f) / YEAR_DAYS);   // longest in the middle of summer, shortest in the middle of winter
    SKY.sunrise = 12.0f - dl / 2; SKY.sunset = 12.0f + dl / 2;
    float amp = 0.62f + 0.38f * (dl - 9.3f) / 5.4f;
    if (SKY.hour >= SKY.sunrise && SKY.hour <= SKY.sunset) SKY.sun_el = sinf(3.14159265f * (SKY.hour - SKY.sunrise) / (SKY.sunset - SKY.sunrise)) * amp;
    else {
        float nh = SKY.hour >= SKY.sunset ? SKY.hour - SKY.sunset : SKY.hour + 24 - SKY.sunset;
        SKY.sun_el = -sinf(3.14159265f * nh / (24.0f - dl)) * 0.6f;
    }
    SKY.moon_phase = fmodf((float)SKY.day + SKY.hour / 24.0f, (float)MOON_DAYS) / (float)MOON_DAYS;
    float dh = SKY.hour - (12.0f + SKY.moon_phase * 24.0f);
    dh = fmodf(dh + 36.0f, 24.0f) - 12.0f;
    SKY.moon_el = cosf(6.2831853f * dh / 24.0f) * 0.9f - 0.15f;
}

static const int8_t WXP[4][6] = {   // chance of each weather by season, percent: clear cloudy rain storm fog snow
    {40, 25, 25, 3, 7, 0}, {55, 20, 12, 8, 5, 0}, {30, 28, 22, 2, 15, 3}, {30, 28, 0, 0, 8, 34}};

static int pick_weather(void) {
    int tot = 0;
    for (int i = 0; i < WX_N; i++) tot += WXP[SKY.season][i];
    int r = irnd(0, tot - 1);
    for (int i = 0; i < WX_N; i++) { r -= WXP[SKY.season][i]; if (r < 0) return i; }
    return WX_CLEAR;
}

void sky_init(int day, float hour) {
    memset(&SKY, 0, sizeof SKY);
    SKY.day = day; SKY.hour = hour;
    recompute_clock();
    SKY.wx = pick_weather();
    SKY.wx_next = pick_weather();
    SKY.wx_left = 2.0f + frnd() * 6.0f;
    static const float COV[WX_N] = {0.12f, 0.72f, 0.9f, 1.0f, 0.55f, 0.85f};
    SKY.cover = COV[SKY.wx];
    SKY.wetness = (SKY.wx == WX_RAIN || SKY.wx == WX_SNOW) ? 0.8f : SKY.wx == WX_STORM ? 1.0f : 0;
    SKY.wind = 0.3f + frnd() * 0.5f;
}

int daypart(void) {
    float h = SKY.hour;
    if (h >= SKY.sunrise - 1.0f && h < SKY.sunrise + 1.5f) return DP_DAWN;
    if (h >= SKY.sunrise + 1.5f && h < SKY.sunset - 1.5f) return DP_DAY;
    if (h >= SKY.sunset - 1.5f && h < SKY.sunset + 1.0f) return DP_DUSK;
    return DP_NIGHT;
}

typedef struct { float e, r, g, b; } Key;
static void keyed(const Key *k, int n, float e, float *r, float *g, float *b) {
    if (e <= k[0].e) { *r = k[0].r; *g = k[0].g; *b = k[0].b; return; }
    for (int i = 1; i < n; i++) if (e <= k[i].e) {
        float t = (e - k[i - 1].e) / (k[i].e - k[i - 1].e);
        *r = lerpf(k[i - 1].r, k[i].r, t); *g = lerpf(k[i - 1].g, k[i].g, t); *b = lerpf(k[i - 1].b, k[i].b, t);
        return;
    }
    *r = k[n - 1].r; *g = k[n - 1].g; *b = k[n - 1].b;
}
static const Key LIGHT_K[] = {{-0.35f, .27f, .33f, .58f}, {-0.12f, .40f, .42f, .68f}, {0.0f, .98f, .58f, .48f}, {0.12f, 1.0f, .78f, .62f}, {0.35f, 1.0f, .95f, .88f}, {0.7f, 1, 1, 1}};
static const Key ZEN_K[] = {{-0.35f, 5, 8, 26}, {-0.12f, 16, 20, 58}, {0.0f, 50, 60, 130}, {0.10f, 70, 110, 200}, {0.35f, 70, 130, 225}, {0.7f, 55, 120, 225}};
static const Key HOR_K[] = {{-0.35f, 14, 20, 52}, {-0.12f, 60, 50, 110}, {0.0f, 255, 140, 85}, {0.10f, 250, 190, 130}, {0.35f, 160, 205, 245}, {0.7f, 150, 200, 245}};

void sky_update(float dt) {
    SKY.hour += dt * 24.0f / DAY_SECONDS;
    while (SKY.hour >= 24.0f) { SKY.hour -= 24.0f; SKY.day++; }
    recompute_clock();
    // weather
    SKY.wx_left -= dt * 24.0f / DAY_SECONDS;
    if (SKY.wx_left <= 0) {
        int old = SKY.wx;
        SKY.wx = SKY.wx_next;
        do SKY.wx_next = pick_weather(); while (SKY.wx_next == SKY.wx && irnd(0, 2) > 0);
        SKY.wx_left = 3.0f + frnd() * 8.0f;
        if ((old == WX_RAIN || old == WX_STORM) && (SKY.wx == WX_CLEAR || SKY.wx == WX_CLOUDY) && SKY.sun_el > 0.08f && SKY.sun_el < 0.7f) SKY.rainbow = 1.0f;
        SKY.wind = 0.15f + frnd() * 0.85f;
    }
    static const float COV[WX_N] = {0.12f, 0.72f, 0.9f, 1.0f, 0.55f, 0.85f};
    SKY.cover += (COV[SKY.wx] - SKY.cover) * clampf(dt * 0.25f, 0, 1);
    float wet = (SKY.wx == WX_RAIN || SKY.wx == WX_SNOW) ? 0.8f : SKY.wx == WX_STORM ? 1.0f : 0;
    SKY.wetness += (wet - SKY.wetness) * clampf(dt * 0.4f, 0, 1);
    if (SKY.rainbow > 0) SKY.rainbow -= dt * 24.0f / DAY_SECONDS / 1.5f;
    if (SKY.rainbow < 0 || SKY.sun_el < 0.04f) SKY.rainbow = 0;
    // lightning
    if (SKY.flash > 0) SKY.flash -= dt * 2.4f;
    if (SKY.flash < 0) SKY.flash = 0;
    if (SKY.wx == WX_STORM && SKY.flash <= 0 && frnd() < dt * 0.15f) SKY.flash = 1.0f;
    // light on the ground
    float r, g, b;
    keyed(LIGHT_K, 6, SKY.sun_el, &r, &g, &b);
    SKY.night = clampf((0.04f - SKY.sun_el) / 0.22f, 0, 1);
    if (SKY.moon_el > 0 && SKY.night > 0) {
        float full = 1.0f - fabsf(SKY.moon_phase - 0.5f) * 2.0f;   // 1 at full moon
        float m = 0.05f * full * SKY.night * clampf(SKY.moon_el * 2, 0, 1);
        r += m * 0.8f; g += m * 0.9f; b += m * 1.2f;
    }
    float dim = 1.0f, gray = 0;
    switch (SKY.wx) {
        case WX_CLOUDY: dim = 0.90f; gray = 0.20f; break;
        case WX_RAIN: dim = 0.80f; gray = 0.35f; break;
        case WX_STORM: dim = 0.62f; gray = 0.5f; break;
        case WX_FOG: dim = 0.88f; gray = 0.45f; break;
        case WX_SNOW: dim = 0.90f; gray = 0.25f; break;
        default: break;
    }
    float k = SKY.cover; (void)k;
    float mix = SKY.wx == WX_CLEAR ? 0 : 1;
    dim = lerpf(1.0f, dim, mix); gray *= mix;
    float lum = (r + g + b) / 3;
    r = lerpf(r, lum, gray) * dim; g = lerpf(g, lum, gray) * dim; b = lerpf(b, lum, gray) * dim;
    if (SKY.flash > 0) { r += SKY.flash * 0.5f; g += SKY.flash * 0.5f; b += SKY.flash * 0.6f; }
    SKY.lr = (int)(clampf(r, 0, 1.2f) * 256); SKY.lg = (int)(clampf(g, 0, 1.2f) * 256); SKY.lb = (int)(clampf(b, 0, 1.2f) * 256);
}

uint16_t lit(uint16_t c) {
    int r = c_r(c) * SKY.lr >> 8, g = c_g(c) * SKY.lg >> 8, b = c_b(c) * SKY.lb >> 8;
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return RGB(r, g, b);
}
uint16_t lit_glow(uint16_t c) {   // lights that shine at night: windows and lamps. By day they are just colours.
    float n = SKY.night;
    int r = c_r(c), g = c_g(c), b = c_b(c);
    int lr = r * SKY.lr >> 8, lg = g * SKY.lg >> 8, lb = b * SKY.lb >> 8;
    int R = (int)(lr + (r - lr) * n), G = (int)(lg + (g - lg) * n), B = (int)(lb + (b - lb) * n);
    return RGB(R > 255 ? 255 : R, G > 255 ? 255 : G, B > 255 ? 255 : B);
}
const char *moon_name(void) {
    static const char *const N[] = {"New Moon", "Waxing Crescent", "First Quarter", "Waxing Gibbous", "Full Moon", "Waning Gibbous", "Last Quarter", "Waning Crescent"};
    return N[(int)(SKY.moon_phase * 8 + 0.5f) & 7];
}

// ---------- the picture ----------
#define MAXPX_W 100
#define MAXPX_H 40
typedef struct { float r, g, b; } F3;
static F3 pic[MAXPX_H][MAXPX_W];
static uint8_t star_a[MAXPX_H / 2][MAXPX_W];     // star brightness per text cell, 0 none
static uint8_t star_dot[MAXPX_H / 2][MAXPX_W];   // which braille dot

static float vnoise(float x, float y, uint32_t salt) {
    int ix = (int)floorf(x), iy = (int)floorf(y);
    float tx = x - ix, ty = y - iy;
    tx = tx * tx * (3 - 2 * tx); ty = ty * ty * (3 - 2 * ty);
    float a = (hash32((uint32_t)ix, (uint32_t)iy + salt) & 1023) / 1023.0f, b = (hash32((uint32_t)ix + 1, (uint32_t)iy + salt) & 1023) / 1023.0f;
    float c = (hash32((uint32_t)ix, (uint32_t)iy + 1 + salt) & 1023) / 1023.0f, d = (hash32((uint32_t)ix + 1, (uint32_t)iy + 1 + salt) & 1023) / 1023.0f;
    return lerpf(lerpf(a, b, tx), lerpf(c, d, tx), ty);
}
static void blend(int x, int y, float r, float g, float b, float a) {
    if (x < 0 || y < 0 || x >= MAXPX_W || y >= MAXPX_H) return;
    pic[y][x].r = lerpf(pic[y][x].r, r, a); pic[y][x].g = lerpf(pic[y][x].g, g, a); pic[y][x].b = lerpf(pic[y][x].b, b, a);
}

static uint16_t to565(F3 c) { return RGB((int)clampf(c.r, 0, 255), (int)clampf(c.g, 0, 255), (int)clampf(c.b, 0, 255)); }

void sky_draw(Cell *cells, int cols, int rows, int r0, int nrows, float t) {
    int pw = cols > MAXPX_W ? MAXPX_W : cols, ph = nrows * 2 > MAXPX_H ? MAXPX_H : nrows * 2;
    float zr, zg, zb, hr, hg, hb;
    keyed(ZEN_K, 6, SKY.sun_el, &zr, &zg, &zb);
    keyed(HOR_K, 6, SKY.sun_el, &hr, &hg, &hb);
    // weather greys the sky
    float grayk = SKY.wx == WX_CLEAR ? 0.0f : SKY.wx == WX_CLOUDY ? 0.45f : SKY.wx == WX_RAIN ? 0.7f : SKY.wx == WX_STORM ? 0.85f : SKY.wx == WX_FOG ? 0.8f : 0.6f;
    grayk *= clampf(SKY.cover, 0, 1);
    float darken = SKY.wx == WX_STORM ? 0.55f : SKY.wx == WX_RAIN ? 0.75f : SKY.wx == WX_CLOUDY ? 0.9f : 1.0f;
    float sunx = 0, sunpy = 0, moonx = 0, moonpy = 0;
    bool sunup = SKY.sun_el > -0.02f, moonup = SKY.moon_el > 0.0f;
    if (sunup) { float f = clampf((SKY.hour - SKY.sunrise) / (SKY.sunset - SKY.sunrise), 0, 1); sunx = 3 + f * (pw - 7); sunpy = (ph - 2) - clampf(SKY.sun_el, 0, 1) * (ph - 3.5f); }
    if (moonup) { float dh = SKY.hour - (12.0f + SKY.moon_phase * 24.0f); dh = fmodf(dh + 36.0f, 24.0f) - 12.0f; float f = clampf(0.5f + dh / 10.8f, 0, 1); moonx = 3 + f * (pw - 7); moonpy = (ph - 2) - clampf(SKY.moon_el, 0, 1) * (ph - 3.5f); }
    for (int y = 0; y < ph; y++) {
        float v = (y + 0.5f) / ph;
        v = v * v * 0.5f + v * 0.5f;
        for (int x = 0; x < pw; x++) {
            float r = lerpf(zr, hr, v), g = lerpf(zg, hg, v), b = lerpf(zb, hb, v);
            // the glow around the Sun when it is low
            if (sunup && SKY.sun_el < 0.45f) {
                float dx = (x - sunx) * 0.5f, dy = (y - sunpy) * 0.9f, d = sqrtf(dx * dx + dy * dy);
                float gl = (1.0f - smooth(0, 9, d)) * (1.0f - smooth(0.05f, 0.45f, SKY.sun_el)) * 0.75f;
                r = lerpf(r, 255, gl); g = lerpf(g, 150, gl); b = lerpf(b, 80, gl);
            }
            float lum = (r + g + b) / 3;
            r = lerpf(r, lum * 0.9f + 20, grayk) * darken; g = lerpf(g, lum * 0.92f + 20, grayk) * darken; b = lerpf(b, lum * 1.0f + 22, grayk) * darken;
            pic[y][x] = (F3){r, g, b};
        }
    }
    // stars: one braille dot in a cell, so they are small points on the smooth sky
    memset(star_a, 0, sizeof star_a);
    if (SKY.night > 0.05f && SKY.wx != WX_FOG) {
        float vis = SKY.night * (1.0f - SKY.cover * 0.95f);
        int tr = ph / 2;
        for (int i = 0; i < 150; i++) {
            uint32_t h = hash32((uint32_t)i, 4242);
            int cx = (int)(h % (uint32_t)pw), cy = (int)((h >> 10) % (uint32_t)(tr > 1 ? tr - 1 : 1));
            float tw = 0.6f + 0.4f * sinf(t * (1.2f + (h >> 20 & 7) * 0.45f) + (float)i);
            float a = vis * tw * (0.35f + ((h >> 16) & 3) * 0.22f);
            if (a * 255 > star_a[cy][cx]) { star_a[cy][cx] = (uint8_t)(a * 255); star_dot[cy][cx] = (uint8_t)((h >> 24) & 7); }
        }
        // a shooting star now and then
        float cyc = fmodf(t, 37.0f);
        if (cyc < 0.8f && vis > 0.5f) {
            uint32_t h = hash32((uint32_t)(t / 37.0f), 99);
            float sx = (float)(h % (uint32_t)(pw - 12)) + 4 + cyc * 12, sy = (float)((h >> 8) % 3) + cyc * 3.0f;
            for (int k = 0; k < 5; k++) blend((int)(sx - k * 1.8f), (int)(sy - k * 0.45f), 255, 255, 255, vis * (1.0f - k * 0.2f) * (1.0f - cyc) * 0.9f);
        }
    }
    // clouds drift with the wind
    if (SKY.cover > 0.06f) {
        float sx = t * (0.25f + SKY.wind * 0.7f);
        for (int y = 0; y < ph - 1; y++) for (int x = 0; x < pw; x++) {
            float n = vnoise((x + sx) * 0.16f, y * 0.35f, 7) * 0.65f + vnoise((x + sx * 1.3f) * 0.37f, y * 0.7f + 3, 21) * 0.35f;
            float thr = 1.0f - SKY.cover * 0.95f;
            float a = smooth(thr, thr + 0.18f, n);
            if (a <= 0) continue;
            // cloud colour: lit by the sun, pink at the edges of day, dark when it rains
            float cr = 245, cg = 245, cb = 250;
            float low = 1.0f - smooth(0.0f, 0.45f, SKY.sun_el);
            cr = lerpf(cr, 255, low * 0.6f); cg = lerpf(cg, 170, low * 0.7f * (SKY.sun_el > -0.15f)); cb = lerpf(cb, 150, low * 0.7f * (SKY.sun_el > -0.15f));
            float dark = SKY.wx == WX_STORM ? 0.35f : SKY.wx == WX_RAIN ? 0.55f : SKY.wx == WX_CLOUDY ? 0.8f : 0.95f;
            float nl = smooth(-0.3f, 0.1f, SKY.sun_el);
            float amb = 0.15f + 0.85f * nl;
            cr *= dark * amb; cg *= dark * amb; cb *= dark * amb * (1.0f + (1 - nl) * 0.3f);
            cr += 4; cg += 6; cb += 14;
            a *= 0.9f;
            blend(x, y, cr, cg, cb, a);
        }
    }
    // a rainbow, opposite the Sun
    if (SKY.rainbow > 0 && sunup) {
        static const float RB[7][3] = {{240, 60, 60}, {250, 150, 50}, {250, 230, 70}, {80, 200, 90}, {70, 150, 240}, {100, 80, 220}, {170, 90, 220}};
        float cx = pw - sunx, w = pw * 0.30f;
        for (int x = 0; x < pw; x++) {
            float u = (x - cx) / w;
            if (u < -1 || u > 1) continue;
            float yy = (ph - 1) - sqrtf(1 - u * u) * (ph - 2);
            int y = (int)(yy + 0.5f);
            int band = (int)((u * u) * 0 + ((x + (int)(t * 0)) % 1));
            (void)band;
            blend(x, y, RB[(int)(fabsf(u) * 6.99f) % 7][0], RB[(int)(fabsf(u) * 6.99f) % 7][1], RB[(int)(fabsf(u) * 6.99f) % 7][2], 0.55f * clampf(SKY.rainbow * 2, 0, 1));
        }
    }
    // the horizon: hills and treetops made from the town's seed, dark against the light
    {
        float dl = smooth(-0.3f, 0.3f, SKY.sun_el);
        float sr = lerpf(8, 40, dl), sg = lerpf(10, 70, dl), sb = lerpf(22, 55, dl);
        sr = lerpf(sr, 60, (1 - smooth(0.0f, 0.2f, fabsf(SKY.sun_el))) * 0.4f);
        for (int x = 0; x < pw; x++) {
            float hgt = W.sky[(x + 7) % 160] / 7.0f * 2.4f;   // in picture rows
            for (int y = ph - 1; y >= 0; y--) {
                float from_bottom = (float)(ph - 1 - y) + 1.0f;
                if (from_bottom <= hgt + 0.6f) { float a = clampf(hgt + 0.6f - from_bottom + 0.4f, 0, 1); blend(x, y, sr, sg, sb, a); }
            }
        }
    }
    // out to the screen, two picture rows in each text cell
    int sun_c = -1, sun_r = -1;
    if (sunup && SKY.cover < 0.98f) { sun_c = (int)(sunx + 0.5f); sun_r = (int)(sunpy / 2); }
    for (int r = 0; r < nrows; r++) for (int c = 0; c < cols; c++) {
        Cell *cell = &cells[(r0 + r) * cols + c];
        int px = c < pw ? c : pw - 1;
        F3 top = pic[r * 2][px], bot = pic[r * 2 + 1][px];
        cell->cp = 0x2580; cell->fg = to565(top); cell->bg = to565(bot); cell->at = 0;
        if (star_a[r][px] > 12 && fabsf(top.r + top.g + top.b - bot.r - bot.g - bot.b) < 60) {
            static const uint16_t DOTS[8] = {0x2801, 0x2802, 0x2804, 0x2840, 0x2808, 0x2810, 0x2820, 0x2880};
            F3 av = {(top.r + bot.r) / 2, (top.g + bot.g) / 2, (top.b + bot.b) / 2};
            float a = star_a[r][px] / 255.0f;
            cell->bg = to565(av);
            cell->fg = to565((F3){lerpf(av.r, 255, a), lerpf(av.g, 250, a), lerpf(av.b, 225, a)});
            cell->cp = DOTS[star_dot[r][px]];
        }
    }
    // the sun is a glyph, the moon is a little cluster of braille dots with the lit part of its phase
    if (sun_c >= 0 && sun_c < pw && sun_r >= 0 && sun_r < nrows) {
        Cell *cell = &cells[(r0 + sun_r) * cols + sun_c];
        F3 av = {(pic[sun_r * 2][sun_c].r + pic[sun_r * 2 + 1][sun_c].r) / 2, (pic[sun_r * 2][sun_c].g + pic[sun_r * 2 + 1][sun_c].g) / 2, (pic[sun_r * 2][sun_c].b + pic[sun_r * 2 + 1][sun_c].b) / 2};
        float k = 1.0f - SKY.cover * 0.7f;
        cell->cp = 0x263C; cell->bg = to565(av); cell->fg = to565((F3){lerpf(av.r, 255, k), lerpf(av.g, 244, k), lerpf(av.b, 170, k)}); cell->at = AT_BOLD;
    }
    if (moonup && SKY.night > 0.02f) {
        float vis = clampf(SKY.night * 1.5f, 0, 1) * (1.0f - SKY.cover * 0.85f);
        int mc = (int)(moonx + 0.5f) - 1, mr = (int)(moonpy / 2);
        bool waxing = SKY.moon_phase < 0.5f;
        float angle = waxing ? SKY.moon_phase * 6.2831853f : 6.2831853f - SKY.moon_phase * 6.2831853f;
        static const uint8_t BIT[2][4] = {{0x01, 0x02, 0x04, 0x40}, {0x08, 0x10, 0x20, 0x80}};
        for (int cc = 0; cc < 3; cc++) {
            int bits = 0;
            for (int dx = 0; dx < 2; dx++) for (int dy = 0; dy < 4; dy++) {
                float gx = (cc * 2 + dx + 0.5f - 3.0f) / 2.1f, gy = (dy + 0.5f - 2.0f) / 2.1f;
                if (gx * gx + gy * gy > 1.0f) continue;
                float xt = cosf(angle) * sqrtf(fmaxf(0, 1 - gy * gy));
                bool lit_side = waxing ? gx > xt : -gx > xt;
                if (lit_side) bits |= BIT[dx][dy];
            }
            int x = mc + cc;
            if (!bits || x < 0 || x >= pw || mr < 0 || mr >= nrows) continue;
            Cell *cell = &cells[(r0 + mr) * cols + x];
            F3 av = {(pic[mr * 2][x].r + pic[mr * 2 + 1][x].r) / 2, (pic[mr * 2][x].g + pic[mr * 2 + 1][x].g) / 2, (pic[mr * 2][x].b + pic[mr * 2 + 1][x].b) / 2};
            cell->cp = (uint16_t)(0x2800 + bits); cell->bg = to565(av);
            cell->fg = to565((F3){lerpf(av.r, 250, vis), lerpf(av.g, 245, vis), lerpf(av.b, 215, vis)}); cell->at = AT_BOLD;
        }
    }
    (void)rows;
}
