// A plain text editor for the file manager. See app_edit.h.
// The text is one flat byte array (UTF-8, line endings kept as they are in the file) plus a list of where every line starts. Edits are kept as a list
// of inserts and deletes so Undo and Redo walk back and forward through them. Nothing is allocated until a file is opened and all of it is freed on close.
#include "app_edit.h"
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "a11_keys.h"
#include "app_popup.h"
#include "clipboard.h"
#include "esp_heap_caps.h"
#include "settings.h"
#include "vault.h"

#define MAX_TEXT (1024 * 1024)      // typing and pasting stop here
#define SLACK (32 * 1024)
#define U_MAX_BYTES (256 * 1024)    // how much undo history is kept
#define U_MAX_OPS 3000
#define TAB_W 4

#define K_ENTER 40
#define K_ESC 41
#define K_BKSP 42
#define K_TAB 43
#define K_SPACE 44
#define K_HOME 74
#define K_PGUP 75
#define K_DEL 76
#define K_END 77
#define K_PGDN 78
#define K_RIGHT 79
#define K_LEFT 80
#define K_DOWN 81
#define K_UP 82

typedef enum { M_EDIT, M_MENU, M_PROMPT, M_REPASK, M_CLOSEASK, M_SLEEPASK } mode_t_;
typedef enum { P_FIND, P_REPFIND, P_REPWITH, P_GOTO, P_SAVEAS } prompt_t;
enum { C_SAVE = 1, C_SAVEAS, C_FIND, C_REPLACE, C_GOTO, C_SELALL, C_CUT, C_COPY, C_PASTE, C_UNDO, C_REDO, C_DELLINE, C_DUPLINE, C_WRAP, C_NUMBERS, C_CLOSE };

typedef struct { int pos, len; char *data; bool ins; int grp; } uop_t;

static bool active;
static char path[520];
static char *buf;
static int len, cap;
static int *ls, nl, lscap;
static bool lines_dirty;
static int cur, anchor = -1, want_col = -1;
static int vtop, vsub, hscroll;
static bool follow;
static bool wrap_on, numbers, crlf, dirty;
static bool in_vault;           // the file is in the vault: no shared clipboard, no temporary file, everything wiped on close
static char *vclip;             // what was copied in the vault, in memory only
static int vclip_n;
static mode_t_ mode;
static popup_t pop;
static char note[80];
static int64_t note_until;
static int lay_cols = 80, lay_rows = 26, vh = 24, textw = 70, gutter, ww = 60;

static uop_t *uo;
static int un, utop, ucap;
static size_t ubytes;
static int grp_id, merge_mode;   // merge_mode 0 none, 1 typing, 2 backspacing, 3 deleting forward

static prompt_t prompt_kind;
static char prompt_text[160];
static int prompt_n;
static bool prompt_fresh;
static char last_find[160], rep_with[160];
static int rep_count;

// ---------- small things ----------
static void *big_alloc(size_t n) { void *p = heap_caps_malloc(n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); return p ? p : heap_caps_malloc(n, MALLOC_CAP_8BIT); }
// Text is wiped before it is freed, so what was in a file does not stay readable in memory after the editor closes. Growing a block copies it to a new
// one and wipes the old one, a plain realloc would leave the old text behind.
static void wipe(void *p, size_t n) { volatile unsigned char *v = p; while (n--) *v++ = 0; }
static void wipe_free(void *p, size_t n) { if (p) { wipe(p, n); free(p); } }
static void *big_alloc(size_t n);
static void *grow_text(void *old, size_t oldn, size_t newn) {
    char *p = big_alloc(newn);
    if (!p) return NULL;
    if (old) { memcpy(p, old, oldn < newn ? oldn : newn); wipe_free(old, oldn); }
    return p;
}
static void *big_realloc(void *old, size_t n) { void *p = heap_caps_realloc(old, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); return p ? p : heap_caps_realloc(old, n, MALLOC_CAP_8BIT); }
static int64_t now_us(void);
void edit_note(const char *m) { snprintf(note, sizeof note, "%s", m); note_until = now_us() + 2500000; }
static void notef(const char *fmt, int a) { char b[80]; snprintf(b, sizeof b, fmt, a); edit_note(b); }
const char *edit_text(int *l) { if (l) *l = len; return buf; }
bool edit_active(void) { return active; }
bool edit_dirty(void) { return active && dirty; }

#ifdef EDIT_HOST_TEST
static int64_t fake_now;
static int64_t now_us(void) { return fake_now += 1000; }
#else
#include "esp_timer.h"
static int64_t now_us(void) { return esp_timer_get_time(); }
#endif

// ---------- UTF-8 ----------
static int clen_at(int p) {
    if (p >= len) return 0;
    unsigned char c = (unsigned char)buf[p];
    int n = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
    if (n == 1 || p + n > len) return 1;
    for (int i = 1; i < n; i++) if (((unsigned char)buf[p + i] & 0xC0) != 0x80) return 1;
    return n;
}
static int prev_pos(int p) {
    if (p <= 0) return 0;
    int q = p - 1, back = 0;
    while (q > 0 && ((unsigned char)buf[q] & 0xC0) == 0x80 && back < 3) { q--; back++; }
    return q + clen_at(q) == p ? q : p - 1;
}
static int next_pos(int p) { int n = clen_at(p); return p + n; }
static uint16_t cp_at(int p) {
    unsigned char c = (unsigned char)buf[p];
    int n = clen_at(p);
    if (n == 1) return c < 0x80 ? c : '?';
    uint32_t v = n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
    for (int i = 1; i < n; i++) v = v << 6 | ((unsigned char)buf[p + i] & 0x3F);
    return v > 0xFFFF ? '?' : (uint16_t)v;
}
static bool word_ch(int p) { unsigned char c = (unsigned char)buf[p]; return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80; }

// ---------- lines ----------
static void rebuild_lines(void) {
    if (!ls) { lscap = 1024; ls = big_alloc(sizeof(int) * lscap); }
    nl = 1; ls[0] = 0;
    int p = 0;
    while (p < len) {
        char *q = memchr(buf + p, '\n', (size_t)(len - p));
        if (!q) break;
        p = (int)(q - buf) + 1;
        if (nl >= lscap) { lscap *= 2; int *n = big_realloc(ls, sizeof(int) * lscap); if (!n) break; ls = n; }
        ls[nl++] = p;
    }
    lines_dirty = false;
}
static void need_lines(void) { if (lines_dirty) rebuild_lines(); }
static int line_of(int pos) {
    need_lines();
    int a = 0, b = nl - 1;
    while (a < b) { int m = (a + b + 1) / 2; if (ls[m] <= pos) a = m; else b = m - 1; }
    return a;
}
static int line_end(int l) {   // where the text of the line stops, before its line ending
    need_lines();
    if (l + 1 >= nl) return len;
    int e = ls[l + 1] - 1;
    if (e > ls[l] && buf[e - 1] == '\r') e--;
    return e;
}
static int norm(int p) {   // never between a \r and its \n
    if (p < 0) p = 0;
    if (p > len) p = len;
    if (p > 0 && p < len && buf[p] == '\n' && buf[p - 1] == '\r') p--;
    return p;
}

