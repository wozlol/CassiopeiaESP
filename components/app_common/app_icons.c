#include <stdbool.h>
#include "app_icons.h"

static const uint16_t ICONS[][3] = {
    [IC_NONE]    = {' ', ' ', ' '},
    [IC_FOLDER]  = {' ', 0x25BA, ' '},         // a folder, the arrow says it opens
    [IC_FILE]    = {'[', 0x2261, ']'},         // a page of lines
    [IC_SEARCH]  = {' ', 'Q', ' '},            // a magnifying glass
    [IC_FILES]   = {' ', 0x2302, ' '},         // the house of the card
    [IC_CAMERA]  = {'\'', 'O', '`'},            // a camera: three light blocks, a big round lens in the middle and a tiny mark each side
    [IC_EXIT]    = {'[', 0x2192, ' '},         // out of the door
    [IC_TOPICS]  = {' ', 0xA7, ' '},
    [IC_PACK]    = {'[', 0x2592, ']'},         // a box of things
    [IC_GUY]     = {' ', 0x263B, ' '},         // the old school guy
    [IC_PICTURE] = {' ', 0x263C, ' '},
    [IC_SOUND]   = {' ', 0x266B, ' '},
};

// Cells that are drawn the other way round from text: light blocks with the shapes cut out of them.
static const uint8_t REVERSED[IC_SOUND + 1][3] = {[IC_CAMERA] = {1, 1, 1}};

// attrs is the look of the row. On the row that is selected, which is reversed, a reversed icon turns back the other way so it still stands out.
void app_icon_put(terminal_cell_t *scr, int cols, int rows, int r, int c, app_icon_t id, uint8_t attrs) {
    if (r < 0 || r >= rows) return;
    for (int i = 0; i < 3 && c + i < cols; i++) {
        bool rev = ((attrs & ATTR_REVERSE) != 0) != (REVERSED[id][i] != 0);
        scr[r * cols + c + i].cp = ICONS[id][i];
        scr[r * cols + c + i].attrs = (uint8_t)((attrs & ~ATTR_REVERSE) | (rev ? ATTR_REVERSE : 0));
    }
}
