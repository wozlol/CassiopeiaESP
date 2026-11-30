// The rules of Scrabtris and what the keys do. Included by scrabtris.c. Everything here runs in the rules task.

static float fx_density(void);
static void platform_exit(void);
static void platform_loader(void);
static char wlog[16][9];                    // the words made this game, newest first
static int wlog_n, wlog_total;
static void wlog_push(const char *w) {
    memmove(wlog[1], wlog[0], sizeof(wlog[0]) * 15);
    size_t n = strlen(w);
    if (n > 8) n = 8;
    memcpy(wlog[0], w, n);
    wlog[0][n] = 0;
    if (wlog_n < 16) wlog_n++;
    wlog_total++;
}
static void game_over(void);
static void start_clear(bool bomb);

static float fall_interval(void) {
    float iv = start_seconds(start_idx) * powf(speed_factor(speed_idx), (float)(level - 1));
    return iv < 0.2f ? 0.2f : iv;
}
// How much the extra animations (the glide, the flip wiggle, the shake of a row going) may show. Playing comes first: they fade out as the game gets faster
// and are gone when a row takes a third of a second to fall, and they give way earlier when the picture is already under load.
static float anim_scale(void) {
    float s = clampf((fall_interval() - 0.35f) / 0.65f, 0, 1);
    if (quality >= 2) return 0;
    if (quality == 1) s *= 0.5f;
    return s;
}
static void layout(void) {
    bx0 = (SW - bw * CELL) / 2; bx1 = bx0 + bw * CELL;
    by0 = BOARD_Y0; by1 = by0 + BROWS * CELL;
}
static bool fits(const Piece *p, int rot, int px, int py) {
    const Shape *s = &shapes[p->shape];
    for (int i = 0; i < s->n; i++) {
        int x = px + s->c[rot][i].x, y = py + s->c[rot][i].y;
        if (x < 0 || x >= bw || y >= BROWS) return false;
        if (y >= 0 && board[y][x].ch) return false;   // above the top of the board is open air, a piece may turn up there
    }
    return true;
}
static bool is_line_shape(int shape, bool *horizontal) {
    const Shape *s = &shapes[shape];
    if (s->n < 3) return false;
    if (s->w[0] == s->n && s->h[0] == 1) { *horizontal = true; return true; }
    if (s->h[0] == s->n && s->w[0] == 1) { *horizontal = false; return true; }
    return false;
}
static void make_piece(Piece *p) {
    memset(p, 0, sizeof *p);
    static const int BOMB_GAP[4] = {0, 14, 5, 2}, BOMB_PCT[4] = {0, 5, 9, 14};
    if (bomb_idx > 0 && since_bomb > BOMB_GAP[bomb_idx] && irange(0, 99) < BOMB_PCT[bomb_idx]) {   // rare bomb, a single block that blows up where it lands
        p->shape = (uint8_t)by_size[1][0]; p->bomb = true; since_bomb = 0;
        return;
    }
    since_bomb++;
    static const uint8_t WT[3][7] = {{0, 6, 12, 26, 34, 16, 6}, {0, 3, 8, 18, 30, 26, 15}, {0, 2, 5, 14, 28, 30, 21}};
    const uint8_t *w = WT[bw <= 5 ? 0 : bw >= 10 ? 2 : 1];
    int total = 0;
    for (int k = min_blocks; k <= max_blocks; k++) total += w[k];   // only sizes between Min and Max blocks
    int t = irange(0, total - 1), n = min_blocks;
    for (; n < max_blocks; n++) { t -= w[n]; if (t < 0) break; }
    p->shape = (uint8_t)by_size[n][irange(0, nby[n] - 1)];
    p->hue = (uint8_t)((p->shape * 11 + 3 + irange(0, 2)) % NHUE);   // each shape keeps to its own shade, give or take a step
    const Shape *s = &shapes[p->shape];
    bool horiz = true, line = is_line_shape(p->shape, &horiz);
    static const int SPELL_PCT[3] = {0, 28, 65};
    bool wordy = line && irange(0, 99) < SPELL_PCT[spell_idx] && random_word(s->n, p->letters);
    if (!wordy) for (int i = 0; i < s->n; i++) p->letters[i] = pick_letter();
    int ok[4], nok = 0;
    for (int r = 0; r < 4; r++) {
        if (s->w[r] > bw) continue;
        if (wordy && !(r == 0 || (horiz && r == 1) || (!horiz && r == 3))) continue;   // the word keeps reading forwards
        ok[nok++] = r;
    }
    p->rot = (uint8_t)(nok ? ok[irange(0, nok - 1)] : 0);
}
static void place_at_spawn(Piece *p) {
    const Shape *s = &shapes[p->shape];
    p->px = (int8_t)((bw - s->w[p->rot]) / 2);
    p->py = 0;
}