// ---------- layout ----------
static int digits(int n) { int d = 1; while (n >= 10) { n /= 10; d++; } return d; }
static void prep(void) {
    need_lines();
    gutter = numbers ? digits(nl) + 1 : 0;
    textw = lay_cols - 1 - gutter;
    if (textw < 6) textw = 6;
    vh = lay_rows - 2;
    if (vh < 1) vh = 1;
    ww = wrap_on ? textw - 1 : INT_MAX / 4;
}
// the row of a line that starts at p. Returns where it ends, the next row starts there.
static int row_end(int p, int e) {
    if (!wrap_on) return e;
    int col = 0, q = p, brk = -1;
    while (q < e) {
        int n = clen_at(q);
        int adv = buf[q] == '\t' ? TAB_W - col % TAB_W : 1;
        if (col + adv > ww) return brk > p ? brk : (q > p ? q : q + n);
        col += adv;
        if (buf[q] == ' ') brk = q + n;
        q += n;
    }
    return e;
}
static int line_rows(int l) {
    int p = ls[l], e = line_end(l), n = 1;
    for (;;) { int end = row_end(p, e); if (end >= e) return n; p = end; n++; }
}
static void row_at(int l, int idx, int *s, int *e) {
    int p = ls[l], le = line_end(l);
    for (int i = 0;; i++) {
        int end = row_end(p, le);
        if (i == idx || end >= le) { *s = p; *e = end; return; }
        p = end;
    }
}
static int col_width(int from, int to) {   // columns from `from` to `to`, tabs counted to their stops
    int col = 0;
    for (int q = from; q < to; q += clen_at(q)) col += buf[q] == '\t' ? TAB_W - col % TAB_W : 1;
    return col;
}
static int offset_at(int rs, int re, int col) {   // the offset in a row that is at a column, or the end of the row
    int c = 0, q = rs;
    while (q < re) {
        int adv = buf[q] == '\t' ? TAB_W - c % TAB_W : 1;
        if (c + adv > col) break;
        c += adv; q += clen_at(q);
    }
    return q;
}
static void cursor_rc(int pos, int *l, int *ridx, int *col) {
    *l = line_of(pos);
    int p = ls[*l], le = line_end(*l);
    if (pos > le) pos = le;
    for (int i = 0;; i++) {
        int end = row_end(p, le);
        if (pos < end || end >= le) { *ridx = i; *col = col_width(p, pos); return; }
        p = end;
    }
}
static void top_back(int n) {
    while (n-- > 0) {
        if (vsub > 0) vsub--;
        else if (vtop > 0) { vtop--; vsub = line_rows(vtop) - 1; }
        else break;
    }
}
static void top_forward(int n) {
    while (n-- > 0) {
        if (vsub + 1 < line_rows(vtop)) vsub++;
        else if (vtop + 1 < nl) { vtop++; vsub = 0; }
        else break;
    }
}
static void scroll_to_cursor(void) {
    prep();
    if (vtop >= nl) { vtop = nl - 1; vsub = 0; }
    if (vsub >= line_rows(vtop)) vsub = line_rows(vtop) - 1;
    int l, ridx, col;
    cursor_rc(cur, &l, &ridx, &col);
    if (l < vtop || (l == vtop && ridx < vsub)) { vtop = l; vsub = ridx; }
    else {
        int d = 0, ll = vtop, rr = vsub;
        while (ll < l && d < vh + 1) { d += line_rows(ll) - rr; rr = 0; ll++; }
        if (ll == l) d += ridx - rr; else d = vh + 1;
        if (d >= vh) { vtop = l; vsub = ridx; top_back(vh - 1); }
    }
    if (wrap_on) hscroll = 0;
    else {
        if (col < hscroll) hscroll = col > 4 ? col - 4 : 0;
        if (col >= hscroll + textw - 1) hscroll = col - textw + 5;
        if (hscroll < 0) hscroll = 0;
    }
    follow = false;
}

