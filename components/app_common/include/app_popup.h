#pragma once
#include <stdint.h>
#include "display.h"
// The standard menu for a screen that has more keys than fit in the line at the bottom. That line then shows only the main keys and "m menu".
// The menu opens over the screen as a box. Each choice starts with the key that does the same thing, so a choice is made by moving to it and pressing
// Enter, by touching it, or by pressing its key.
#define POPUP_MAX 16
#define POPUP_OPEN (-1)     // still open
#define POPUP_CLOSED (-2)   // cancelled
typedef struct { const char *key; const char *label; int id; } popup_item_t;   // key: what to press, shown first, like "d" or "GUI"
typedef struct {
    const char *title;
    popup_item_t items[POPUP_MAX];
    int n, sel, top, vis;
    int r0, c0, w, h;   // where it was drawn, for touch
} popup_t;
// Draws the box over a screen buffer. bottom_rows is how many rows at the bottom are kept free for the line of keys.
void popup_draw(terminal_cell_t *scr, int cols, int rows, int bottom_rows, popup_t *p);
// A key while it is open. hid is the USB key code, ch the letter it makes without Shift. Returns POPUP_OPEN, POPUP_CLOSED, or the id of the choice.
int popup_key(popup_t *p, uint16_t hid, char ch);
// A touch at a character cell. Returns the same.
int popup_tap(popup_t *p, int col, int row);