static void queue_fill(void) { for (int i = 0; i < 3; i++) make_piece(&nextq[i]); }
static bool grounded(void) { return !fits(&cur, cur.rot, cur.px, cur.py + 1); }
static void touch_lock(void) { if (lock_resets < 12 && grounded()) { lock_t = 0; lock_resets++; } }
// The piece is drawn part way down to its next row while it waits to fall. If it is more than half way, it already looks like it is in the lower row,
// so a push sideways, a turn or a flip counts it as there. That way a piece that has visibly passed the top of its neighbour goes in under it, and never
// snaps back up and over.
static float cur_iv(void) {
    float iv = fall_interval();
    if (held_down && !soft_block && iv > SOFT_DROP) iv = SOFT_DROP;
    return iv;
}
static void settle_if_past_half(void) {
    if (phase != PH_DROP) return;
    float iv = cur_iv();
    if (fall_t >= 0.5f * iv && fits(&cur, cur.rot, cur.px, cur.py + 1)) { cur.py++; fall_t = fmaxf(0, fall_t - iv); }
}
static bool try_move(int dx) {
    settle_if_past_half();
    if (fits(&cur, cur.rot, cur.px + dx, cur.py)) {
        cur.px = (int8_t)(cur.px + dx);
        slide_x = clampf(slide_x - dx * CELL * anim_scale(), -1.6f * CELL, 1.6f * CELL);   // the piece glides into the new place, less as the game speeds up
        touch_lock();
        return true;
    }
    if (fits(&cur, cur.rot, cur.px + dx, cur.py + 1)) {   // pushed sideways against blocks: it slips down and under, never up and over
        cur.px = (int8_t)(cur.px + dx); cur.py++; fall_t = 0;
        slide_x = clampf(slide_x - dx * CELL * anim_scale(), -1.6f * CELL, 1.6f * CELL);
        touch_lock();
        return true;
    }
    return false;
}
// Turning never lifts a piece up and over things. A piece that grows taller grows downward, one that gets shorter drops to the bottom of where it was.
// Only the floor can raise it, and only as far as it takes to clear the floor. A turn that does not fit is nudged sideways or down, or does not happen.
static bool try_rotate(int dir) {
    settle_if_past_half();
    const Shape *s = &shapes[cur.shape];
    int nr = (cur.rot + (dir > 0 ? 1 : 3)) & 3;
    int ho = s->h[cur.rot], hn = s->h[nr];
    int nx = cur.px + ((int)s->w[cur.rot] - (int)s->w[nr]) / 2;
    int ny_opts[2], nopt = 0;
    if (hn < ho) ny_opts[nopt++] = cur.py + (ho - hn);
    ny_opts[nopt++] = cur.py;
    static const int8_t KX[] = {0, -1, 1, -2, 2}, KY[] = {0, 1};
    for (int oi = 0; oi < nopt; oi++) for (int ky = 0; ky < 2; ky++) for (int kx = 0; kx < 5; kx++) {
        int y = ny_opts[oi] + KY[ky];
        if (y + hn > BROWS) y = BROWS - hn;   // the floor, and nothing else, may lift it
        if (fits(&cur, nr, nx + KX[kx], y)) {
            cur.rot = (uint8_t)nr; cur.px = (int8_t)(nx + KX[kx]); cur.py = (int8_t)y;
            rot_flash = 1.0f;
            touch_lock();
            return true;
        }
    }
    return false;
}

// Mirrors the piece left to right, in whatever way it is turned now. Turning it a quarter and mirroring it again gives every other flip, so all of them can be reached.
// A mirror image of a shape is another shape in the list, found by matching the cells, and every letter travels with its block.
static bool piece_flip(void) {
    if (cur.bomb) return false;
    settle_if_past_half();
    const Shape *s = &shapes[cur.shape];
    int n = s->n, w = s->w[cur.rot], h = s->h[cur.rot], mx[6], my[6];
    uint64_t want = 0;
    for (int i = 0; i < n; i++) { mx[i] = w - 1 - s->c[cur.rot][i].x; my[i] = s->c[cur.rot][i].y; want |= 1ull << (my[i] * 6 + mx[i]); }
    for (int ti = 0; ti < nby[n]; ti++) {
        int t = by_size[n][ti];
        const Shape *u = &shapes[t];
        for (int r = 0; r < 4; r++) {
            if (u->w[r] != w || u->h[r] != h) continue;
            uint64_t got = 0;
            for (int j = 0; j < n; j++) got |= 1ull << (u->c[r][j].y * 6 + u->c[r][j].x);
            if (got != want) continue;
            Piece q = cur;
            q.shape = (uint8_t)t; q.rot = (uint8_t)r;
            float offs[6] = {0};
            for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) if (mx[i] == u->c[r][j].x && my[i] == u->c[r][j].y) { q.letters[j] = cur.letters[i]; offs[j] = (float)((cur.px + s->c[cur.rot][i].x) - (cur.px + u->c[r][j].x)); }
            static const int8_t KX[] = {0, -1, 1};
            for (int k = 0; k < 3; k++) {
                if (!fits(&q, r, cur.px + KX[k], cur.py)) continue;
                float sc = anim_scale();
                for (int j = 0; j < 6; j++) flip_off[j] = (offs[j] - KX[k]) * CELL * sc;   // from where each block was, in pixels, smaller and then none as the game speeds up
                flip_t = sc > 0.05f ? 0.34f : 0;
                cur = q; cur.px = (int8_t)(cur.px + KX[k]);
                rot_flash = 1.0f;
                touch_lock();
                return true;
            }
            return false;
        }
    }
    return false;
}

