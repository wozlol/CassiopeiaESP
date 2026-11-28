#include <string.h>
#include "app_popup.h"

static void put_cp(terminal_cell_t *scr, int cols, int rows, int r, int c, uint16_t cp, uint8_t attrs) {
    if (r < 0 || r >= rows || c < 0 || c >= cols) return;
    scr[r * cols + c] = (terminal_cell_t){cp, DISPLAY_DEFAULT_FG, DISPLAY_DEFAULT_BG, attrs};
}
static void put_str(terminal_cell_t *scr, int cols, int rows, int r, int c, const char *s, int maxn, uint8_t attrs) {
    for (int i = 0; s[i] && i < maxn; i++) put_cp(scr, cols, rows, r, c + i, (unsigned char)s[i], attrs);
}

void popup_draw(terminal_cell_t *scr, int cols, int rows, int bottom_rows, popup_t *p) {
    int kw = 0, lw = 0;
    for (int i = 0; i < p->n; i++) {
        int k = (int)strlen(p->items[i].key), l = (int)strlen(p->items[i].label);
        if (k > kw) kw = k;
        if (l > lw) lw = l;
    }
    int inner = 1 + kw + (kw ? 2 : 0) + lw + 1;
    int tw = (int)strlen(p->title) + 4;
    int w = (inner > tw ? inner : tw) + 2;
    if (w > cols - 1) w = cols - 1;
    int avail = rows - 1 - bottom_rows - 2;   // under the title row, above the keys, less the two edges of the box
    int vis = p->n < avail ? p->n : avail;
    if (vis < 1) vis = 1;
    p->vis = vis;
    if (p->sel < 0) p->sel = 0;
    if (p->sel >= p->n) p->sel = p->n ? p->n - 1 : 0;
    if (p->sel < p->top) p->top = p->sel;
    if (p->sel >= p->top + vis) p->top = p->sel - vis + 1;
    if (p->top > p->n - vis) p->top = p->n - vis;
    if (p->top < 0) p->top = 0;
    int h = vis + 2;
    int r0 = 1 + (rows - 1 - bottom_rows - h) / 2;
    if (r0 < 1) r0 = 1;
    int c0 = (cols - w) / 2;
    if (c0 < 0) c0 = 0;
    p->r0 = r0; p->c0 = c0; p->w = w; p->h = h;
    for (int r = 0; r < h; r++) for (int c = 0; c < w; c++) {
        uint16_t cp = ' ';
        if (r == 0) cp = c == 0 ? 0x250C : c == w - 1 ? 0x2510 : 0x2500;
        else if (r == h - 1) cp = c == 0 ? 0x2514 : c == w - 1 ? 0x2518 : 0x2500;
        else if (c == 0 || c == w - 1) cp = 0x2502;
        put_cp(scr, cols, rows, r0 + r, c0 + c, cp, 0);
    }
    put_cp(scr, cols, rows, r0, c0 + 2, ' ', 0);
    put_str(scr, cols, rows, r0, c0 + 3, p->title, w - 6, ATTR_BOLD);
    put_cp(scr, cols, rows, r0, c0 + 3 + (int)strlen(p->title), ' ', 0);
    if (p->top > 0) put_cp(scr, cols, rows, r0, c0 + w - 3, 0x2191, 0);
    if (p->top + vis < p->n) put_cp(scr, cols, rows, r0 + h - 1, c0 + w - 3, 0x2193, 0);
    for (int i = 0; i < vis; i++) {
        const popup_item_t *it = &p->items[p->top + i];
        uint8_t sel = p->top + i == p->sel ? ATTR_REVERSE : 0;
        int r = r0 + 1 + i;
        for (int c = 1; c < w - 1; c++) put_cp(scr, cols, rows, r, c0 + c, ' ', sel);
        put_str(scr, cols, rows, r, c0 + 2, it->key, w - 4, sel | ATTR_BOLD);
        put_str(scr, cols, rows, r, c0 + 2 + kw + 2, it->label, w - 4 - kw - 2, sel);
    }
}

int popup_key(popup_t *p, uint16_t hid, char ch) {
    switch (hid) {
        case 82: p->sel = p->sel > 0 ? p->sel - 1 : p->n - 1; return POPUP_OPEN;       // Up, and round to the end
        case 81: p->sel = p->sel + 1 < p->n ? p->sel + 1 : 0; return POPUP_OPEN;       // Down
        case 75: p->sel = p->sel > p->vis ? p->sel - p->vis : 0; return POPUP_OPEN;    // Page Up
        case 78: p->sel = p->sel + p->vis < p->n ? p->sel + p->vis : p->n - 1; return POPUP_OPEN;
        case 40: return p->n ? p->items[p->sel].id : POPUP_CLOSED;                      // Enter
        case 41: case 42: return POPUP_CLOSED;                                          // Esc, Backspace
        default: break;
    }
    if (ch == 'm') return POPUP_CLOSED;   // the key that opened it closes it
    if (ch) for (int i = 0; i < p->n; i++) if (p->items[i].key[0] == ch && p->items[i].key[1] == 0) return p->items[i].id;
    return POPUP_OPEN;
}

int popup_tap(popup_t *p, int col, int row) {
    if (col < p->c0 || col >= p->c0 + p->w || row < p->r0 || row >= p->r0 + p->h) return POPUP_CLOSED;   // outside the box
    int i = row - p->r0 - 1;
    if (i < 0 || i >= p->vis) return POPUP_OPEN;   // the edge
    p->sel = p->top + i;
    return p->items[p->sel].id;
}