// ---------- the text and its history ----------
static bool ensure(int add) {
    if (len + add + 1 <= cap) return true;
    if (len + add > MAX_TEXT) return false;
    int nc = len + add + SLACK;
    char *n = grow_text(buf, (size_t)len + 1, (size_t)nc);
    if (!n) return false;
    buf = n; cap = nc;
    return true;
}
static void raw_ins(int pos, const char *s, int n) {
    memmove(buf + pos + n, buf + pos, (size_t)(len - pos));
    memcpy(buf + pos, s, (size_t)n);
    len += n; buf[len] = 0;
    lines_dirty = true; dirty = true;
}
static void raw_del(int pos, int n) {
    memmove(buf + pos, buf + pos + n, (size_t)(len - pos - n));
    len -= n; buf[len] = 0;
    lines_dirty = true; dirty = true;
}
static void u_drop_redo(void) {
    for (int i = un; i < utop; i++) { ubytes -= (size_t)uo[i].len; wipe_free(uo[i].data, (size_t)uo[i].len); }
    utop = un;
}
static void u_trim(void) {
    while (utop > 1 && (ubytes > U_MAX_BYTES || utop > U_MAX_OPS)) {
        int g = uo[0].grp, k = 0;
        while (k < utop && uo[k].grp == g) { ubytes -= (size_t)uo[k].len; wipe_free(uo[k].data, (size_t)uo[k].len); k++; }
        memmove(uo, uo + k, sizeof(uop_t) * (size_t)(utop - k));
        utop -= k; un -= k;
        if (un < 0) un = 0;
    }
}
static uop_t *u_push(void) {
    u_drop_redo();
    if (utop >= ucap) { int nc = ucap ? ucap * 2 : 256; uop_t *n = big_realloc(uo, sizeof(uop_t) * (size_t)nc); if (!n) return NULL; uo = n; ucap = nc; }
    uop_t *o = &uo[utop++]; un = utop;
    memset(o, 0, sizeof *o);
    o->grp = grp_id;
    return o;
}
static void begin_cmd(int m) { if (m == 0 || m != merge_mode) grp_id++; merge_mode = m; }
static void do_ins(int pos, const char *s, int n) {
    if (n <= 0 || !ensure(n)) return;
    if (merge_mode == 1 && un > 0 && un == utop && uo[un - 1].ins && uo[un - 1].grp == grp_id && uo[un - 1].pos + uo[un - 1].len == pos && n == 1 && s[0] != '\n' && uo[un - 1].len < 400) {
        uop_t *o = &uo[un - 1];
        char *d = grow_text(o->data, (size_t)o->len, (size_t)o->len + 1);
        if (d) { o->data = d; d[o->len++] = s[0]; ubytes++; raw_ins(pos, s, n); return; }
    }
    uop_t *o = u_push();
    if (o) { o->data = big_alloc((size_t)n); if (o->data) memcpy(o->data, s, (size_t)n); o->pos = pos; o->len = o->data ? n : 0; o->ins = true; ubytes += (size_t)o->len; }
    raw_ins(pos, s, n);
    u_trim();
}
static void do_del(int pos, int n) {
    if (n <= 0 || pos < 0 || pos + n > len) return;
    if ((merge_mode == 2 || merge_mode == 3) && un > 0 && un == utop && !uo[un - 1].ins && uo[un - 1].grp == grp_id && uo[un - 1].len + n < 400) {
        uop_t *o = &uo[un - 1];
        if ((merge_mode == 2 && o->pos == pos + n) || (merge_mode == 3 && o->pos == pos)) {
            char *d = grow_text(o->data, (size_t)o->len, (size_t)(o->len + n));
            if (d) {
                if (merge_mode == 2) { memmove(d + n, d, (size_t)o->len); memcpy(d, buf + pos, (size_t)n); o->pos = pos; }
                else memcpy(d + o->len, buf + pos, (size_t)n);
                o->data = d; o->len += n; ubytes += (size_t)n;
                raw_del(pos, n);
                return;
            }
        }
    }
    uop_t *o = u_push();
    if (o) { o->data = big_alloc((size_t)n); if (o->data) memcpy(o->data, buf + pos, (size_t)n); o->pos = pos; o->len = o->data ? n : 0; o->ins = false; ubytes += (size_t)o->len; }
    raw_del(pos, n);
    u_trim();
}
static void undo_cmd(void) {
    if (un == 0) { edit_note("Nothing to undo"); return; }
    int g = uo[un - 1].grp;
    while (un > 0 && uo[un - 1].grp == g) {
        uop_t *o = &uo[--un];
        if (o->ins) { raw_del(o->pos, o->len); cur = o->pos; }
        else { raw_ins(o->pos, o->data, o->len); cur = o->pos + o->len; }
    }
    cur = norm(cur); anchor = -1; merge_mode = 0; want_col = -1; follow = true;
}
static void redo_cmd(void) {
    if (un >= utop) { edit_note("Nothing to redo"); return; }
    int g = uo[un].grp;
    while (un < utop && uo[un].grp == g) {
        uop_t *o = &uo[un++];
        if (o->ins) { raw_ins(o->pos, o->data, o->len); cur = o->pos + o->len; }
        else { raw_del(o->pos, o->len); cur = o->pos; }
    }
    cur = norm(cur); anchor = -1; merge_mode = 0; want_col = -1; follow = true;
}
static void u_free(void) {
    for (int i = 0; i < utop; i++) wipe_free(uo[i].data, (size_t)uo[i].len);
    free(uo); uo = NULL; un = utop = ucap = 0; ubytes = 0;
}

// ---------- selection and the clipboard ----------
static bool sel_range(int *a, int *b) {
    if (anchor < 0 || anchor == cur) return false;
    *a = anchor < cur ? anchor : cur; *b = anchor < cur ? cur : anchor;
    return true;
}
static void delete_selection(void) {
    int a, b;
    if (!sel_range(&a, &b)) { anchor = -1; return; }
    do_del(a, b - a);
    cur = a; anchor = -1;
}
static void insert_text(const char *s, int n) {
    int a, b;
    if (sel_range(&a, &b)) delete_selection();   // the caller has started the command, so the delete and the insert undo together
    if (len + n > MAX_TEXT) { edit_note("Too big, 1 MB is the most"); return; }
    do_ins(cur, s, n);
    cur += n; want_col = -1; follow = true;
}
static const char *nlstr(void) { return crlf ? "\r\n" : "\n"; }
static void put_text_cmd(const char *s, int n, bool fix_nl) {   // typed or pasted text, newlines made to match the file
    if (!fix_nl) { insert_text(s, n); return; }
    char *tmp = big_alloc((size_t)n * 2 + 2);
    if (!tmp) return;
    int k = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] == '\r') continue;
        if (s[i] == '\n' && crlf) tmp[k++] = '\r';
        tmp[k++] = s[i];
    }
    insert_text(tmp, k);
    wipe_free(tmp, (size_t)n * 2 + 2);
}
static bool copy_range(int a, int b) {
    if (in_vault) {   // inside the vault a copy stays in memory here and is wiped when the editor closes, it never reaches the shared clipboard
        wipe_free(vclip, (size_t)vclip_n + 1);
        vclip = big_alloc((size_t)(b - a) + 1);
        vclip_n = 0;
        if (!vclip) { edit_note("Not enough memory to copy"); return false; }
        for (int i = a; i < b; i++) if (buf[i] != '\r') vclip[vclip_n++] = buf[i];
        vclip[vclip_n] = 0;
        return vclip_n > 0;
    }
    if (b - a > CLIP_MAX_LEN) { edit_note("Too long for the clipboard, 1000 characters is the most"); return false; }
    char t[CLIP_MAX_LEN + 1];
    int k = 0;
    for (int i = a; i < b; i++) if (buf[i] != '\r') t[k++] = buf[i];
    t[k] = 0;
    bool ok = k && clipboard_add(t);
    wipe(t, sizeof t);
    if (!ok) { edit_note("Nothing to copy"); return false; }
    return true;
}
static void cmd_copy(bool cut) {
    int a, b;
    if (!sel_range(&a, &b)) {   // with nothing selected the whole line is used, as in most editors
        int l = line_of(cur);
        a = ls[l]; b = l + 1 < nl ? ls[l + 1] : len;
        if (a == b) { edit_note("Nothing to copy"); return; }
    }
    if (!copy_range(a, b)) return;
    if (cut) { begin_cmd(0); do_del(a, b - a); cur = norm(a); anchor = -1; want_col = -1; follow = true; edit_note("Cut"); }
    else edit_note("Copied");
}
static void cmd_paste(void) {
    const char *t = in_vault && vclip_n ? vclip : clipboard_count() ? clipboard_get(0) : NULL;
    if (!t) { edit_note("The clipboard is empty"); return; }
    begin_cmd(0);
    put_text_cmd(t, (int)strlen(t), true);
}

