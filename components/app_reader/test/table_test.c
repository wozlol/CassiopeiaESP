// Draws Markdown tables the way the reader does and prints them, and checks that no line is wider than the screen.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define MALLOC_CAP_SPIRAM 1
#define MALLOC_CAP_8BIT 2
#define heap_caps_malloc(n, c) malloc(n)
#define heap_caps_calloc(a, b, c) calloc(a, b)
#define ATTR_BOLD 1
static uint16_t *dcp; static uint8_t *dat;
static int32_t dn, dcap;
static int cols;
#define TC (cols - 1)
static void doc_push(uint32_t cp, uint8_t at) { if (dn >= dcap) return; dcp[dn] = (uint16_t)cp; dat[dn] = at; dn++; }
#include "extracted.inc"

static int fails;
static void put_utf8(uint16_t c) { if (c < 0x80) putchar(c); else if (c < 0x800) { putchar(0xC0 | c >> 6); putchar(0x80 | (c & 0x3F)); } else { putchar(0xE0 | c >> 12); putchar(0x80 | ((c >> 6) & 0x3F)); putchar(0x80 | (c & 0x3F)); } }
// the loop of markup_to_doc reduced to what matters here: a table or a plain line
static void render(const char *md, int width, int show) {
    cols = width + 1;
    dn = 0; dcap = 400000;
    const unsigned char *p = (const unsigned char *)md, *end = p + strlen(md);
    while (p < end) {
        const unsigned char *np = p;
        if (table_block(&np, end)) { p = np; continue; }
        const unsigned char *le = p; while (le < end && *le != '\n') le++;
        for (const unsigned char *q = p; q < le; q++) doc_push(*q, 0);
        doc_push('\n', 0);
        p = le + 1;
    }
    int line = 0, maxw = 0;
    bool in_box = false;
    for (int i = 0; i <= dn; i++) {
        if (line == 0 && i < dn && dcp[i] >= 0x2500 && dcp[i] < 0x2580) in_box = true;
        if (i == dn || dcp[i] == '\n') { if (in_box && line > maxw) maxw = line; line = 0; in_box = false; } else line++;   // only the lines of a drawn table must fit, plain text wraps later
    }
    if (maxw > width) { printf("FAIL: a line is %d wide on a screen of %d\n", maxw, width); fails++; }
    if (show) {
        printf("---- width %d\n", width);
        for (int i = 0; i < dn; i++) { if (dcp[i] == '\n') putchar('\n'); else put_utf8(dcp[i]); }
    }
}
int main(int argc, char **argv) {
    dcp = malloc(2 * 400000); dat = malloc(400000);
    if (argc >= 3) {   // tabletest FILE WIDTH draws a real file
        FILE *f = fopen(argv[1], "rb"); static char buf[200000]; size_t n = f ? fread(buf, 1, sizeof buf - 1, f) : 0; buf[n] = 0;
        render(buf, atoi(argv[2]), 1);
        return fails != 0;
    }
    const char *t1 =
        "Intro text\n\n"
        "| Key | Does | Notes |\n|---|:---:|--:|\n"
        "| Esc | Opens the menu. With a selection it only clears the selection | 1 |\n"
        "| Ctrl S | Save | 22 |\n"
        "| `Ctrl Z` | **Undo**, redo with [Ctrl Y](http://x) | 333 |\n\nAfter the table\n";
    int show = argc > 1;
    int widths[] = {80, 60, 40, 30, 20, 12};
    for (unsigned i = 0; i < sizeof widths / sizeof widths[0]; i++) render(t1, widths[i], show);
    // pipes and edge cases
    render("| a | b |\n|---|---|\n| x \\| y | <br>two<br>lines |\n| only one |\n| 1 | 2 | 3 extra |\n", 30, show);
    render("| a |\n|---|\n| single column table that is rather long indeed and must wrap |\n", 24, show);
    render("no table | here\nstill none\n", 40, show);
    render("| header only |\n|---|\n", 40, show);
    render("| caf\xc3\xa9 | \xe2\x80\x9cquote\xe2\x80\x9d |\n|---|---|\n| \xc3\xa9\xc3\xa8 | z |\n", 30, show);
    render("| supercalifragilisticexpialidocious | b | c | d | e | f | g | h |\n|--|--|--|--|--|--|--|--|\n| 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |\n", 30, show);
    render("| a | b |\n|---|---|\n| 1 | 2 |\n\n| c | d |\n|---|---|\n| 3 | 4 |\n", 20, show);
    // tiny screen: falls back to plain text
    render("| a | b | c | d | e | f |\n|---|---|---|---|---|---|\n| 1 | 2 | 3 | 4 | 5 | 6 |\n", 12, show);
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
