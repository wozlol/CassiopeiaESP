// Start up and the two loops for the cyberdeck, and a test run for a computer. Included by scrabtris.c.
// The rules task runs 100 times a second and takes every key the moment it arrives. The main task draws, about 30 times a second.

#ifndef HOST

#include "status_led.h"
#include "app_bright.h"

static const int BRIGHT[] = {10, 25, 40, 60, 80, 100};
static int bright_idx = 5;
// Same as the other programs: the brightness key steps up, with Ctrl it steps down, and it goes round at both ends.
static void apply_brightness(int idx) {
    bright_idx = idx < 0 ? 5 : idx > 5 ? 0 : idx;
    app_bright_apply(bright_idx);
    status_led_set_brightness(1);   // this program holds the LED at the dimmest level whatever the screen is
}
static void do_power_off(void) {
    display_sleep(true);
    if (!a11_keys_prepare_sleep()) { display_sleep(false); return; }
    status_led_off(true);
    status_led_override(false, 0, 0, 0);   // the back light goes dark first, it keeps its last color through sleep otherwise
    display_power_off();
    a11_keys_deep_sleep();
}
static void emit_rect(int x, int y, int w, int h, uint16_t *buf) { display_draw_pixels(x, y, w, h, buf); }
static void platform_exit(void) {
    if (!app_switch("mode1")) launcher_guard_go_loader();
}
static void platform_loader(void) { launcher_guard_go_loader(); }

static QueueHandle_t keyq;
static void rules_task(void *arg) {
    (void)arg;
    int64_t last = esp_timer_get_time();
    for (;;) {
        a11_event_t ev;
        while (xQueueReceive(keyq, &ev, 0) == pdTRUE) {
            if (ev.down && ev.code == A11_KEY_OFF) { do_power_off(); continue; }
            if (ev.down && app_bright_wake(&bright_idx, ev.code)) { status_led_set_brightness(1); continue; }   // with the backlight off the first key only turns it on
            if (ev.down && ev.code == A11_KEY_BACKLIGHT) { app_bright_button(&bright_idx, a11_keys_down(A11_HID_LEFT_CTRL)); status_led_set_brightness(1); continue; }
            if (ev.code == A11_HID_ESCAPE && a11_keys_down(A11_HID_LEFT_GUI)) continue;   // GUI and Esc held goes to the loader, handled elsewhere
            if (ev.code >= 0xF000) continue;
            key_big = a11_keys_down(A11_HID_LEFT_SHIFT) || a11_keys_down(A11_HID_LEFT_CTRL);
            LOCK();
            game_key(ev.code, ev.down);
            UNLOCK();
        }
        int64_t now = esp_timer_get_time();
        float dt = (now - last) / 1e6f;
        last = now;
        if (dt > 0.05f) dt = 0.05f;
        LOCK();
        game_update(dt);
        UNLOCK();
        vTaskDelay(1);
    }
}