// ---------- moving ----------
static int move_vert(int pos, int dir, int want) {   // one visual row up or down, keeping the column
    int l, ridx, col;
    cursor_rc(pos, &l, &ridx, &col);
    if (want < 0) want = col;
    int s, e;
    if (dir < 0) {
        if (ridx > 0) row_at(l, ridx - 1, &s, &e);
        else if (l > 0) row_at(l - 1, line_rows(l - 1) - 1, &s, &e);
        else return 0;
    } else {
        if (ridx + 1 < line_rows(l)) row_at(l, ridx + 1, &s, &e);
        else if (l + 1 < nl) row_at(l + 1, 0, &s, &e);
        else return len;
    }
    int q = offset_at(s, e, want);
    // on a wrapped row the end offset belongs to the next row, so stay on this one
    if (q >= e && e > s && e < line_end(line_of(s))) q = prev_pos(e);
    return q;
}
static int word_left(int p) {
    while (p > 0 && !word_ch(prev_pos(p))) p = prev_pos(p);
    while (p > 0 && word_ch(prev_pos(p))) p = prev_pos(p);
    return p;
}
static int word_right(int p) {
    while (p < len && !word_ch(p)) p = next_pos(p);
    while (p < len && word_ch(p)) p = next_pos(p);
    return p;
}
static void move_to(int p, bool extend, bool keep_col) {
    if (extend) { if (anchor < 0) anchor = cur; }
    else anchor = -1;
    cur = norm(p);
    if (!keep_col) want_col = -1;
    merge_mode = 0; follow = true;
}
static int row_start_of(int pos) { int l, r, c; cursor_rc(pos, &l, &r, &c); int s, e; row_at(l, r, &s, &e); return s; }
static int row_end_of(int pos) { int l, r, c; cursor_rc(pos, &l, &r, &c); int s, e; row_at(l, r, &s, &e); if (e < line_end(l)) e = prev_pos(e); return e; }

// ---------- finding ----------
static bool match_at(int p, const char *t, int tl, bool icase) {
    if (p + tl > len) return false;
    for (int i = 0; i < tl; i++) {
        unsigned char a = (unsigned char)buf[p + i], b = (unsigned char)t[i];
        if (icase) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; }
        if (a != b) return false;
    }
    return true;
}
static bool smart_icase(const char *t) { for (; *t; t++) if (*t >= 'A' && *t <= 'Z') return false; return true; }   // a capital letter in the term means match case
static int find_pos(const char *t, int from, bool fwd) {
    int tl = (int)strlen(t);
    if (!tl) return -1;
    bool ic = smart_icase(t);
    if (fwd) {
        for (int p = from; p + tl <= len; p++) if (match_at(p, t, tl, ic)) return p;
        for (int p = 0; p < from && p + tl <= len; p++) if (match_at(p, t, tl, ic)) return p;
    } else {
        for (int p = from - 1; p >= 0; p--) if (match_at(p, t, tl, ic)) return p;
        for (int p = len - tl; p >= from && p >= 0; p--) if (match_at(p, t, tl, ic)) return p;
    }
    return -1;
}
static bool do_find(bool fwd) {
    if (!last_find[0]) return false;
    int a, b, from = cur;
    if (sel_range(&a, &b)) from = fwd ? b : a;
    int p = find_pos(last_find, from, fwd);
    if (p < 0) { edit_note("Not found"); return false; }
    int tl = (int)strlen(last_find);
    anchor = p; cur = p + tl; merge_mode = 0; want_col = -1; follow = true;
    return true;
}

// ---------- saving ----------
static bool save_to(const char *p) {
    if (in_vault && !strncmp(p, VAULT_MOUNT "/", sizeof VAULT_MOUNT)) {   // the vault takes whole files and replaces one of the same name
        vf_t *f = vault_put_begin(p + sizeof VAULT_MOUNT);
        if (!f) { edit_note("Could not save, is the vault open?"); return false; }
        bool ok = len == 0 || vault_put_write(f, buf, (size_t)len);
        if (!vault_put_end(f, ok)) { edit_note("Could not save to the vault"); return false; }
        return true;
    }
    char tmp[540];
    snprintf(tmp, sizeof tmp, "%.519s.tmp", p);
    FILE *f = fopen(tmp, "wb");
    if (!f) { edit_note("Could not write the file"); return false; }
    bool ok = len == 0 || fwrite(buf, 1, (size_t)len, f) == (size_t)len;
    ok = fclose(f) == 0 && ok;
    if (!ok) { remove(tmp); edit_note("Could not save, is the card full?"); return false; }
    remove(p);
    if (rename(tmp, p) != 0) { edit_note("Could not finish saving"); return false; }
    return true;
}
static bool do_save(void) {
    if (!save_to(path)) return false;
    dirty = false; merge_mode = 0;
    edit_note("Saved");
    return true;
}

// ---------- opening and closing ----------
void edit_close(void) {
    wipe_free(buf, (size_t)cap); free(ls); u_free();
    buf = NULL; ls = NULL; len = cap = nl = lscap = 0;
    wipe_free(vclip, (size_t)vclip_n + 1); vclip = NULL; vclip_n = 0;
    if (in_vault) { wipe(last_find, sizeof last_find); wipe(rep_with, sizeof rep_with); }   // what was searched for in the vault goes too
    wipe(prompt_text, sizeof prompt_text); wipe(note, sizeof note);
    in_vault = false;
    active = false; dirty = false; anchor = -1;
}
bool edit_open(const char *p, char *err, size_t errcap) {
    if (active) edit_close();
    struct stat st;
    if (stat(p, &st) != 0) { snprintf(err, errcap, "That file is not there."); return false; }
    if (st.st_size > EDIT_MAX_FILE) { snprintf(err, errcap, "%ld KB is more than the %d KB this can edit.", (long)(st.st_size / 1024), EDIT_MAX_FILE / 1024); return false; }
    FILE *f = fopen(p, "rb");
    if (!f) { snprintf(err, errcap, "Could not open that file."); return false; }
    cap = (int)st.st_size + SLACK;
    buf = big_alloc((size_t)cap);
    if (!buf) { fclose(f); snprintf(err, errcap, "Not enough memory to open it."); cap = 0; return false; }
    size_t n = fread(buf, 1, (size_t)st.st_size, f);
    fclose(f);
    if (n != (size_t)st.st_size) { wipe_free(buf, (size_t)cap); buf = NULL; cap = 0; snprintf(err, errcap, "Could not read all of it."); return false; }
    len = (int)n; buf[len] = 0;
    if (memchr(buf, 0, (size_t)len)) { wipe_free(buf, (size_t)cap); buf = NULL; cap = len = 0; snprintf(err, errcap, "This looks like a binary file, not text."); return false; }
    snprintf(path, sizeof path, "%s", p);
    in_vault = !strncmp(p, VAULT_MOUNT "/", sizeof VAULT_MOUNT);
    int crs = 0, lfs = 0;
    for (int i = 0; i < len; i++) if (buf[i] == '\n') { lfs++; if (i && buf[i - 1] == '\r') crs++; }
    crlf = lfs > 0 && crs * 2 > lfs;
    active = true; dirty = false; mode = M_EDIT;
    cur = 0; anchor = -1; want_col = -1; vtop = vsub = hscroll = 0; follow = true;
    un = utop = 0; ubytes = 0; grp_id = 0; merge_mode = 0; note[0] = 0;
    wrap_on = settings_get("ed_wrap", 1) != 0;
    numbers = settings_get("ed_ln", 0) != 0;
    lines_dirty = true;
    rebuild_lines();
    return true;
}