static int long_wait;   // pieces to go before the long piece can be asked for again
static void spawn_next(bool from_bank) {
    if (long_wait > 0 && !from_bank) long_wait--;
    if (redo_wait > 0 && !from_bank) redo_wait--;
    bank_used = from_bank;   // after a lock the bank is free again, after using it once it waits for the next lock
    cur = nextq[0]; nextq[0] = nextq[1]; nextq[1] = nextq[2];
    make_piece(&nextq[2]);
    place_at_spawn(&cur);
    cur_orig = cur;
    fall_t = 0; lock_t = 0; lock_resets = 0; slide_x = 0;   // a held side key keeps its charge from the last piece
    phase = PH_DROP;
    if (!fits(&cur, cur.rot, cur.px, cur.py)) { game_over(); return; }
    if (irs_pending) { try_rotate(irs_pending); irs_pending = 0; }   // a turn pressed while the last piece was clearing
    if (flip_pending) { piece_flip(); flip_pending = false; }
}
// Letters for the long piece that spell nothing, forwards or backwards, so it can never clear itself and is sure to help complete rows.
static void wordfree_letters(uint8_t *L, int n) {
    for (int attempt = 0; attempt < 400; attempt++) {
        for (int i = 0; i < n; i++) L[i] = pick_letter();
        bool ok = true;
        for (int len = 3; len <= n && ok; len++) for (int s0 = 0; s0 + len <= n && ok; s0++) {
            uint8_t f[8], r[8];
            for (int k = 0; k < len; k++) { f[k] = L[s0 + k]; r[k] = L[s0 + len - 1 - k]; }
            if (is_word(f, len) || is_word(r, len)) ok = false;
        }
        if (ok) return;
    }
    static const char CONS[] = "BCDFGHJKLMNPQRSTVWXZ";
    for (int i = 0; i < n; i++) L[i] = (uint8_t)CONS[(i * 7 + 3) % 20];
}
// The - key swaps the falling piece for the longest piece there is, standing up. Not again for 10 pieces.
static void long_piece(void) {
    if (state != ST_PLAY || phase != PH_DROP || long_gap == 0 || long_wait > 0) return;   // 0 in Long piece wait turns it off
    int ft = -1, fr = 0;
    for (int ti = 0; ti < nby[6] && ft < 0; ti++) for (int r = 0; r < 4; r++) if (shapes[by_size[6][ti]].w[r] == 1 && shapes[by_size[6][ti]].h[r] == 6) { ft = by_size[6][ti]; fr = r; break; }
    if (ft < 0) return;
    Piece q;
    memset(&q, 0, sizeof q);
    q.shape = (uint8_t)ft; q.rot = (uint8_t)fr; q.hue = (uint8_t)((ft * 11 + 3) % NHUE);
    wordfree_letters(q.letters, 6);
    for (int d = 0; d < bw; d++) for (int sgn = -1; sgn <= 1; sgn += 2) {
        int x = cur.px + sgn * d;
        if (x < 0 || x >= bw) continue;
        q.px = (int8_t)x; q.py = 0;
        if (!fits(&q, q.rot, q.px, q.py)) continue;
        cur = q; cur_orig = cur; fall_t = 0; lock_t = 0; lock_resets = 0; slide_x = 0; rot_flash = 1.0f;
        long_wait = long_gap;
        return;
    }
}

// The backslash key, a magic do-over: the falling piece goes back to the front of the queue and the piece laid last comes back at the top as new.
// Only when laying it scored nothing, and not again for a few pieces, which is set in Do-over wait (0 turns it off).
static void piece_redo(void) {
    if (state != ST_PLAY || phase != PH_DROP || redo_gap == 0 || redo_wait > 0 || !last_valid) return;
    const Shape *s = &shapes[last_at.shape];
    for (int i = 0; i < s->n; i++) {   // the blocks must still be where it was laid
        int x = last_at.px + s->c[last_at.rot][i].x, y = last_at.py + s->c[last_at.rot][i].y;
        if (x < 0 || x >= bw || y < 0 || y >= BROWS || board[y][x].ch != last_at.letters[i]) return;
    }
    Cell saved[6]; int sx[6], sy[6];
    for (int i = 0; i < s->n; i++) { sx[i] = last_at.px + s->c[last_at.rot][i].x; sy[i] = last_at.py + s->c[last_at.rot][i].y; saved[i] = board[sy[i]][sx[i]]; board[sy[i]][sx[i]].ch = 0; }
    Piece back = last_orig;
    place_at_spawn(&back);
    if (!fits(&back, back.rot, back.px, back.py)) { for (int i = 0; i < s->n; i++) board[sy[i]][sx[i]] = saved[i]; return; }   // no room at the top for it, nothing happens
    for (int i = 0; i < s->n; i++) {   // a little magic where it was: golden fireflies rise from its blocks
        float cx = (float)(bx0 + sx[i] * CELL + CELL / 2), cy = (float)(by0 + sy[i] * CELL + CELL / 2);
        int np = (int)(2.5f * fx_density() + 0.5f);
        for (int k = 0; k < np; k++) part_add(cx + frange(-5, 5), cy + frange(-5, 5), frange(-14, 14), frange(-40, -10), frange(0.8f, 1.6f), 1, 255, 226, 150);
    }
    nextq[2] = nextq[1]; nextq[1] = nextq[0]; nextq[0] = cur_orig;   // the piece that was falling waits next
    cur = back; cur_orig = back;
    fall_t = 0; lock_t = 0; lock_resets = 0; slide_x = 0; rot_flash = 1.0f;
    last_valid = false;
    redo_wait = redo_gap;
}