void app_main(void) {
    esp_reset_reason_t why = esp_reset_reason();
    ESP_LOGI(TAG, "reset reason %d", (int)why);
    launcher_guard_start();
    display_init();
    status_led_start();   // battery glow, held at the dimmest level whatever the screen brightness is
    status_led_set_brightness(1);
    settings_init();
    int bi = settings_get("bl", 5);
    bright_idx = bi < 0 || bi > 5 ? 5 : bi;
    display_set_backlight(BRIGHT[bright_idx]);
    scene_map = heap_caps_malloc((size_t)SW * SH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!scene_map) scene_map = heap_caps_malloc((size_t)SW * SH, MALLOC_CAP_8BIT);
    cloud_spr = heap_caps_malloc((size_t)NCLOUD * CLW * CLH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ray_sun = heap_caps_malloc((size_t)(2 * RMS + 1) * (2 * RMS + 1), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    ray_moon = heap_caps_malloc((size_t)(2 * RMM + 1) * (2 * RMM + 1), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bg_idx = heap_caps_malloc((size_t)SW * SH, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!bg_idx) bg_idx = heap_caps_malloc((size_t)SW * SH, MALLOC_CAP_8BIT);
    bb = heap_caps_malloc((size_t)SW * BH * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    sendbuf = heap_caps_malloc((size_t)SW * BH * 2, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    gmx = xSemaphoreCreateMutex();
    if (!scene_map || !bg_idx || !cloud_spr || !ray_sun || !ray_moon || !bb || !sendbuf || !gmx) { ESP_LOGE(TAG, "no memory for the picture"); launcher_guard_go_loader(); return; }
    shapes_init();
    glow_init();
    blocks_init();
    dict_init(words_start);
    rng ^= entropy(); if (!rng) rng = 1;
    srng ^= entropy() * 2654435761u; if (!srng) srng = 1;
    opts_load();
    cw_active = colors_idx ? colors_idx : 1 + (int)(srnd32() % (NCW - 1));
    colorway_build(cw_active);
    bw = bw_next;
    hiscore = settings_get("df_hi", 0);
    layout();
    moon_phase = frand();
    gen_scene(srnd32());
    new_day_time();
    flies_reset();
    display_raw(true);
    keyq = xQueueCreate(32, sizeof(a11_event_t));
    a11_keys_start(keyq);
    xTaskCreatePinnedToCore(rules_task, "duskrules", 6144, NULL, 6, NULL, 1);
    ESP_LOGI(TAG, "ready, %d shapes, %lu free bytes", nshapes, (unsigned long)esp_get_free_heap_size());
    int64_t last = esp_timer_get_time(), fps_t = last;
    float anim_t = 0;
    int frames = 0;
    uint32_t sent_us = 0;
    float ema_ms = 20;
    int64_t q_changed = 0;
    for (;;) {
        int64_t now = esp_timer_get_time();
        float dt = (now - last) / 1e6f;
        last = now;
        if (dt > 0.1f) dt = 0.1f;
        anim_t += dt;
        LOCK();
        sim_effects(dt);
        snap_take();
        UNLOCK();
        scene_regen_step();
        render_frame(anim_t);
        frames++;
        int64_t end = esp_timer_get_time();
        sent_us += (uint32_t)(end - now);
        // the background gives way when the drawing is slow, and always a little more as the levels rise
        ema_ms = ema_ms * 0.9f + 0.1f * (float)(end - now) / 1000.0f;
        frame_ms_ema = ema_ms;
        int qmin = level < 6 ? 0 : level < 10 ? 1 : level < 14 ? 2 : 3;
        if (quality < qmin) quality = qmin;
        else if (ema_ms > 42.0f && quality < 3 && end - q_changed > 2000000) { quality++; q_changed = end; ESP_LOGI(TAG, "background eased to %d, frame %.0f ms", quality, ema_ms); }
        else if (ema_ms < 24.0f && quality > qmin && end - q_changed > 8000000) { quality--; q_changed = end; }
        if (end - fps_t > 10000000) { ESP_LOGI(TAG, "fps %.1f, %lu ms a frame", frames * 1e6f / (end - fps_t), (unsigned long)(sent_us / (uint32_t)frames / 1000)); frames = 0; sent_us = 0; fps_t = end; }
        int64_t spent = end - now;
        vTaskDelay(spent < 28000 ? pdMS_TO_TICKS((28000 - spent) / 1000) + 1 : 1);   // about 30 frames a second, and the rules task always gets its turn
    }
}

#else   // ------------------------------------------------------------ test run on a computer, writes pictures

static uint16_t *host_panel, *host_ref;
static long host_bytes;
static void emit_rect(int x, int y, int w, int h, uint16_t *buf) {
    for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) host_panel[(y + r) * SW + x + c] = __builtin_bswap16(buf[r * w + c]);
    host_bytes += (long)w * h * 2;
}
static void platform_exit(void) {}
static void platform_loader(void) {}
static void save_ppm(const char *dir, const char *name, const uint16_t *fb) {
    char path[512];
    snprintf(path, sizeof path, "%s/%s.ppm", dir, name);
    FILE *f = fopen(path, "wb");
    fprintf(f, "P6\n%d %d\n255\n", SW, SH);
    for (int i = 0; i < SW * SH; i++) {
        uint16_t p = fb[i];
        uint8_t px[3] = {(uint8_t)(((p >> 11) & 31) * 255 / 31), (uint8_t)(((p >> 5) & 63) * 255 / 63), (uint8_t)((p & 31) * 255 / 31)};
        fwrite(px, 1, 3, f);
    }
    fclose(f);
}
static void bot_place(void) {
    const Shape *s = &shapes[cur.shape];
    int best = -1000000, br = cur.rot, bxp = cur.px, bgy = cur.py;
    for (int r = 0; r < 4; r++) for (int x = 0; x + s->w[r] <= bw; x++) {
        if (!fits(&cur, r, x, cur.py)) continue;
        int gy = cur.py;
        while (fits(&cur, r, x, gy + 1)) gy++;
        bool occ[BROWS][MAXW];
        for (int y = 0; y < BROWS; y++) for (int xx = 0; xx < bw; xx++) occ[y][xx] = board[y][xx].ch != 0;
        for (int i = 0; i < s->n; i++) occ[gy + s->c[r][i].y][x + s->c[r][i].x] = true;
        int full = 0, holes = 0, agg = 0;
        for (int y = 0; y < BROWS; y++) { bool f = true; for (int xx = 0; xx < bw; xx++) f &= occ[y][xx]; full += f; }
        for (int xx = 0; xx < bw; xx++) { bool seen = false; for (int y = 0; y < BROWS; y++) { if (occ[y][xx]) { if (!seen) agg += BROWS - y; seen = true; } else if (seen) holes++; } }
        int sc = full * 60 - holes * 14 - agg + irange(0, 3);
        if (sc > best) { best = sc; br = r; bxp = x; bgy = gy; }
    }
    cur.rot = (uint8_t)br; cur.px = (int8_t)bxp; cur.py = (int8_t)bgy; lock_t = 10;
}
#include <time.h>
static double render_us; static long render_n;
static float tsim;
static int mismatches;
static long steady_bytes, steady_frames, wide_frames;
// One frame: the rules run three steps of 1/100 s, the picture is drawn, and the result is checked against a complete redraw.
static void step_frame(bool bot, bool check, const char *dir, const char *snap) {
    static int flipcount;
    if (state == ST_PLAY && phase == PH_DROP && ++flipcount % 41 == 0) game_key(K_ENTER, true);   // now and then a flip, so its slide is drawn and checked too
    for (int i = 0; i < 3; i++) {
        if (state == ST_PLAY && bot && phase == PH_DROP && !cur.bomb && cur.py <= 1) bot_place();
        else if (state == ST_PLAY && bot && phase == PH_DROP && cur.bomb && cur.py <= 1) { cur.px = (int8_t)irange(0, bw - 1); cur.py = BROWS - 1; while (cur.py > 0 && !fits(&cur, cur.rot, cur.px, cur.py)) cur.py--; lock_t = 10; }
        game_update(0.01f);
    }
    tsim += 0.03f;
    sim_effects(0.03f);
    scene_regen_step();
    snap_take();
    long before = host_bytes;
    { struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a); render_frame(tsim); clock_gettime(CLOCK_MONOTONIC, &b); if (state == ST_PLAY && scene_state == 0) { render_us += (b.tv_sec - a.tv_sec) * 1e6 + (b.tv_nsec - a.tv_nsec) / 1e3; render_n++; } }
    if (state == ST_PLAY && scene_state == 0 && check) { steady_bytes += host_bytes - before; steady_frames++; if (host_bytes - before > 200000) wide_frames++; }
    if (check) {   // draw every band whole from the same copy and compare with what the partial sends produced
        for (int b = 0; b < NBANDS; b++) {
            compose_span(b, 0, SW, tsim, NULL);
            memcpy(&host_ref[b * BH * SW], bb, (size_t)SW * BH * 2);
        }
        int bad = 0, x0 = SW, y0 = SH, x1 = -1, y1 = -1;
        for (int i = 0; i < SW * SH; i++) if (host_panel[i] != host_ref[i]) { int x = i % SW, y = i / SW; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; bad++; }
        if (bad) { mismatches++; if (mismatches == 1) { save_ppm(dir, "mis_panel", host_panel); save_ppm(dir, "mis_ref", host_ref); } if (mismatches <= 2) printf("  vis on %d type %d x %.1f y %.1f | moon %d,%d a %.2f | sun %d,%d a %.2f | clouds %d first x %.1f y %.1f\n", vis.on, vis.type, vis.x, vis.y, moon_x, moon_y, moon_a, sun_x, sun_y, sun_a, ncloud, ncloud ? clouds[0].x : 0, ncloud ? clouds[0].y : 0);
            if (mismatches <= 6) printf("MISMATCH %d pixels in %d,%d to %d,%d (state %d phase %d, lvl_t %.2f banner_t %.2f fx %.2f %.2f %.2f)\n", bad, x0, y0, x1, y1, state, phase, lvl_t, banner_t, fx_l, fx_r, fx_d); }
    }
    if (snap) save_ppm(dir, snap, host_panel);
}
int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "usage: %s words.bin outdir [width] [seed] [frames]\n", argv[0]); return 1; }
    FILE *wf = fopen(argv[1], "rb");
    if (!wf) return 1;
    fseek(wf, 0, SEEK_END); long n = ftell(wf); fseek(wf, 0, SEEK_SET);
    uint8_t *wd = malloc((size_t)n);
    if (fread(wd, 1, (size_t)n, wf) != (size_t)n) return 1;
    fclose(wf);
    dict_init(wd);
    bw_next = bw = argc > 3 ? atoi(argv[3]) : 4;
    rng ^= argc > 4 ? (uint32_t)atoi(argv[4]) * 2654435761u : 1;
    srng ^= argc > 4 ? (uint32_t)atoi(argv[4]) * 40503u : 1;
    int total = argc > 5 ? atoi(argv[5]) : 1500;
    host_panel = calloc((size_t)SW * SH, 2); host_ref = calloc((size_t)SW * SH, 2);
    scene_map = malloc((size_t)SW * SH); bg_idx = malloc((size_t)SW * SH); cloud_spr = malloc((size_t)NCLOUD * CLW * CLH); ray_sun = malloc((size_t)(2 * RMS + 1) * (2 * RMS + 1)); ray_moon = malloc((size_t)(2 * RMM + 1) * (2 * RMM + 1));
    bb = malloc((size_t)SW * BH * 2); sendbuf = malloc((size_t)SW * BH * 2);
    shapes_init(); glow_init(); colorway_build(1); blocks_init(); cw_built = 1;
    printf("shapes %d (1:%d 2:%d 3:%d 4:%d 5:%d 6:%d)\n", nshapes, nby[1], nby[2], nby[3], nby[4], nby[5], nby[6]);
    layout();
    moon_phase = 0.3f;
    gen_scene(rnd32()); new_day_time(); flies_reset();
    printf("scene: %s\n", scene_name);
    for (int i = 0; i < 40; i++) step_frame(false, i > 3, argv[2], i == 39 ? "title" : NULL);
    // key tests: the title menu, then play with left held, a turn, down held
    game_key(K_ENTER, true); game_key(K_ENTER, false);
    for (int i = 0; i < 20; i++) step_frame(false, true, argv[2], NULL);
    game_key(K_LEFT, true);
    for (int i = 0; i < 8; i++) step_frame(false, true, argv[2], i == 5 ? "keyleft" : NULL);
    game_key(K_LEFT, false); game_key(K_UP, true); game_key(K_UP, false);
    for (int i = 0; i < 6; i++) step_frame(false, true, argv[2], NULL);
    game_key(K_DOWN, true);
    for (int i = 0; i < 10; i++) step_frame(false, true, argv[2], i == 6 ? "keydown" : NULL);
    game_key(K_DOWN, false);
    game_key(K_SPACE, true); game_key(K_SPACE, false);
    for (int i = 0; i < 4; i++) step_frame(false, true, argv[2], i == 3 ? "pause" : NULL);
    game_key(K_SPACE, true); game_key(K_SPACE, false);
    game_key(K_ESC, true); game_key(K_ESC, false);
    for (int i = 0; i < 4; i++) step_frame(false, true, argv[2], i == 3 ? "menu" : NULL);
    game_key(K_DOWN, true); game_key(K_DOWN, false); game_key(K_RIGHT, true); game_key(K_RIGHT, false);
    for (int i = 0; i < 3; i++) step_frame(false, true, argv[2], NULL);
    game_key(K_ESC, true); game_key(K_ESC, false);
    { game_reset(false); level = 1; for (int i = 0; i < 140; i++) step_frame(false, true, argv[2], NULL); long b0 = host_bytes; for (int i = 0; i < 60; i++) step_frame(false, true, argv[2], i == 30 ? "falling" : NULL); printf("a piece falling, nothing else: %.1f KB a frame\n", (host_bytes - b0) / 1024.0 / 60); }
    { // Esc menu, change the width, choose New game: it must restart clean with the new width and a new land
      score = 777; held_left = false; game_key(K_ESC, true); game_key(K_ESC, false);
      game_key(K_DOWN, true); game_key(K_DOWN, false); game_key(K_RIGHT, true); game_key(K_RIGHT, false);
      int want = bw_next;
      for (int u = 0; u < 3; u++) { game_key(K_UP, true); game_key(K_UP, false); }   // up from Width: Resume, round to Quit, New Game
      game_key(K_ENTER, true); game_key(K_ENTER, false);
      bool empty = true; for (int y = 0; y < BROWS; y++) for (int x = 0; x < MAXW; x++) if (board[y][x].ch) empty = false;
      printf("new game from the menu: %s (state %d, width %d wanted %d, score %ld, board empty %d, new land %d)\n", state == ST_PLAY && bw == want && score == 0 && empty && scene_state == 1 ? "ok" : "BAD", state, bw, want, (long)score, empty, scene_state == 1);
      score = 555; game_key(K_Q, true); game_key(K_Q, false);
      printf("Q: %s (state %d, score %ld)\n", state == ST_PLAY && score == 0 ? "new game at once" : "BAD", state, (long)score);
      for (int i = 0; i < 400; i++) step_frame(false, true, argv[2], NULL);
      printf("after the dark: scene state %d, fade %.2f, land %s\n", scene_state, scene_fade, scene_name); }
    { // seconds a block waits per row, at level 1, 10 and 20, for each Start speed with a few Speed up steps; and the Esc menu must pause and take the change at once
      int ss = start_idx, su = speed_idx, lv = level;
      for (int st = 1; st <= 20; st += (st == 1 ? 6 : 6)) { start_idx = st; printf("start %2d:", st); for (int sp = 0; sp <= 20; sp += 10) { speed_idx = sp; printf("  up %2d", sp); for (int L = 1; L <= 20; L += (L == 1 ? 9 : 10)) { level = L; printf(" %.2f", fall_interval()); } } printf("\n"); }
      start_idx = 7; speed_idx = 5; level = 1; game_reset(false);
      game_key(K_ESC, true); game_key(K_ESC, false);
      int py0 = cur.py; float ft0 = fall_t; float before = fall_interval();
      for (int i = 0; i < 300; i++) game_update(0.01f);   // three seconds in the menu: nothing may fall
      int sel_start = 3;   // Resume, Width, Words, Start speed
      menu_sel = sel_start; game_key(K_LEFT, true); game_key(K_LEFT, false);
      printf("esc menu pause: piece row %d to %d, fall timer %.2f to %.2f, wait %.2f s changed to %.2f s after Start speed one step slower: %s\n", py0, cur.py, ft0, fall_t, before, fall_interval(), py0 == cur.py && fall_interval() > before ? "ok" : "BAD");
      game_key(K_ESC, true); game_key(K_ESC, false);
      start_idx = ss; speed_idx = su; level = lv; game_reset(false); }
    { // Backspace banks the piece, a second Enter on the same piece does nothing, after it lands Enter swaps
      game_reset(false); int s0 = cur.shape; Piece nx = nextq[0];
      game_key(K_BACKSPACE, true); game_key(K_BACKSPACE, false);
      bool a = bank_has && bank.shape == s0 && cur.shape == nx.shape;
      Piece c1 = cur; game_key(K_BACKSPACE, true); game_key(K_BACKSPACE, false);
      bool b = cur.shape == c1.shape && bank.shape == s0;
      cur.py = BROWS - 1; while (cur.py > 0 && !fits(&cur, cur.rot, cur.px, cur.py)) cur.py--; lock_t = 10; for (int i = 0; i < 80; i++) game_update(0.01f);
      int s2 = cur.shape; Piece cc = cur; game_key(K_BACKSPACE, true); game_key(K_BACKSPACE, false);
      bool c = cur.shape == s0 && bank.shape == cc.shape && s2 == cc.shape;
      printf("bank: put aside %s, second press ignored %s, swap after landing %s\n", a ? "ok" : "BAD", b ? "ok" : "BAD", c ? "ok" : "BAD");
      cw_active = 2; for (int i = 0; i < 40; i++) step_frame(false, true, argv[2], i == 39 ? "bankshot" : NULL);
      for (int cw = 1; cw < NCW; cw++) { colorway_build(cw); int dark = 0; for (int i = 0; i < NHUE; i++) dark += HUES[i][0] * 30 + HUES[i][1] * 59 + HUES[i][2] * 11 < 13800; printf("colorway %d %s: %d of 32 shades take white letters\n", cw, NM_COLORS[cw], dark); }
      cw_active = 1; colorway_build(1); game_reset(false); }
    { // can three random next pieces always be packed, and at which cell size
      int hist[14] = {0}; int pos[3][2];
      for (int k = 0; k < 3000; k++) {
        for (int n = 0; n < 3; n++) make_piece(&S.nextq[n]);
        int got = 0;
        for (int cs = 12; cs >= 7 && !got; cs--) { int gw = 78 / cs; for (int gap = 1; gap >= 0 && !got; gap--) if (next_pack(cs, gw, 124 / cs, gap, pos)) got = cs; }
        hist[got]++;
      }
      printf("next packing, cell size 12/11/10/9/8/7/none: %d %d %d %d %d %d %d\n", hist[12], hist[11], hist[10], hist[9], hist[8], hist[7], hist[0]); }
    { // flips: every shape in every turn has a mirror, flipping twice gives the same cells, every letter stays on its block
      int missing = 0, bad = 0, total = 0;
      for (int t = 0; t < nshapes; t++) for (int r = 0; r < 4; r++) {
        game_reset(false);
        memset(board, 0, sizeof board);
        cur.shape = (uint8_t)t; cur.rot = (uint8_t)r; cur.bomb = false;
        for (int i = 0; i < 6; i++) cur.letters[i] = (uint8_t)('A' + i);
        cur.px = (int8_t)((bw - shapes[t].w[r]) / 2); cur.py = 3;
        if (shapes[t].w[r] > bw) continue;
        total++;
        Piece before = cur;
        if (!piece_flip()) { missing++; continue; }
        Piece mid = cur;
        // each letter must sit at the mirrored place of where it was
        for (int i = 0; i < shapes[t].n; i++) {
          int ox = before.px + shapes[t].c[r][i].x, oy = before.py + shapes[t].c[r][i].y, w0 = shapes[t].w[r];
          int mx = before.px + (w0 - 1 - shapes[t].c[r][i].x), found = 0;
          for (int j = 0; j < shapes[mid.shape].n; j++) if (mid.px + shapes[mid.shape].c[mid.rot][j].x == mx && mid.py + shapes[mid.shape].c[mid.rot][j].y == oy && mid.letters[j] == before.letters[i]) found = 1;
          (void)ox;
          if (!found) bad++;
        }
        piece_flip();
        uint64_t a = 0, b = 0;
        for (int i = 0; i < shapes[t].n; i++) a |= 1ull << ((before.py + shapes[t].c[r][i].y) * 16 + before.px + shapes[t].c[r][i].x);
        for (int i = 0; i < shapes[cur.shape].n; i++) b |= 1ull << ((cur.py + shapes[cur.shape].c[cur.rot][i].y) * 16 + cur.px + shapes[cur.shape].c[cur.rot][i].x);
        if (a != b) bad++;
      }
      printf("flips: %d shape turns tried, %d could not flip, %d wrong\n", total, missing, bad);
      game_reset(false); }
    { int saved = day_min; day_min = 30; key_big = false;   // Day length moves by a minute, by ten with Shift, round the ends
      opt_change(O_DAY, 1); int a = day_min; key_big = true; opt_change(O_DAY, 1); int b = day_min; opt_change(O_DAY, -1); opt_change(O_DAY, -1); int c2 = day_min;
      day_min = 119; key_big = true; opt_change(O_DAY, 1); int w = day_min; day_min = 3; opt_change(O_DAY, -1); int w2 = day_min;
      printf("day length: 30 +1 = %d, +10 = %d, then -20 = %d, 119 +10 wraps to %d, 3 -10 wraps to %d\n", a, b, c2, w, w2); key_big = false; day_min = saved; }
    { // pushed sideways into blocks the piece slips down and under, never up and over
      game_reset(false); memset(board, 0, sizeof board);
      cur.shape = (uint8_t)by_size[1][0]; cur.rot = 0; cur.bomb = false; cur.px = 2; cur.py = 5;
      board[5][3].ch = 'A';
      bool r1 = try_move(1) && cur.px == 3 && cur.py == 6;
      cur.px = 2; cur.py = 5; board[6][3].ch = 'B';
      bool r2 = !try_move(1) && cur.px == 2 && cur.py == 5;
      // a piece that has visibly sunk past half a row counts as in the lower row: with a block beside the lower row it stays low, never over the top of it
      cur.px = 2; cur.py = 5; board[6][3].ch = 'B'; board[7][3].ch = 'B'; board[5][3].ch = 0; fall_t = 0.9f * cur_iv();
      bool r3 = !try_move(1) && cur.px == 2 && cur.py == 6;
      printf("past half a row: it settles into the lower row and is blocked there, not carried over the top %s\n", r3 ? "ok" : "BAD");
      printf("slip: sideways into a block with room under it goes under %s, with no room it stays and never goes up %s\n", r1 ? "ok" : "BAD", r2 ? "ok" : "BAD");
      game_reset(false); }
    { // does any key ever move a piece UP? try every move, turn and flip on random boards and count the ones that lift the piece
      long ups_move = 0, ups_turn = 0, ups_flip = 0, tried = 0, ups_turn_floor = 0;
      for (int k = 0; k < 40000; k++) {
        game_reset(false); memset(board, 0, sizeof board);
        for (int y = 6; y < BROWS; y++) for (int x = 0; x < bw; x++) if (irange(0, 99) < 38) board[y][x] = (Cell){'A', 2, 0, 0, 0};
        Piece p; make_piece(&p); if (p.bomb) continue; cur = p;
        cur.px = (int8_t)irange(0, bw - 1); cur.py = (int8_t)irange(0, 10);
        if (!fits(&cur, cur.rot, cur.px, cur.py)) continue;
        tried++;
        int y0 = cur.py; Piece save = cur;
        try_move(irange(0, 1) ? 1 : -1); if (cur.py < y0) ups_move++;
        cur = save; try_rotate(irange(0, 1) ? 1 : -1); if (cur.py < y0) { ups_turn++; if (cur.py + shapes[cur.shape].h[cur.rot] >= BROWS) ups_turn_floor++; }
        cur = save; piece_flip(); if (cur.py < y0) ups_flip++;
      }
      printf("lift test over %ld random situations: moves that lifted the piece %ld, turns %ld (of those %ld next to the floor), flips %ld\n", tried, ups_move, ups_turn, ups_turn_floor, ups_flip);
      game_reset(false); }
    { // the backslash do-over: the falling piece goes to the front of the queue, the piece laid last comes back, only if nothing was scored, then it has to wait
      game_reset(false); memset(board, 0, sizeof board);
      Piece laid = cur; int laid_shape = cur.shape;
      cur.py = BROWS - 1; while (cur.py > 0 && !fits(&cur, cur.rot, cur.px, cur.py)) cur.py--;
      Piece laid_at = cur; lock_t = 10; for (int i = 0; i < 80; i++) game_update(0.01f);   // lay it, nothing clears
      Piece falling = cur_orig; int cells_before = 0; for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) cells_before += board[y][x].ch != 0;
      game_key(K_BACKSLASH, true); game_key(K_BACKSLASH, false);
      int cells_after = 0; for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) cells_after += board[y][x].ch != 0;
      bool back = cur.shape == laid_shape && memcmp(cur.letters, laid.letters, 6) == 0 && cur.py == 0;
      bool queued = nextq[0].shape == falling.shape && memcmp(nextq[0].letters, falling.letters, 6) == 0;
      printf("do-over: laid piece back at the top %s, off the board %s, falling piece first in the queue %s, ", back ? "ok" : "BAD", cells_after == cells_before - shapes[laid_shape].n ? "ok" : "BAD", queued ? "ok" : "BAD");
      Piece again = cur; game_key(K_BACKSLASH, true); game_key(K_BACKSLASH, false);
      printf("second press refused %s, ", memcmp(&again, &cur, sizeof cur) == 0 ? "ok" : "BAD");
      // lay it again, then press: the wait of 5 pieces has not passed
      cur.py = BROWS - 1; while (cur.py > 0 && !fits(&cur, cur.rot, cur.px, cur.py)) cur.py--; lock_t = 10; for (int i = 0; i < 80; i++) game_update(0.01f);
      int w_before = redo_wait; game_key(K_BACKSLASH, true); game_key(K_BACKSLASH, false);
      printf("held back by the wait (%d left) %s, ", w_before, !last_valid || redo_wait == w_before ? "ok" : "BAD");
      int sg = redo_gap; redo_gap = 0; redo_wait = 0; last_valid = true; Piece keep = cur; game_key(K_BACKSLASH, true); game_key(K_BACKSLASH, false);
      printf("off setting does nothing %s\n", memcmp(&keep, &cur, sizeof cur) == 0 ? "ok" : "BAD");
      redo_gap = sg; (void)laid_at;
      // a piece that cleared a row cannot be taken back
      game_reset(false); memset(board, 0, sizeof board);
      for (int x = 0; x < bw; x++) board[BROWS - 1][x] = (Cell){(uint8_t)(x % 2 ? 'Q' : 'V'), 3, 0, 0, 0};
      board[BROWS - 1][3].ch = 0;
      cur.shape = (uint8_t)by_size[1][0]; cur.rot = 0; cur.bomb = false; cur.px = 3; cur.py = BROWS - 1; lock_t = 10; for (int i = 0; i < 120; i++) game_update(0.01f);
      printf("scored a row: do-over refused %s\n", !last_valid ? "ok" : "BAD");
      game_reset(false); }
    { // the - key: a vertical piece of 6, spelling nothing, not again for 10 pieces. And a full row and a word that cross both clear in the same pass.
      game_reset(false); long_wait = 0;
      uint8_t before_letters[6]; memcpy(before_letters, cur.letters, 6);
      game_key(K_MINUS, true); game_key(K_MINUS, false);
      bool vert = shapes[cur.shape].n == 6 && shapes[cur.shape].w[cur.rot] == 1 && shapes[cur.shape].h[cur.rot] == 6;
      bool nowords = true;
      for (int len = 3; len <= 6; len++) for (int s0 = 0; s0 + len <= 6; s0++) { uint8_t f[8], r[8]; for (int k = 0; k < len; k++) { f[k] = cur.letters[s0 + k]; r[k] = cur.letters[s0 + len - 1 - k]; } if (is_word(f, len) || is_word(r, len)) nowords = false; }
      Piece first = cur; game_key(K_MINUS, true); game_key(K_MINUS, false);
      bool blocked = long_wait == long_gap && memcmp(first.letters, cur.letters, 6) == 0;
      for (int i = 0; i < 10; i++) { long_wait > 0 ? long_wait-- : 0; }
      printf("long piece: standing 6 %s, spells nothing %s, a second ask is refused %s, free again after 10 pieces %s\n", vert ? "ok" : "BAD", nowords ? "ok" : "BAD", blocked ? "ok" : "BAD", long_wait == 0 ? "ok" : "BAD");
      int ws = word_idx; word_idx = 1; game_reset(false); memset(board, 0, sizeof board);
      for (int x = 0; x < bw; x++) board[14][x] = (Cell){(uint8_t)('Q' + (x % 2) * 5), 3, 0, 0, 0};   // a full row that spells nothing
      board[14][2].ch = 'T'; board[13][2] = (Cell){'A', 3, 0, 0, 0}; board[12][2] = (Cell){'C', 3, 0, 0, 0};   // CAT downward through it
      int l0 = lines_total, w0 = words_total;
      start_clear(false);
      bool rowmarked = true; for (int x = 0; x < bw; x++) rowmarked &= mark[14][x];
      bool wordmarked = mark[12][2] && mark[13][2] && mark[14][2];
      printf("row and word together: row cleared %s, word cleared %s, counted %d row and %d word\n", rowmarked ? "ok" : "BAD", wordmarked ? "ok" : "BAD", lines_total - l0, words_total - w0);
      word_idx = ws; game_reset(false); }
    { int ss = start_idx, su = speed_idx, lv = level, qq = quality;   // how much animation is left at each pace
      printf("animation share, level 1 / 8 / 15 / 25:");
      for (int st = 7; st <= 14; st += 7) { start_idx = st; speed_idx = 20; printf("  start %d, speed up 20:", st); for (int L = 1; L <= 25; L += (L == 1 ? 7 : L == 8 ? 7 : 10)) { level = L; printf(" %.2f", anim_scale()); } }
      printf("\n");
      level = 1; quality = 1; printf("under load (quality 1) at level 1: %.2f, quality 2: ", anim_scale()); quality = 2; printf("%.2f\n", anim_scale());
      start_idx = ss; speed_idx = su; level = lv; quality = qq; }
    { int saved_min = min_blocks, saved_max = max_blocks, bad = 0, bombs = 0, spelled = 0, total_p = 4000;   // Min and Max blocks, bombs and spelled pieces
      min_blocks = 3; max_blocks = 4;
      for (int i = 0; i < total_p; i++) { Piece p; make_piece(&p); if (p.bomb) { bombs++; continue; } int sz = shapes[p.shape].n; if (sz < 3 || sz > 4) bad++; }
      min_blocks = 5; max_blocks = 5; for (int i = 0; i < 500; i++) { Piece p; make_piece(&p); if (!p.bomb && shapes[p.shape].n != 5) bad++; }
      min_blocks = 1; max_blocks = 1; for (int i = 0; i < 500; i++) { Piece p; make_piece(&p); if (!p.bomb && shapes[p.shape].n != 1) bad++; }
      min_blocks = saved_min; max_blocks = saved_max;
      int counts[4];
      for (int b = 0; b < 4; b++) { bomb_idx = b; since_bomb = 0; counts[b] = 0; for (int i = 0; i < 2000; i++) { Piece p; make_piece(&p); if (p.bomb) counts[b]++; } }
      bomb_idx = 2;
      for (int s = 0; s < 3; s++) { spell_idx = s; int w = 0; for (int i = 0; i < 3000; i++) { Piece p; make_piece(&p); bool line = false, h; if (!p.bomb) line = is_line_shape(p.shape, &h); if (line && is_word(p.letters, shapes[p.shape].n)) w++; } if (s == 1) spelled = w; printf("spelled %d: %d of 3000 pieces spell a word\n", s, w); }
      spell_idx = 1;
      printf("settings check: wrong sizes %d, bombs per 2000 pieces none/rare/normal/often %d %d %d %d\n", bad, counts[0], counts[1], counts[2], counts[3]); (void)bombs; (void)spelled; (void)total_p; }
    int shot = 0, flashshots = 0, over_shot = 0;
    long bytes0 = host_bytes;
    for (int f = 0; f < total; f++) {
        if (f == 900) { cleared_events += level_total(4); level_up_check(); }
        quality = (f / 250) % 4;   // the test walks through every quality so the partial sends are checked in each
        step_frame(true, true, argv[2], NULL);
        if (state == ST_OVER) { if (!over_shot) { step_frame(false, true, argv[2], "over"); over_shot = 1; } game_key(K_ENTER, true); game_key(K_ENTER, false); }   // new game after game over also makes a new land
        if (phase == PH_FLASH && phase_t > 0.3f && phase_t < 0.4f && flashshots < 2) { char nm[32]; snprintf(nm, sizeof nm, "flash%d", flashshots++); save_ppm(argv[2], nm, host_panel); }
        if (f % 300 == 299) { char nm[32]; snprintf(nm, sizeof nm, "play%02d", shot++); save_ppm(argv[2], nm, host_panel); }
    }
    printf("render_frame averages %.0f us over %ld steady frames\n", render_us / (render_n ? render_n : 1), render_n);
    printf("steady play: %.1f KB a frame over %ld frames (%ld frames over 200 KB)\n", steady_bytes / 1024.0 / (steady_frames ? steady_frames : 1), steady_frames, wide_frames);
    printf("play: %d frames, %.1f KB sent a frame (a whole screen is 300 KB), mismatches %d, level %d score %ld lines %d words %d\n", total, (host_bytes - bytes0) / 1024.0 / total, mismatches, level, (long)score, lines_total, words_total);
    // a gallery of the climates and seasons
    game_reset(false);
    static const float HRS[] = {0.5f, 5.3f, 7.5f, 12, 18.2f, 19.6f, 22, 3.8f, 17.5f, 20.5f};
    for (int g = 0; g < 10; g++) {
        dbg_biome = g; dbg_season = g % 4;
        gen_scene((uint32_t)(g * 7919 + 13));
        hours = HRS[g]; scene_fade = 1; scene_state = 0; level = 1; lvl_t = 0;
        force_full = true;
        for (int i = 0; i < 10; i++) step_frame(false, false, argv[2], NULL);
        char nm[32]; snprintf(nm, sizeof nm, "land%d", g);
        save_ppm(argv[2], nm, host_panel);
        printf("land%d %s, hour %.1f, phase %.2f, aurora %d, clouds %d, flies %d, weather %d\n", g, scene_name, hours, moon_phase, aurora_on, ncloud, nfly, wx_kind);
    }
    state = ST_PAUSE; dbg_biome = 9;   // six volcanos, to see how different they are
    for (int v = 0; v < 6; v++) { dbg_season = 1; gen_scene(1000 + v * 77); hours = 21.0f; scene_fade = 1; scene_state = 0; force_full = true; for (int i = 0; i < 6; i++) step_frame(false, false, argv[2], NULL); char nm[32]; snprintf(nm, sizeof nm, "lava%d", v); save_ppm(argv[2], nm, host_panel); }
    dbg_biome = -1;
    state = ST_PAUSE; dbg_biome = 1; gen_scene(555); hours = 10.0f; nfly = 1; quality = 0; scene_fade = 1; scene_state = 0;   // the five day bugs, each in the middle of the screen
    for (int b = 0; b < NBUG; b++) { flies[0].type = (uint8_t)b; flies[0].x = 240; flies[0].y = 200; flies[0].col = (uint8_t)(b % 3); flies[0].ph = 0.4f; flies[0].ang = 0.3f; force_full = true; for (int i = 0; i < 4; i++) step_frame(false, false, argv[2], NULL); flies[0].x = 240; flies[0].y = 200; step_frame(false, false, argv[2], NULL); char nm[32]; snprintf(nm, sizeof nm, "bug%d", b); save_ppm(argv[2], nm, host_panel); }
    dbg_biome = -1;
    // every visitor once, in the middle of the screen at night over a lake, to see the pictures
    dbg_biome = 4; dbg_season = 3; gen_scene(4242); hours = 18.2f; scene_fade = 1; scene_state = 0; quality = 0;
    aurora_on = 1; bake_bg(); hours = 23.0f; quality = 0; force_full = true; state = ST_PAUSE;
    for (int i = 0; i < 30; i++) step_frame(false, false, argv[2], NULL);
    save_ppm(argv[2], "aurora", host_panel);
    hours = 18.2f; aurora_on = 0; bake_bg(); force_full = true;
    game_key(K_ESC, true); game_key(K_ESC, false); state = ST_PAUSE;
    for (int i = 0; i < NSPR; i++) {
        visitor_start(i); vis.dir = 1; vis.x = 240.0f - vis.w / 2; vis.y = SPRITES[i].flags & VF_WATER ? (float)(water_y + 10 - vis.h) : SPRITES[i].flags & VF_RIDGE ? (float)(ridge_top[nlayer - 1][240] - vis.h) : 90.0f;
        force_full = true; step_frame(false, true, argv[2], NULL);
        char nm[32]; snprintf(nm, sizeof nm, "vis%02d", i); save_ppm(argv[2], nm, host_panel);
        printf("visitor %d %s %dx%d y %d\n", i, SPRITES[i].name, vis.w, vis.h, (int)vis.y);
        vis.on = false;
    }
    return 0;
}
#endif