// ---------- editing commands ----------
static void cmd_newline(void) {
    begin_cmd(0);
    int l = line_of(cur), s = ls[l];
    int ie = s;
    while (ie < cur && (buf[ie] == ' ' || buf[ie] == '\t')) ie++;
    char t[256];
    int k = 0;
    const char *nls = nlstr();
    t[k++] = nls[0]; if (nls[1]) t[k++] = nls[1];
    for (int i = s; i < ie && k < 250; i++) t[k++] = buf[i];   // the next line starts with the same indent
    insert_text(t, k);
}
static void cmd_backspace(bool word) {
    int a, b;
    if (sel_range(&a, &b)) { begin_cmd(0); delete_selection(); want_col = -1; follow = true; return; }
    if (cur <= 0) return;
    int from = prev_pos(cur);
    if (word) { from = word_left(cur); if (from == cur) from = prev_pos(cur); begin_cmd(0); }
    else begin_cmd(2);
    if (buf[from] == '\n' && from > 0 && buf[from - 1] == '\r') from--;   // a CRLF goes as one
    do_del(from, cur - from);
    cur = norm(from); want_col = -1; follow = true;
}
static void cmd_delete(bool word) {
    int a, b;
    if (sel_range(&a, &b)) { begin_cmd(0); delete_selection(); want_col = -1; follow = true; return; }
    if (cur >= len) return;
    int to = word ? word_right(cur) : next_pos(cur);
    if (word) begin_cmd(0); else begin_cmd(3);
    if (buf[cur] == '\r' && cur + 1 < len && buf[cur + 1] == '\n') to = cur + 2;
    do_del(cur, to - cur);
    want_col = -1; follow = true;
}
static void cmd_tab(bool shift) {
    int a, b;
    bool has = sel_range(&a, &b);
    int l0 = line_of(has ? a : cur), l1 = line_of(has ? (b > a && buf[b - 1] == '\n' ? b - 1 : b) : cur);
    if (!shift && !has) {   // a tab key inserts spaces up to the next stop
        int col = col_width(ls[line_of(cur)], cur);
        char sp[TAB_W + 1];
        int n = TAB_W - col % TAB_W;
        memset(sp, ' ', (size_t)n);
        begin_cmd(1);
        insert_text(sp, n);
        return;
    }
    begin_cmd(0);
    int sa = anchor, sc = cur;
    for (int l = l1; l >= l0; l--) {
        int s = ls[l], e = line_end(l);
        if (!shift) { if (e > s) { do_ins(s, "    ", TAB_W); if (sa >= s) sa += TAB_W; if (sc >= s) sc += TAB_W; } }
        else {
            int k = 0;
            while (k < TAB_W && s + k < e && buf[s + k] == ' ') k++;
            if (k == 0 && s < e && buf[s] == '\t') k = 1;
            if (k) { do_del(s, k); if (sa >= s + k) sa -= k; else if (sa > s) sa = s; if (sc >= s + k) sc -= k; else if (sc > s) sc = s; }
        }
        need_lines();
    }
    anchor = has ? sa : -1; cur = norm(sc);
    want_col = -1; follow = true;
}
static void cmd_delete_line(void) {
    begin_cmd(0);
    int l = line_of(cur);
    int a = ls[l], b = l + 1 < nl ? ls[l + 1] : len;
    if (l + 1 >= nl && l > 0) { a = ls[l] - 1; if (a > 0 && buf[a - 1] == '\r') a--; }   // the last line has no break after it, so the one before it goes
    if (b - a <= 0) return;
    do_del(a, b - a);
    need_lines();
    cur = ls[l < nl ? l : nl - 1];
    anchor = -1; want_col = -1; follow = true;
}
static void cmd_dup_line(void) {
    begin_cmd(0);
    int l = line_of(cur), s = ls[l], e = line_end(l);
    int col = cur - s;
    int n = e - s;
    char *t = big_alloc((size_t)n + 3);
    if (!t) return;
    const char *nls = nlstr();
    int k = 0;
    memcpy(t, buf + s, (size_t)n); k = n;
    int at = l + 1 < nl ? ls[l + 1] : len;
    if (l + 1 >= nl) {   // the last line has no break after it, so put one in front of the copy
        char *u = big_alloc((size_t)n + 4);
        if (!u) { wipe_free(t, (size_t)n + 3); return; }
        int j = 0;
        u[j++] = nls[0]; if (nls[1]) u[j++] = nls[1];
        memcpy(u + j, buf + s, (size_t)n); j += n;
        wipe_free(t, (size_t)n + 3);
        do_ins(len, u, j);
        wipe_free(u, (size_t)n + 4);
        cur = norm(len - n + col);
    } else {
        t[k++] = nls[0]; if (nls[1]) t[k++] = nls[1];
        do_ins(at, t, k);
        wipe_free(t, (size_t)n + 3);
        cur = norm(at + col);
    }
    anchor = -1; want_col = -1; follow = true;
}
static void cmd_select_all(void) { anchor = 0; cur = len; merge_mode = 0; follow = true; }