// Enter puts the falling piece in the bank, or swaps it with the banked one. Once for each piece that falls.
static void bank_piece(void) {
    if (state != ST_PLAY || phase != PH_DROP || bank_used) return;
    if (!bank_has) {
        bank = cur; bank_has = true;
        spawn_next(true);
        return;
    }
    Piece t = bank;
    place_at_spawn(&t);
    if (!fits(&t, t.rot, t.px, t.py)) return;   // no room for it at the top, nothing happens
    bank = cur; cur = t; cur_orig = cur;
    fall_t = 0; lock_t = 0; lock_resets = 0; slide_x = 0;
    bank_used = true;
}

// Starts a game from nothing. A new game after the first one also gets a new land, with the quick dark and the light coming back.
static void game_reset(bool new_land) {
    rng ^= entropy(); if (!rng) rng = 1;   // a different first level every time
    bw = bw_next;
    layout();
    memset(board, 0, sizeof board);
    memset(mark, 0, sizeof mark);
    memset(row_flash, 0, sizeof row_flash);
    level = 1; lines_total = words_total = cleared_events = 0; score = 0; chain = 0; since_bomb = 0;
    memset(wlog, 0, sizeof wlog); wlog_n = wlog_total = 0;
    bank_has = false; bank_used = false; shake_t = 0; shake_amp = 0; long_wait = 0; redo_wait = 0; last_valid = false; last_pending = false;
    cw_active = colors_idx ? colors_idx : irange(1, NCW - 1);   // Random picks a colorway for each game
    banner_t = 0; banner[0] = 0; irs_pending = 0; flip_pending = false; soft_block = held_down; over_t = 0;
    fx_l = fx_r = fx_d = 0; slide_x = 0; rot_flash = 0; fx_l_bad = fx_r_bad = false;
    move_dir = held_left && !held_right ? -1 : held_right && !held_left ? 1 : 0;   // from the keys really held, never left over from before
    das_t = DAS_DELAY;
    queue_fill();
    state = ST_PLAY;
    spawn_next(false);
    snprintf(lvl_text, sizeof lvl_text, "LEVEL 1  %s", scene_name);
    lvl_t = 4.0f;
    if (new_land && scene_state == 0) {
        scene_state = 1;
        lvl_pending = true;
        snprintf(banner, sizeof banner, "NEW LAND");
        banner_pts = -1; banner_t = banner_life = 2.6f;
        fly_excite = 1.0f;
    }
}
static void game_over(void) {
    state = ST_OVER; over_t = 0;
    if (score > hiscore) { hiscore = score; settings_set("df_hi", hiscore); }
    for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) if (board[y][x].ch) {   // the blocks let go as fireflies
        const uint8_t *c = HUES[board[y][x].hue];
        part_add((float)(bx0 + x * CELL + CELL / 2), (float)(by0 + y * CELL + CELL / 2), frange(-10, 10), frange(-22, -6), frange(3.5f, 6.0f), 1, c[0], c[1], c[2]);
    }
    fly_excite = 1.0f;
}

// Looks across every row and down every column for words, marks their blocks, remembers the words for the banner.
static int scan_words(void) {
    int minlen = WORD_MIN[word_idx], found = 0;
    word_n = 0;
    if (!minlen) return 0;
    for (int dir = 0; dir < 2; dir++) {   // 0 rows read left to right, 1 columns read top to bottom
        int outer = dir ? bw : BROWS, inner = dir ? BROWS : bw;
        for (int o = 0; o < outer; o++) {
            int i = 0;
            while (i < inner) {
                int y = dir ? i : o, x = dir ? o : i;
                if (!board[y][x].ch) { i++; continue; }
                int e = i;
                while (e < inner && board[dir ? e : o][dir ? o : e].ch) e++;
                uint8_t buf[16];
                int len = e - i;
                for (int k = 0; k < len; k++) buf[k] = board[dir ? i + k : o][dir ? o : i + k].ch;
                int pos = 0;
                while (pos < len) {
                    int best = 0, maxl = len - pos > 8 ? 8 : len - pos;
                    for (int l = maxl; l >= minlen; l--) if (is_word(buf + pos, l)) { best = l; break; }
                    if (!best) { pos++; continue; }
                    for (int k = 0; k < best; k++) mark[dir ? i + pos + k : o][dir ? o : i + pos + k] = true;
                    if (word_n < 12) { memcpy(word_buf[word_n], buf + pos, (size_t)best); word_buf[word_n][best] = 0; word_n++; }
                    found++;
                    pos += best;
                }
                i = e;
            }
        }
    }
    return found;
}

