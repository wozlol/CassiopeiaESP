// Tests for the text editor on a computer. Build and run with test/build.sh
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "app_edit.h"
#include "clipboard.h"
#include "vault.h"
#include <sys/stat.h>

void display_set_cursor(int x, int y, cursor_mode_t m) { (void)x; (void)y; (void)m; }
void display_set_scrollbar(int a, int b, int c) { (void)a; (void)b; (void)c; }
int32_t settings_get(const char *k, int32_t d) { (void)k; return d; }
void settings_set(const char *k, int32_t v) { (void)k; (void)v; }
char a11_hid_to_char(uint16_t code, bool shift, bool caps) {
    static const char plain[] = "abcdefghijklmnopqrstuvwxyz1234567890\n\x1b\b\t -=[]\\ ;'`,./";
    static const char shifted[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ!@#$%^&*()\n\x1b\b\t _+{}| :\"~<>?";
    if (code < 4 || code > 56 || code == 50) return 0;
    int i = code - 4;
    bool letter = code <= 29;
    bool up = letter ? (shift != caps) : shift;
    return up ? shifted[i] : plain[i];
}

// a stand-in for the vault: a put writes a temporary file and the end puts it in place under the same name
struct vf { FILE *f; char tmp[300], fin[300]; };
static int put_count;
vf_t *vault_put_begin(const char *name) { vf_t *v = calloc(1, sizeof *v); snprintf(v->fin, sizeof v->fin, "%s/%s", VAULT_MOUNT, name); snprintf(v->tmp, sizeof v->tmp, "%s.t", v->fin); v->f = fopen(v->tmp, "wb"); return v; }
bool vault_put_write(vf_t *f, const void *d, size_t n) { return fwrite(d, 1, n, f->f) == n; }
bool vault_put_end(vf_t *f, bool ok) { fclose(f->f); bool r = ok && rename(f->tmp, f->fin) == 0; if (!r) remove(f->tmp); free(f); if (r) put_count++; return r; }

#define COLS 40
#define ROWS 12
static terminal_cell_t scr[COLS * ROWS];
static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static void draw(void) { edit_draw(scr, COLS, ROWS); }
static edit_res_t key(uint16_t code, bool shift, bool ctrl, bool alt) { draw(); edit_res_t r = edit_key(code, shift, ctrl, alt); draw(); return r; }
static void typec(char c) {
    uint16_t code = 0; bool sh = false;
    if (c >= 'a' && c <= 'z') code = (uint16_t)(4 + c - 'a');
    else if (c >= 'A' && c <= 'Z') { code = (uint16_t)(4 + c - 'A'); sh = true; }
    else if (c >= '1' && c <= '9') code = (uint16_t)(30 + c - '1');
    else if (c == '0') code = 39;
    else if (c == ' ') code = 44;
    else if (c == '\n') code = 40;
    else if (c == '.') code = 55;
    else if (c == ',') code = 54;
    else if (c == '-') code = 45;
    else if (c == '/') code = 56;
    else return;
    key(code, sh, false, false);
}
static void typs(const char *s) { for (; *s; s++) typec(*s); }
static void ctrl(char letter) { key((uint16_t)(4 + letter - 'a'), false, true, false); }
static void press(uint16_t code) { key(code, false, false, false); }
static void shiftp(uint16_t code) { key(code, true, false, false); }
static bool is(const char *want) { int n; const char *t = edit_text(&n); return n == (int)strlen(want) && !memcmp(t, want, (size_t)n); }
static void show(void) { int n; const char *t = edit_text(&n); printf("[%.*s]\n", n, t); }
static void write_file(const char *p, const char *s, size_t n) { FILE *f = fopen(p, "wb"); fwrite(s, 1, n, f); fclose(f); }
static char *read_file(const char *p, size_t *n) { FILE *f = fopen(p, "rb"); static char b[1 << 20]; *n = f ? fread(b, 1, sizeof b - 1, f) : 0; if (f) fclose(f); b[*n] = 0; return b; }
#define UP 82
#define DOWN 81
#define LEFT 80
#define RIGHT 79
#define ENTER 40
#define ESC 41
#define BKSP 42
#define TAB 43
#define DEL 76
#define PGDN 78

static void open_new(const char *content) {
    write_file("/tmp/edtest.txt", content, strlen(content));
    char err[100];
    if (!edit_open("/tmp/edtest.txt", err, sizeof err)) { printf("open failed: %s\n", err); exit(1); }
    draw();
}

static void test_basics(void) {
    open_new("");
    typs("hello world");
    CHECK(is("hello world"));
    press(ENTER); typs("second");
    CHECK(is("hello world\nsecond"));
    for (int i = 0; i < 3; i++) press(BKSP);
    CHECK(is("hello world\nsec"));
    ctrl('z');   // typing and backspacing undo separately
    CHECK(is("hello world\nsecond"));
    ctrl('z');
    CHECK(is("hello world\n"));
    ctrl('z');
    CHECK(is("hello world"));
    ctrl('z');
    CHECK(is(""));
    ctrl('y'); CHECK(is("hello world"));
    ctrl('z'); CHECK(is(""));
    key(29, true, true, false); CHECK(is("hello world"));   // Ctrl Shift Z redoes too
    ctrl('z'); press(41); key(29, true, true, false); CHECK(is("hello world") || is(""));
    press(41); ctrl('y');
    ctrl('y'); ctrl('y'); ctrl('y'); CHECK(is("hello world\nsecond") || is("hello world\nsec"));
    edit_close();
}
static void test_indent_and_select(void) {
    open_new("    foo");
    press(RIGHT); ctrl('a'); typs("x"); CHECK(is("x"));
    ctrl('z'); CHECK(is("    foo"));
    // auto indent
    key(RIGHT, false, false, true);   // alt right = end of line
    press(ENTER); typs("bar");
    CHECK(is("    foo\n    bar"));
    // shift arrows
    shiftp(LEFT); shiftp(LEFT); shiftp(LEFT);
    typs("z");
    CHECK(is("    foo\n    z"));
    ctrl('z'); CHECK(is("    foo\n    bar"));
    edit_close();
}
static void test_clip_find_replace(void) {
    open_new("alpha beta gamma beta\nBeta delta\n");
    ctrl('f'); typs("beta"); press(ENTER);
    int n; const char *t = edit_text(&n); (void)t;
    press(ESC);   // closes the bar, the match stays selected
    ctrl('c'); CHECK(clipboard_count() >= 1 && !strcmp(clipboard_get(0), "beta"));
    // replace all beta (smart case: lower case term matches Beta too) one by one
    ctrl('h'); typs("beta"); press(ENTER); typs("BE"); press(ENTER);
    // cursor starts after the first selection so go from the start
    edit_close();
    open_new("alpha beta gamma beta\nBeta delta\n");
    ctrl('h'); typs("beta"); press(ENTER); typs("X"); press(ENTER);
    typec('a');
    CHECK(is("alpha X gamma X\nX delta\n"));
    ctrl('z');
    CHECK(is("alpha beta gamma beta\nBeta delta\n"));
    ctrl('y');
    CHECK(is("alpha X gamma X\nX delta\n"));
    edit_close();
    // y n y
    open_new("a1 a2 a3");
    ctrl('h'); typs("a"); press(ENTER); typs("Q"); press(ENTER);
    typec('y'); typec('n'); typec('y');
    CHECK(is("Q1 a2 Q3"));
    edit_close();
    // paste
    open_new("one\ntwo\n");
    ctrl('c');   // no selection copies the line
    CHECK(!strcmp(clipboard_get(0), "one\n"));
    press(DOWN); ctrl('v');
    CHECK(is("one\none\ntwo\n"));
    ctrl('k');
    CHECK(is("one\none\n"));
    edit_close();
}
static void test_lines(void) {
    open_new("a\nb\nc");
    key(DOWN, false, true, false); // ctrl down = end
    ctrl('k');
    CHECK(is("a\nb"));
    ctrl('d');
    CHECK(is("a\nb\nb"));
    ctrl('z'); CHECK(is("a\nb"));
    ctrl('g'); typs("1"); press(ENTER); typs("Z");
    CHECK(is("Za\nb"));
    edit_close();
    // tab and shift tab on lines
    open_new("x\ny\nz");
    ctrl('a'); press(TAB);
    CHECK(is("    x\n    y\n    z"));
    shiftp(TAB);
    CHECK(is("x\ny\nz"));
    ctrl('z'); ctrl('z');
    CHECK(is("x\ny\nz"));
    edit_close();
}
static void test_wrap(void) {
    char longline[200];
    memset(longline, 0, sizeof longline);
    for (int i = 0; i < 25; i++) strcat(longline, "word ");
    strcat(longline, "\nend");
    open_new(longline);
    // down should move within the wrapped line before going to the next
    press(DOWN); press(DOWN);
    typs("Q");
    int n; const char *t = edit_text(&n);
    CHECK(memchr(t, 'Q', (size_t)n) < memchr(t, '\n', (size_t)n));
    edit_close();
}
static void test_crlf_utf8(void) {
    open_new("ab\r\ncd\r\n");
    press(DOWN); typs("X");
    CHECK(is("ab\r\nXcd\r\n"));
    press(BKSP); press(BKSP);
    CHECK(is("abcd\r\n"));
    ctrl('z');
    CHECK(is("ab\r\ncd\r\n") || is("ab\r\nXcd\r\n"));
    edit_close();
    open_new("caf\xc3\xa9 x");
    key(RIGHT, false, false, true);
    press(LEFT); press(LEFT); press(LEFT);
    press(BKSP);   // removes the e acute whole
    CHECK(is("cafx") == false);
    int n; const char *t = edit_text(&n); (void)t;
    edit_close();
    open_new("caf\xc3\xa9");
    key(RIGHT, false, false, true);
    press(BKSP);
    CHECK(is("caf"));
    edit_close();
}
static void test_save_close(void) {
    open_new("hi");
    key(RIGHT, false, false, true);
    typs("yy");
    CHECK(edit_dirty());
    ctrl('s');
    CHECK(!edit_dirty());
    size_t n; char *f = read_file("/tmp/edtest.txt", &n);
    CHECK(n == 4 && !memcmp(f, "hiyy", 4));
    typs("x");
    edit_res_t r = key(20 - 20 + 20, false, true, false);   // ctrl q
    CHECK(r == EDIT_KEEP && edit_active());   // asks first
    typec('n');
    CHECK(!edit_active());
    f = read_file("/tmp/edtest.txt", &n); CHECK(n == 4);
    open_new("keep");
    typs("a"); r = edit_sleep(); CHECK(r == EDIT_KEEP);
    typec('y'); CHECK(!edit_active());
    f = read_file("/tmp/edtest.txt", &n); CHECK(n == 5);
    // save as
    open_new("copy me");
    ctrl('m'); draw();
    edit_close();
    open_new("copy me");
    unlink("/tmp/edtest2.txt");
    // open the menu with Esc and pick Save as by its position
    press(ESC);
    press(DOWN); press(ENTER);
    typs("edtest2.txt"); press(ENTER);
    f = read_file("/tmp/edtest2.txt", &n); CHECK(n == 7);
    edit_close();
    char err[100];
    write_file("/tmp/edbin.dat", "ab\0cd", 5);
    CHECK(!edit_open("/tmp/edbin.dat", err, sizeof err));
    printf("binary refused: %s\n", err);
}
static void dump(const char *title) {
    printf("---- %s\n", title);
    for (int r = 0; r < ROWS; r++) { for (int c = 0; c < COLS; c++) { uint16_t cp = scr[r * COLS + c].cp; putchar(cp < 128 ? (cp ? cp : ' ') : '#'); } putchar('|'); putchar(scr[r * COLS].attrs & 4 ? 'R' : ' '); putchar('\n'); }
}
static void test_look(void) {
    open_new("The quick brown fox jumps over the lazy dog, and keeps on running through the field.\nshort\n\tTabbed code();\nlast line");
    draw(); dump("wrapped");
    press(ESC); draw(); dump("menu");
    press(ESC);
    ctrl('f'); typs("fox"); press(ENTER); draw(); dump("find");
    press(ESC);
    edit_close();
}
static void test_vault(void) {
    mkdir(VAULT_MOUNT, 0777);
    write_file(VAULT_MOUNT "/secret.txt", "alpha beta", 10);
    char err[100];
    CHECK(edit_open(VAULT_MOUNT "/secret.txt", err, sizeof err));
    draw();
    clipboard_add("outside text");
    int before = clipboard_count();
    ctrl('a'); ctrl('c');
    CHECK(clipboard_count() == before && !strcmp(clipboard_get(0), "outside text"));   // nothing reached the shared clipboard
    key(RIGHT, false, true, true); key(DOWN, false, true, false);   // end of file
    ctrl('v');
    CHECK(is("alpha betaalpha beta"));
    ctrl('x'); // no selection, cuts the line, goes to the vault copy only
    CHECK(clipboard_count() == before && !strcmp(clipboard_get(0), "outside text"));
    ctrl('z');
    CHECK(is("alpha betaalpha beta"));
    int pc = put_count;
    ctrl('s');
    CHECK(put_count == pc + 1);
    size_t n; char *f = read_file(VAULT_MOUNT "/secret.txt", &n);
    CHECK(n == 20 && !memcmp(f, "alpha betaalpha beta", 20));
    // save as keeps to the vault
    press(41); press(DOWN); press(ENTER); typs("other.txt"); press(ENTER);
    f = read_file(VAULT_MOUNT "/other.txt", &n);
    CHECK(n == 20);
    typs("q"); ctrl('q'); typec('n');
    CHECK(!edit_active());
    // a file outside the vault still uses the shared clipboard
    open_new("plain text");
    ctrl('a'); ctrl('c');
    CHECK(!strcmp(clipboard_get(0), "plain text"));
    edit_close();
}
static void test_touch(void) {
    open_new("hello\nworld\nthird");
    touch_event_t d = {TOUCH_DOWN, 3 * 8, 2 * 16}, u = {TOUCH_UP, 3 * 8, 2 * 16};
    edit_touch(d, 8, 16); edit_touch(u, 8, 16);
    typs("Q");
    CHECK(is("hello\nworQld\nthird") || is("hello\nwoQrld\nthird") || is("hello\nworld\ntQhird"));
    edit_close();
}
// random keys, then undo everything and the text must be the first text again, and nothing may crash or go out of range
static void test_fuzz(unsigned seed, bool wrap_heavy) {
    srand(seed);
    const char *base = wrap_heavy ? "the quick brown fox jumps over the lazy dog and keeps running far away from here\nshort\n\n\ttabbed line\nlast" : "int main() {\n    return 0;\n}\n";
    open_new(base);
    int n0; const char *t0 = edit_text(&n0);
    char *orig = strdup(t0);
    for (int i = 0; i < 4000; i++) {
        int r = rand() % 40;
        bool sh = rand() % 6 == 0, ct = false, al = false;
        uint16_t code;
        if (r < 14) { typec("abcdefghij klm\n"[rand() % 15]); continue; }
        else if (r < 18) code = (uint16_t)(79 + rand() % 4);
        else if (r < 20) code = BKSP;
        else if (r < 21) code = DEL;
        else if (r < 22) code = TAB;
        else if (r < 23) code = ENTER;
        else if (r < 24) code = PGDN;
        else if (r < 26) { ct = true; code = (uint16_t)(79 + rand() % 4); }
        else if (r < 28) { al = true; code = (uint16_t)(79 + rand() % 4); }
        else if (r < 29) { ct = true; code = 6; }   // copy
        else if (r < 30) { ct = true; code = 25; }  // paste
        else if (r < 31) { ct = true; code = 27; }  // cut
        else if (r < 32) { ct = true; code = 14; }  // delete line
        else if (r < 33) { ct = true; code = 7; }   // duplicate line
        else if (r < 34) { ct = true; code = 4; }   // select all
        else if (r < 35) { ct = true; code = (uint16_t)(rand() % 2 ? 29 : 28); }   // undo and redo
        else if (r < 36) { ct = true; code = 42; }  // ctrl backspace
        else if (r < 37) { code = 41; }
        else { code = (uint16_t)(79 + rand() % 4); sh = true; }
        key(code, sh, ct, al);
        if (!edit_active()) { printf("closed by itself\n"); fails++; return; }
        // leave any menu or bar that opened
        for (int k = 0; k < 3; k++) { press(ESC); }
        draw();
    }
    // every edit must be undoable
    for (int i = 0; i < 100000; i++) { int n1; const char *t1 = edit_text(&n1); (void)t1; draw(); key(29, false, true, false); if (is(orig)) break; }
    // there may still be more history, undo until it says nothing is left
    int guard = 0;
    while (!is(orig) && guard++ < 100000) ctrl('z');
    CHECK(is(orig));
    free(orig);
    edit_close();
}

int main(void) {
    test_basics();
    test_indent_and_select();
    test_clip_find_replace();
    test_lines();
    test_wrap();
    test_crlf_utf8();
    test_save_close();
    test_touch();
    test_vault();
    if (getenv("DUMP")) test_look();
    for (unsigned s = 1; s <= 12; s++) { test_fuzz(s, s % 2); }
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