// ---------- the menu ----------
static char lab_wrap[32], lab_num[32];
static void open_menu(void) {
    memset(&pop, 0, sizeof pop);
    pop.title = "Edit";
    int n = 0;
    snprintf(lab_wrap, sizeof lab_wrap, "Wrap long lines: %s", wrap_on ? "on" : "off");
    snprintf(lab_num, sizeof lab_num, "Line numbers: %s", numbers ? "on" : "off");
    pop.items[n++] = (popup_item_t){"Ctrl S", "Save", C_SAVE};
    pop.items[n++] = (popup_item_t){"", "Save as...", C_SAVEAS};
    pop.items[n++] = (popup_item_t){"Ctrl F", "Find", C_FIND};
    pop.items[n++] = (popup_item_t){"Ctrl H", "Replace", C_REPLACE};
    pop.items[n++] = (popup_item_t){"Ctrl G", "Go to line", C_GOTO};
    pop.items[n++] = (popup_item_t){"Ctrl A", "Select all", C_SELALL};
    pop.items[n++] = (popup_item_t){"Ctrl X", "Cut", C_CUT};
    pop.items[n++] = (popup_item_t){"Ctrl C", "Copy", C_COPY};
    pop.items[n++] = (popup_item_t){"Ctrl V", "Paste", C_PASTE};
    pop.items[n++] = (popup_item_t){"Ctrl Z", "Undo", C_UNDO};
    pop.items[n++] = (popup_item_t){"Ctrl Y", "Redo", C_REDO};
    pop.items[n++] = (popup_item_t){"Ctrl K", "Delete line", C_DELLINE};
    pop.items[n++] = (popup_item_t){"Ctrl D", "Copy line below", C_DUPLINE};
    pop.items[n++] = (popup_item_t){"", lab_wrap, C_WRAP};
    pop.items[n++] = (popup_item_t){"", lab_num, C_NUMBERS};
    pop.items[n++] = (popup_item_t){"Ctrl Q", "Close", C_CLOSE};
    pop.n = n;
    mode = M_MENU;
}
static void open_prompt(prompt_t k, const char *label_unused, const char *initial) {
    (void)label_unused;
    prompt_kind = k;
    snprintf(prompt_text, sizeof prompt_text, "%s", initial ? initial : "");
    prompt_n = (int)strlen(prompt_text);
    prompt_fresh = prompt_n > 0;
    mode = M_PROMPT;
}
static void start_close(void) {
    if (!dirty) { edit_close(); return; }
    mode = M_CLOSEASK;
}
static edit_res_t run_cmd(int id) {
    mode = M_EDIT;
    switch (id) {
        case C_SAVE: do_save(); break;
        case C_SAVEAS: { const char *b = strrchr(path, '/'); open_prompt(P_SAVEAS, "Save as", b ? b + 1 : path); break; }
        case C_FIND: { int a, b; char init[160]; init[0] = 0; if (sel_range(&a, &b) && b - a < 120 && !memchr(buf + a, '\n', (size_t)(b - a))) { memcpy(init, buf + a, (size_t)(b - a)); init[b - a] = 0; } open_prompt(P_FIND, "Find", init[0] ? init : last_find); break; }
        case C_REPLACE: open_prompt(P_REPFIND, "Replace", last_find); break;
        case C_GOTO: open_prompt(P_GOTO, "Go to line", ""); break;
        case C_SELALL: cmd_select_all(); break;
        case C_CUT: cmd_copy(true); break;
        case C_COPY: cmd_copy(false); break;
        case C_PASTE: cmd_paste(); break;
        case C_UNDO: undo_cmd(); break;
        case C_REDO: redo_cmd(); break;
        case C_DELLINE: cmd_delete_line(); break;
        case C_DUPLINE: cmd_dup_line(); break;
        case C_WRAP: wrap_on = !wrap_on; settings_set("ed_wrap", wrap_on); hscroll = 0; follow = true; break;
        case C_NUMBERS: numbers = !numbers; settings_set("ed_ln", numbers); follow = true; break;
        case C_CLOSE: start_close(); if (!active) return EDIT_CLOSED; break;
        default: break;
    }
    return EDIT_KEEP;
}
static int chord_id(uint16_t code) {   // Ctrl with a letter
    switch (code) {
        case 22: return C_SAVE; case 9: return C_FIND; case 11: return C_REPLACE; case 10: return C_GOTO; case 4: return C_SELALL;
        case 27: return C_CUT; case 6: return C_COPY; case 25: return C_PASTE; case 29: return C_UNDO; case 28: return C_REDO;
        case 14: return C_DELLINE; case 7: return C_DUPLINE; case 20: return C_CLOSE;
        default: return 0;
    }
}

// ---------- replace ----------
static void rep_next(void) {
    int p = -1;
    int tl = (int)strlen(last_find);
    if (tl) {   // from the cursor to the end only, a replace run does not wrap
        bool ic = smart_icase(last_find);
        for (int q = cur; q + tl <= len; q++) if (match_at(q, last_find, tl, ic)) { p = q; break; }
    }
    if (p < 0) { notef(rep_count == 1 ? "Replaced %d match" : "Replaced %d matches", rep_count); mode = M_EDIT; anchor = -1; return; }
    anchor = p; cur = p + tl; want_col = -1; follow = true; mode = M_REPASK;
}
static void rep_one(void) {
    int a, b;
    if (!sel_range(&a, &b)) return;
    int rl = (int)strlen(rep_with);
    do_del(a, b - a);
    do_ins(a, rep_with, rl);
    cur = a + rl; anchor = -1; rep_count++;
}
static void rep_all(void) {
    for (int guard = 0; guard < 200000 && mode == M_REPASK; guard++) { rep_one(); rep_next(); }
}

// ---------- keys ----------
static edit_res_t key_prompt(uint16_t code, bool shift, bool ctrl) {
    char c = a11_hid_to_char(code, shift, false);
    if (code == K_ESC) { mode = M_EDIT; return EDIT_KEEP; }
    if (code == K_BKSP) { if (ctrl) prompt_n = 0; else if (prompt_n) prompt_n--; prompt_text[prompt_n] = 0; prompt_fresh = false; return EDIT_KEEP; }
    if (code == K_UP && prompt_kind == P_FIND) { snprintf(last_find, sizeof last_find, "%s", prompt_text); do_find(false); return EDIT_KEEP; }
    if (code == K_ENTER || (code == K_DOWN && prompt_kind == P_FIND)) {
        switch (prompt_kind) {
            case P_FIND:
                if (!prompt_n) { mode = M_EDIT; break; }
                snprintf(last_find, sizeof last_find, "%s", prompt_text);
                do_find(true);   // the bar stays open so Enter again goes to the next one
                break;
            case P_REPFIND:
                if (!prompt_n) { mode = M_EDIT; break; }
                snprintf(last_find, sizeof last_find, "%s", prompt_text);
                open_prompt(P_REPWITH, "With", rep_with);
                break;
            case P_REPWITH:
                snprintf(rep_with, sizeof rep_with, "%s", prompt_text);
                rep_count = 0; begin_cmd(0); anchor = -1;
                rep_next();
                break;
            case P_GOTO: {
                int n = atoi(prompt_text);
                mode = M_EDIT;
                if (n < 1) break;
                if (n > nl) n = nl;
                move_to(ls[n - 1], false, false);
                break;
            }
            case P_SAVEAS: {
                mode = M_EDIT;
                if (!prompt_n) break;
                char np[500], dir[520];
                snprintf(dir, sizeof dir, "%s", path);
                char *sl = strrchr(dir, '/');
                if (sl) *sl = 0;
                snprintf(np, sizeof np, "%.319s/%.160s", dir, prompt_text);
                struct stat st;
                if (strcmp(np, path) && stat(np, &st) == 0) { edit_note("There is already a file with that name"); break; }
                if (save_to(np)) { snprintf(path, sizeof path, "%s", np); dirty = false; edit_note("Saved"); }
                break;
            }
        }
        return EDIT_KEEP;
    }
    if (c >= 32 && c < 127 && (prompt_kind != P_SAVEAS || (c != '/' && c != '\\' && c != ':' && c != '*' && c != '?' && c != '"' && c != '<' && c != '>' && c != '|')) &&
        (prompt_kind != P_GOTO || (c >= '0' && c <= '9'))) {
        if (prompt_fresh) { prompt_n = 0; prompt_fresh = false; }   // typing over the suggestion replaces it
        if (prompt_n < (int)sizeof prompt_text - 2) { prompt_text[prompt_n++] = c; prompt_text[prompt_n] = 0; }
    }
    return EDIT_KEEP;
}