// How much reward graphics a clear gets. It shrinks as the levels rise and when the picture is already giving way.
static float fx_density(void) {
    static const float QF[4] = {1.0f, 0.6f, 0.35f, 0.15f};
    float d = 1.0f - 0.07f * (float)(level - 1);
    return (d < 0.3f ? 0.3f : d) * QF[quality];
}
// Clears needed in all to reach a level. Each level takes a little longer than the one before, so the climb slows as it goes.
static int level_total(int lv) { return 8 * (lv - 1) + (lv - 1) * (lv - 2); }
// The game speeds up as levels rise. The land stays the same until a new game.
static void level_up_check(void) {
    int nl = level;
    while (cleared_events >= level_total(nl + 1)) nl++;
    if (nl > level) {
        level = nl;
        lvl_t = 3.0f;   // the place name in the left panel glows for a moment
    }
}

static void start_clear(bool bomb) {
    memset(mark, 0, sizeof mark);
    int lines = 0, nmark = 0;
    if (bomb) {   // a bomb is small, medium or big, and its edge is ragged, so no two blasts are alike
        int r = irange(0, 99);
        bomb_r = r < 35 ? 2 : r < 75 ? 3 : 4;
        for (int dy = -bomb_r - 1; dy <= bomb_r + 1; dy++) for (int dx = -bomb_r - 1; dx <= bomb_r + 1; dx++) {
            int x = pending_bomb_x + dx, y = pending_bomb_y + dy;
            if (x < 0 || x >= bw || y < 0 || y >= BROWS || !board[y][x].ch) continue;
            float lim = bomb_r + 0.3f + frange(-0.8f, 0.6f);
            if ((float)(dx * dx + dy * dy) > lim * lim) continue;
            mark[y][x] = true;
        }
    }
    for (int y = 0; y < BROWS; y++) {
        bool full = true;
        for (int x = 0; x < bw && full; x++) full = board[y][x].ch != 0;
        if (!full) continue;
        lines++;
        for (int x = 0; x < bw; x++) mark[y][x] = true;
        row_flash[y] = 1.0f;
    }
    int words = scan_words();
    for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) if (mark[y][x]) nmark++;
    if (!nmark && !bomb) {
        if (last_pending && chain == 0) last_valid = true;   // nothing was scored: this piece may be taken back
        last_pending = false;
        chain = 0;
        phase = PH_WAIT; phase_t = 0.12f;
        return;
    }
    last_pending = false; last_valid = false;
    float mult = 1.0f + 0.5f * chain;
    static const int LINE_PTS[7] = {0, 100, 300, 500, 800, 1200, 1600};
    int pts = LINE_PTS[lines > 6 ? 6 : lines];
    int wpts = 0, longest = 0;
    for (int i = 0; i < word_n; i++) {
        int l = (int)strlen((const char *)word_buf[i]);
        wpts += 10 * l * l;
        if (l >= longest) { longest = l; snprintf(banner, sizeof banner, "%s", (const char *)word_buf[i]); }
    }
    pts += wpts + (bomb ? 15 * nmark : 0);
    pts = (int)(pts * level * mult);
    score += pts;
    banner_pts = pts;
    if (word_n) { banner_t = banner_life = 2.2f; }
    else if (bomb && bomb_r >= 4) { snprintf(banner, sizeof banner, "BIG BOOM"); banner_t = banner_life = 1.6f; }
    else if (lines > 1 || chain > 0 || bomb) {   // no word, say what happened
        static const char *LN[] = {"", "", "DOUBLE", "TRIPLE", "QUAD", "FIVE", "SIX"};
        snprintf(banner, sizeof banner, "%s", bomb ? "BOOM" : lines > 1 ? LN[lines > 6 ? 6 : lines] : "CHAIN");
        banner_t = banner_life = 1.6f;
    }
    for (int i = 0; i < word_n; i++) wlog_push((const char *)word_buf[i]);
    lines_total += lines; words_total += words;
    cleared_events += lines + words + (bomb ? 1 : 0);
    level_up_check();
    if (bomb) {
        float cx = (float)(bx0 + pending_bomb_x * CELL + CELL / 2), cy = (float)(by0 + pending_bomb_y * CELL + CELL / 2);
        for (int i = 0; i < 4; i++) if (rings[i].life <= 0) { rings[i] = (typeof(rings[0])){cx, cy, 6, (bomb_r + 0.8f) * CELL / 0.7f, 0, 0.7f}; break; }
        int np = (int)((14 + bomb_r * 8) * (fx_density() + 0.15f));
        for (int i = 0; i < np; i++) { float a = frange(0, 6.28f), v = frange(30, 70 + bomb_r * 25); part_add(cx, cy, cosf(a) * v, sinf(a) * v - 20, frange(0.5f, 1.1f), 0, 255, irange(150, 230), irange(60, 120)); }
    }
    if (lines > 0 || bomb) {   // a row going shakes the board at once, hard, for a short moment
        shake_amp = fminf(8.0f + 3.0f * lines + (bomb ? 4.0f * bomb_r : 0.0f), 20.0f) * anim_scale();   // one row shakes as hard as two used to, and it goes up from there
        shake_dur = shake_t = shake_amp >= 1 ? 0.45f : 0;
    } else if (word_n) { shake_amp = 3.0f * anim_scale(); shake_dur = shake_t = shake_amp >= 1 ? 0.25f : 0; }
    fly_excite = quality == 0 ? 1.0f : 0.0f;
    phase = PH_FLASH; phase_t = 0;
}