edit_res_t edit_key(uint16_t code, bool shift, bool ctrl, bool alt) {
    if (!active) return EDIT_CLOSED;
    prep();
    char c = a11_hid_to_char(code, shift, false);
    switch (mode) {
        case M_MENU: {
            if (ctrl && c) { int id = (code == 29 && shift) ? C_REDO : chord_id(code); if (id) return run_cmd(id); }
            int r = popup_key(&pop, code, c);
            if (r == POPUP_OPEN) return EDIT_KEEP;
            if (r == POPUP_CLOSED) { mode = M_EDIT; return EDIT_KEEP; }
            return run_cmd(r);
        }
        case M_PROMPT: return key_prompt(code, shift, ctrl);
        case M_REPASK:
            if (c == 'y') { rep_one(); rep_next(); }
            else if (c == 'n') { anchor = -1; rep_next(); }
            else if (c == 'a') rep_all();
            else if (code == K_ESC || c == 'q') { notef(rep_count == 1 ? "Replaced %d match" : "Replaced %d matches", rep_count); mode = M_EDIT; anchor = -1; }
            return EDIT_KEEP;
        case M_CLOSEASK:
        case M_SLEEPASK:
            if (c == 'y') { if (do_save()) { bool sl = mode == M_SLEEPASK; edit_close(); return sl ? EDIT_CLOSED_SLEEP : EDIT_CLOSED; } mode = M_EDIT; }
            else if (c == 'n') { bool sl = mode == M_SLEEPASK; edit_close(); return sl ? EDIT_CLOSED_SLEEP : EDIT_CLOSED; }
            else if (code == K_ESC) mode = M_EDIT;
            return EDIT_KEEP;
        default: break;
    }
    // ---- the text itself ----
    if (ctrl) {
        if (code == 16) { open_menu(); return EDIT_KEEP; }   // Ctrl M
        if (code == 29 && shift) { redo_cmd(); return EDIT_KEEP; }   // Ctrl Shift Z
        int id = chord_id(code);
        if (id) return run_cmd(id);
        switch (code) {
            case K_LEFT: move_to(word_left(cur), shift, false); return EDIT_KEEP;
            case K_RIGHT: move_to(word_right(cur), shift, false); return EDIT_KEEP;
            case K_UP: move_to(0, shift, false); return EDIT_KEEP;
            case K_DOWN: move_to(len, shift, false); return EDIT_KEEP;
            case K_BKSP: cmd_backspace(true); return EDIT_KEEP;
            case K_DEL: cmd_delete(true); return EDIT_KEEP;
            default: return EDIT_KEEP;
        }
    }
    int page = vh > 2 ? vh - 1 : 1;
    switch (code) {
        case K_LEFT:
            if (alt) { move_to(row_start_of(cur), shift, false); break; }
            { int a, b; if (!shift && sel_range(&a, &b)) move_to(a, false, false); else move_to(prev_pos(cur), shift, false); }
            break;
        case K_RIGHT:
            if (alt) { move_to(row_end_of(cur), shift, false); break; }
            { int a, b; if (!shift && sel_range(&a, &b)) move_to(b, false, false); else move_to(next_pos(cur), shift, false); }
            break;
        case K_UP:
        case K_DOWN:
        case K_PGUP:
        case K_PGDN: {
            int dir = (code == K_UP || code == K_PGUP) ? -1 : 1;
            int steps = (code == K_PGUP || code == K_PGDN || alt) ? page : 1;
            int p = cur, want = want_col;
            if (want < 0) { int l, r, cl; cursor_rc(cur, &l, &r, &cl); want = cl; }
            for (int i = 0; i < steps; i++) { int q = move_vert(p, dir, want); if (q == p) break; p = q; }
            if (steps > 1 && p == cur) p = dir < 0 ? 0 : len;
            move_to(p, shift, true);
            want_col = want;
            break;
        }
        case K_HOME: move_to(row_start_of(cur), shift, false); break;
        case K_END: move_to(row_end_of(cur), shift, false); break;
        case K_ENTER: cmd_newline(); break;
        case K_BKSP: cmd_backspace(false); break;
        case K_DEL: cmd_delete(false); break;
        case K_TAB: cmd_tab(shift); break;
        case K_ESC:
            if (anchor >= 0) { anchor = -1; break; }
            open_menu();
            break;
        default:
            if (c >= 32 && c < 127) {
                if (!(anchor >= 0 && anchor != cur)) begin_cmd(1); else begin_cmd(0);
                char ch = c;
                insert_text(&ch, 1);
            }
            break;
    }
    return EDIT_KEEP;
}

edit_res_t edit_sleep(void) {
    if (!active) return EDIT_CLOSED_SLEEP;
    if (!dirty) { edit_close(); return EDIT_CLOSED_SLEEP; }
    mode = M_SLEEPASK;
    return EDIT_KEEP;
}

// ---------- touch ----------
edit_res_t edit_touch(touch_event_t te, int cw, int ch) {
    static int x0, y0, top0, sub0;
    static bool moved;
    if (!active || cw <= 0 || ch <= 0) return EDIT_KEEP;
    prep();
    if (mode == M_MENU) {
        if (te.type == TOUCH_UP) {
            int r = popup_tap(&pop, te.x / cw, te.y / ch);
            if (r == POPUP_OPEN) return EDIT_KEEP;
            if (r == POPUP_CLOSED) { mode = M_EDIT; return EDIT_KEEP; }
            return run_cmd(r);
        }
        return EDIT_KEEP;
    }
    if (mode != M_EDIT) return EDIT_KEEP;
    if (te.type == TOUCH_DOWN) { x0 = te.x; y0 = te.y; top0 = vtop; sub0 = vsub; moved = false; return EDIT_KEEP; }
    if (te.type == TOUCH_MOVE) {
        int dy = (te.y - y0) / ch;
        if (abs(te.y - y0) > 10 || abs(te.x - x0) > 10) moved = true;
        if (moved) { vtop = top0; vsub = sub0; if (dy > 0) top_back(dy); else if (dy < 0) top_forward(-dy); }
        return EDIT_KEEP;
    }
    if (te.type == TOUCH_UP && !moved) {
        int row = te.y / ch, col = te.x / cw;
        if (row >= lay_rows - 1) { open_menu(); return EDIT_KEEP; }   // the line at the bottom is the button for the menu
        int vr = row - 1;
        if (vr < 0) return EDIT_KEEP;
        int l = vtop, ridx = vsub, s = 0, e = 0;
        for (int i = 0; i <= vr; i++) {
            if (l >= nl) return EDIT_KEEP;
            row_at(l, ridx, &s, &e);
            if (i == vr) break;
            if (e >= line_end(l)) { l++; ridx = 0; } else ridx++;
        }
        int c2 = col - gutter + hscroll;
        if (c2 < 0) c2 = 0;
        int p = offset_at(s, e, c2);
        if (e < line_end(l) && p >= e) p = prev_pos(e);
        move_to(p, false, false);
        follow = false;
    }
    return EDIT_KEEP;
}

// ---------- drawing ----------
static void cell(terminal_cell_t *scr, int cols, int rows, int r, int c, uint16_t cp, uint8_t attrs) {
    if (r < 0 || r >= rows || c < 0 || c >= cols - 1) return;
    scr[r * cols + c].cp = cp; scr[r * cols + c].attrs = attrs;
}
static void text_at(terminal_cell_t *scr, int cols, int rows, int r, int c, const char *s, uint8_t attrs) {
    for (; *s; s++, c++) cell(scr, cols, rows, r, c, (unsigned char)*s, attrs);
}
void edit_draw(terminal_cell_t *scr, int cols, int rows) {
    if (!active) return;
    lay_cols = cols; lay_rows = rows;
    prep();
    for (int i = 0; i < cols * rows; i++) scr[i] = (terminal_cell_t){' ', DISPLAY_DEFAULT_FG, DISPLAY_DEFAULT_BG, 0};
    if (follow) scroll_to_cursor();
    if (vtop >= nl) { vtop = nl - 1; vsub = 0; }
    int curl, curr, curc;
    cursor_rc(cur, &curl, &curr, &curc);
    int sa = -1, sb = -1;
    sel_range(&sa, &sb);
    int cx = -1, cy = -1;
    int l = vtop, ridx = vsub;
    for (int r = 0; r < vh && l < nl; r++) {
        int s, e;
        row_at(l, ridx, &s, &e);
        int le = line_end(l);
        int sr = 1 + r;
        if (numbers && ridx == 0) { char nb[16]; snprintf(nb, sizeof nb, "%*d", gutter - 1, l + 1); text_at(scr, cols, rows, sr, 0, nb, ATTR_DIM); }
        int col = 0;
        for (int q = s; q < e; ) {
            int n = clen_at(q);
            bool sel = sa >= 0 && q >= sa && q < sb;
            if (buf[q] == '\t') {
                int adv = TAB_W - col % TAB_W;
                for (int k = 0; k < adv; k++) { int x = gutter + col + k - hscroll; if (x >= gutter && x < gutter + textw) cell(scr, cols, rows, sr, x, ' ', sel ? ATTR_REVERSE : 0); }
                col += adv;
            } else {
                int x = gutter + col - hscroll;
                uint16_t cp = (unsigned char)buf[q] < 32 || buf[q] == 127 ? 0x00B7 : cp_at(q);
                if (x >= gutter && x < gutter + textw) cell(scr, cols, rows, sr, x, cp, sel ? ATTR_REVERSE : 0);
                col++;
            }
            q += n;
        }
        if (e >= le) {   // the end of the line: a selected line break shows as one reversed space
            if (sa >= 0 && le >= sa && le < sb && l + 1 < nl) { int x = gutter + col - hscroll; if (x >= gutter && x < gutter + textw) cell(scr, cols, rows, sr, x, ' ', ATTR_REVERSE); }
        }
        if (l == curl && ridx == curr) { cx = gutter + curc - hscroll; cy = sr; }
        if (e >= le) { l++; ridx = 0; } else ridx++;
    }
    // header
    for (int c = 0; c < cols; c++) scr[c].attrs = ATTR_REVERSE;
    const char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    char h[200], pos[40];
    snprintf(pos, sizeof pos, "Ln %d Col %d", curl + 1, col_width(ls[curl], cur < line_end(curl) ? cur : line_end(curl)) + 1);
    snprintf(h, sizeof h, "%.190s%s", base, dirty ? " *" : "");
    int pl = (int)strlen(pos);
    int room = cols - 2 - pl - 1;
    if (room < 6) { pos[0] = 0; pl = 0; room = cols - 2; }
    if ((int)strlen(h) > room) { h[room > 1 ? room - 1 : 0] = 0; }
    text_at(scr, cols, rows, 0, 1, h, ATTR_REVERSE | ATTR_BOLD);
    if (pl) text_at(scr, cols, rows, 0, cols - 2 - pl, pos, ATTR_REVERSE);
    for (int c = 0; c < cols; c++) scr[c].attrs |= ATTR_REVERSE;
    // the bottom row
    int br = rows - 1;
    for (int c = 0; c < cols; c++) scr[br * cols + c].attrs = ATTR_REVERSE;
    char b[200];
    b[0] = 0;
    bool show_cursor = true;
    switch (mode) {
        case M_PROMPT: {
            const char *lab = prompt_kind == P_FIND ? "Find" : prompt_kind == P_REPFIND ? "Replace" : prompt_kind == P_REPWITH ? "With" : prompt_kind == P_GOTO ? "Go to line" : "Save as";
            int room2 = cols - 2 - (int)strlen(lab) - 3;
            const char *t = prompt_text;
            if ((int)strlen(t) > room2 && room2 > 0) t += strlen(t) - room2;
            snprintf(b, sizeof b, prompt_kind == P_FIND && cols >= 40 ? "%s: %s_   Enter next" : "%s: %s_", lab, t);
            break;
        }
        case M_REPASK: snprintf(b, sizeof b, "Replace?  y yes  n skip  a all  Esc stop"); break;
        case M_CLOSEASK: snprintf(b, sizeof b, "Save changes?  y save  n discard  Esc back"); break;
        case M_SLEEPASK: snprintf(b, sizeof b, "Save before Off?  y save  n discard  Esc back"); break;
        case M_MENU: snprintf(b, sizeof b, "Enter picks  Esc closes"); break;
        default:
            if (note[0] && now_us() < note_until) snprintf(b, sizeof b, "%s", note);
            else snprintf(b, sizeof b, "Esc menu");
            break;
    }
    if ((int)strlen(b) > cols - 2) b[cols - 2] = 0;
    text_at(scr, cols, rows, br, 1, b, ATTR_REVERSE);
    if (mode == M_MENU) { popup_draw(scr, cols, rows, 1, &pop); show_cursor = false; }
    if (mode == M_PROMPT || mode == M_CLOSEASK || mode == M_SLEEPASK) show_cursor = false;
    if (show_cursor && cx >= 0 && cx < cols - 1) display_set_cursor(cx, cy, CURSOR_BLOCK);
    else display_set_cursor(0, 0, CURSOR_NONE);
    display_set_scrollbar(nl > vh ? vtop : 0, vh, nl > vh ? nl : 0);
}