static void lock_piece(void) {
    const Shape *s = &shapes[cur.shape];
    soft_block = held_down;   // a held Down must be let go and pressed again for the next piece
    last_valid = false; last_pending = false;
    if (cur.bomb) {
        pending_bomb_x = cur.px + s->c[cur.rot][0].x;
        pending_bomb_y = cur.py + s->c[cur.rot][0].y;
        start_clear(true);
        return;
    }
    bool topped = false;
    for (int i = 0; i < s->n; i++) {
        int yy = cur.py + s->c[cur.rot][i].y;
        if (yy < 0) { topped = true; continue; }   // a block left above the board ends the game
        Cell *c = &board[yy][cur.px + s->c[cur.rot][i].x];
        *c = (Cell){cur.letters[i], cur.hue, 0, 0, 0};
    }
    if (topped) { game_over(); return; }
    chain = 0;
    last_at = cur; last_orig = cur_orig; last_pending = !cur.bomb;   // it can be taken back if laying it scores nothing
    start_clear(false);
}

static void finish_flash(void) {
    float dens = fx_density();
    for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) {
        if (!mark[y][x]) continue;
        const uint8_t *c = HUES[board[y][x].hue];
        float cx = (float)(bx0 + x * CELL + CELL / 2), cy = (float)(by0 + y * CELL + CELL / 2);
        int sparks = (int)(3 * dens + frand());
        for (int k = 0; k < sparks; k++) part_add(cx + frange(-6, 6), cy + frange(-6, 6), frange(-60, 60), frange(-90, -10), frange(0.5f, 1.0f), 0, c[0], c[1], c[2]);
        if (frand() < dens) part_add(cx, cy, frange(-8, 8), frange(-26, -8), frange(2.5f, 4.5f), 1, 255, 235, 150);   // a block lets go of a firefly
        if (frand() < dens * 0.33f) part_add(cx, cy, frange(-8, 8), frange(-20, -6), frange(2.5f, 4.5f), 1, c[0], c[1], c[2]);
        board[y][x].ch = 0;
    }
    bool moving = false;
    for (int x = 0; x < bw; x++) {   // blocks above a removed block fall by the number of blocks removed below them
        int below = 0;
        for (int y = BROWS - 1; y >= 0; y--) {
            if (mark[y][x]) { below++; continue; }
            if (!board[y][x].ch || !below) continue;
            board[y + below][x] = board[y][x];
            board[y + below][x].off += below; board[y + below][x].vel = 0; board[y + below][x].flash = 0;
            board[y][x].ch = 0;
            moving = true;
        }
    }
    memset(mark, 0, sizeof mark);
    phase = PH_SETTLE; phase_t = 0;
    if (!moving) { chain++; start_clear(false); }
}

// ---------- keys. Called from the rules task the moment a key goes down or up.
// Changes one setting by a step, round the ends, and keeps Min blocks at or under Max blocks.
static void opt_change(int i, int d) {
    const OptDef *o = &OPTS[i];
    int n = o->hi - o->lo + 1;
    if (i == O_DAY && key_big) d *= 10;   // Shift or Ctrl: tens of minutes
    *o->val = o->lo + (((*o->val - o->lo + d) % n) + n) % n;
    if (i == O_MIN && min_blocks > max_blocks) max_blocks = min_blocks;
    if (i == O_MAX && max_blocks < min_blocks) min_blocks = max_blocks;
    settings_set(o->key, *o->val);
    settings_set("df_mn", min_blocks); settings_set("df_mx", max_blocks);
}
static void opts_load(void) {
    for (int i = 0; i < NOPT; i++) {
        int v = settings_get(OPTS[i].key, OPTS[i].def);
        *OPTS[i].val = v < OPTS[i].lo || v > OPTS[i].hi ? OPTS[i].def : v;
    }
    if (min_blocks > max_blocks) { min_blocks = 1; max_blocks = 6; }
}
#define MENU_N (NOPT + 3)   // Resume, the settings, New Game, Quit
static void open_menu(int from) { menu_from = from; state = ST_MENU; menu_sel = 0; }

static void game_key(int code, bool down) {
    if (!down) {   // releases are always followed so a key can never stay stuck on
        if (code == K_LEFT) { held_left = false; if (move_dir == -1) { move_dir = held_right ? 1 : 0; das_t = DAS_DELAY; } }
        else if (code == K_RIGHT) { held_right = false; if (move_dir == 1) { move_dir = held_left ? -1 : 0; das_t = DAS_DELAY; } }
        else if (code == K_DOWN) { held_down = false; soft_block = false; }
        return;
    }
    if (code == K_Q) { game_reset(state != ST_TITLE); return; }   // Q once starts a new game at once, from anywhere
    switch (state) {
        case ST_TITLE:   // Play first, then the settings
            if (code == K_UP) menu_sel = (menu_sel + NOPT) % (NOPT + 1);
            else if (code == K_DOWN) menu_sel = (menu_sel + 1) % (NOPT + 1);
            else if ((code == K_LEFT || code == K_RIGHT) && menu_sel >= 1) opt_change(menu_sel - 1, code == K_RIGHT ? 1 : -1);
            else if (code == K_ENTER || code == K_SPACE) game_reset(false);
            else if (code == K_ESC) platform_loader();
            break;
        case ST_PLAY:
            if (code == K_LEFT || code == K_RIGHT || code == K_DOWN || code == K_UP || code == K_X || code == K_Z || code == K_SLASH || code == K_CAPS) {
                flip_t = 0;   // a key for the piece always comes first: the flip slide stops and the shake dies down at once
                if (shake_t > 0.06f) shake_t = 0.06f;
            }
            if (code == K_LEFT) {
                held_left = true; move_dir = -1; das_t = DAS_DELAY; fx_l = 1; fx_l_bad = false;
                if (phase == PH_DROP && !try_move(-1)) fx_l_bad = true;
            } else if (code == K_RIGHT) {
                held_right = true; move_dir = 1; das_t = DAS_DELAY; fx_r = 1; fx_r_bad = false;
                if (phase == PH_DROP && !try_move(1)) fx_r_bad = true;
            } else if (code == K_DOWN) {
                held_down = true; soft_block = false; fx_d = 1;
                if (phase == PH_DROP && !grounded()) { cur.py++; score++; fall_t = 0; }   // the first row drops at once
            } else if (code == K_UP || code == K_X || code == K_Z || code == K_SLASH || code == K_CAPS) {
                int d = (code == K_Z || code == K_SLASH || code == K_CAPS) ? -1 : 1;   // / and Caps turn it the other way
                if (phase == PH_DROP) try_rotate(d); else irs_pending = d;
            } else if (code == K_BACKSPACE) bank_piece();
            else if (code == K_MINUS) long_piece();
            else if (code == K_BACKSLASH) piece_redo();
            else if (code == K_ENTER) { if (phase == PH_DROP) piece_flip(); else flip_pending = !flip_pending; }   // Enter mirrors the piece
            else if (code == K_SPACE || code == K_P) state = ST_PAUSE;
            else if (code == K_ESC) open_menu(ST_PLAY);
            break;
        case ST_PAUSE:
            if (code == K_SPACE || code == K_P) state = ST_PLAY;
            else if (code == K_ESC) open_menu(ST_PAUSE);   // Esc works in the pause, which shows nothing but the scenery
            break;
        case ST_OVER:
            if (code == K_ENTER || code == K_SPACE) game_reset(true);
            else if (code == K_ESC) open_menu(ST_OVER);
            break;
        case ST_MENU:   // Resume, the settings, New game, Mode 1
            if (code == K_UP) menu_sel = (menu_sel + MENU_N - 1) % MENU_N;
            else if (code == K_DOWN) menu_sel = (menu_sel + 1) % MENU_N;
            else if (code == K_LEFT && menu_sel >= 1 && menu_sel <= NOPT) opt_change(menu_sel - 1, -1);
            else if (code == K_RIGHT && menu_sel >= 1 && menu_sel <= NOPT) opt_change(menu_sel - 1, 1);
            else if (code == K_ESC || code == K_SPACE) state = menu_from;
            else if (code == K_ENTER) {
                if (menu_sel == 0) state = menu_from == ST_OVER ? ST_OVER : ST_PLAY;   // Resume goes back to the game, not to a pause
                else if (menu_sel == NOPT + 1) game_reset(true);
                else if (menu_sel == NOPT + 2) platform_loader();   // Quit goes to the loader
                else opt_change(menu_sel - 1, 1);
            }
            break;
    }
}

static void game_update(float dt) {
    if (banner_t > 0) banner_t -= dt;
    if (lvl_t > 0) lvl_t -= dt;
    // the key lights and the glide of the piece
    fx_l = fmaxf(0, fx_l - dt * 3.5f); fx_r = fmaxf(0, fx_r - dt * 3.5f); fx_d = fmaxf(0, fx_d - dt * 3.5f);
    if (held_left && fx_l < 0.55f) fx_l = 0.55f;
    if (held_right && fx_r < 0.55f) fx_r = 0.55f;
    if (held_down && !soft_block && fx_d < 0.55f) fx_d = 0.55f;
    if (shake_t > 0) { shake_t -= dt; if (shake_t < 0) shake_t = 0; }
    if (state == ST_OVER) { over_t += dt; return; }
    if (state != ST_PLAY) return;
    slide_x *= expf(-dt * 26.0f);   // the piece's glide, turn flash and flip slide only run while playing, so a pause or menu freezes them as they are
    if (fabsf(slide_x) < 0.4f) slide_x = 0;
    rot_flash = fmaxf(0, rot_flash - dt * 6.0f);
    if (flip_t > 0) { flip_t -= dt; if (flip_t < 0) flip_t = 0; }
    if (move_dir) {   // held side key: first move at once when pressed, then after a short wait it repeats
        das_t -= dt;
        while (das_t <= 0) {
            if (phase == PH_DROP && !try_move(move_dir)) { if (move_dir < 0) fx_l_bad = true; else fx_r_bad = true; }
            das_t += ARR_RATE;
        }
    }
    switch (phase) {
        case PH_DROP: {
            bool soft = held_down && !soft_block;
            float iv = fall_interval();
            if (soft && iv > SOFT_DROP) iv = SOFT_DROP;
            if (!grounded()) {
                fall_t += dt;
                while (fall_t >= iv && !grounded()) { cur.py++; fall_t -= iv; if (soft) score++; }
                if (grounded()) { fall_t = 0; lock_t = 0; }
            } else {
                fall_t = 0; lock_t += dt;
                float ld = cur.bomb ? 0.2f : LOCK_DELAY;
                if (soft) ld = 0.14f;
                if (lock_t >= ld) lock_piece();
            }
            break;
        }
        case PH_FLASH: {
            phase_t += dt;
            for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) if (mark[y][x]) board[y][x].flash = clampf(phase_t / 0.4f, 0, 1);
            if (phase_t >= 0.6f) finish_flash();
            break;
        }
        case PH_SETTLE: {
            bool moving = false;
            for (int y = 0; y < BROWS; y++) for (int x = 0; x < bw; x++) {
                Cell *c = &board[y][x];
                if (!c->ch || c->off <= 0) continue;
                c->vel += 34.0f * dt;
                c->off -= c->vel * dt;
                if (c->off <= 0) { c->off = 0; c->vel = 0; } else moving = true;
            }
            if (!moving) { chain++; start_clear(false); }
            break;
        }
        case PH_WAIT:
            phase_t -= dt;
            if (phase_t <= 0) spawn_next(false);
            break;
    }
}

// Copies what the picture needs. Called with the lock held.
static void snap_take(void) {
    S.state = state; S.phase = phase; S.bw = bw; S.bx0 = bx0; S.by0 = by0; S.bx1 = bx1; S.by1 = by1;
    S.level = level; S.lines_total = lines_total; S.words_total = words_total; S.word_idx = word_idx; S.speed_idx = speed_idx; for (int i = 0; i < NOPT; i++) S.optv[i] = *OPTS[i].val;
    S.menu_sel = menu_sel; S.menu_from = menu_from; S.bw_next = bw_next; S.banner_pts = banner_pts;
    S.score = score; S.hiscore = hiscore;
    memcpy(S.board, board, sizeof board);
    S.cur = cur; memcpy(S.nextq, nextq, sizeof nextq);
    memcpy(S.row_flash, row_flash, sizeof row_flash);
    memcpy(S.wlog, wlog, sizeof wlog); S.wlog_n = wlog_n; S.wlog_total = wlog_total;
    memcpy(S.banner, banner, sizeof banner); memcpy(S.lvl_text, lvl_text, sizeof lvl_text); memcpy(S.scene_name, scene_name, sizeof scene_name);
    S.banner_t = banner_t; S.banner_life = banner_life; S.lvl_t = lvl_t; S.over_t = over_t; S.fall_t = fall_t;
    S.bank = bank; S.bank_has = bank_has; S.bank_used = bank_used; S.cw = cw_active;
    S.shake = shake_t > 0 ? shake_amp * (shake_t / shake_dur) : 0;
    for (int j = 0; j < 6; j++) {   // a quick wiggly slide: a spring that settles in about a third of a second
        float e = 0.34f - flip_t;
        S.flip_x[j] = flip_t > 0 ? flip_off[j] * expf(-9.0f * e) * cosf(22.0f * e) : 0;
    }
    S.slide_x = slide_x; S.rot_flash = rot_flash; S.fx_l = fx_l; S.fx_r = fx_r; S.fx_d = fx_d;
    S.held_left = held_left; S.held_right = held_right; S.held_down = held_down; S.fx_l_bad = fx_l_bad; S.fx_r_bad = fx_r_bad;
    bool soft = held_down && !soft_block;
    float iv = fall_interval();
    S.fall_iv = soft && iv > SOFT_DROP ? SOFT_DROP : iv;
    S.grounded = true; S.ghost_y = cur.py;
    if (state == ST_PLAY || state == ST_PAUSE || state == ST_MENU) {
        S.grounded = grounded();
        int gy = cur.py;
        while (fits(&cur, cur.rot, cur.px, gy + 1)) gy++;
        S.ghost_y = gy;
    }
}
