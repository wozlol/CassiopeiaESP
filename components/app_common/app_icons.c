#include "app_icons.h"

static const uint16_t ICONS[][3] = {
    [IC_NONE]    = {' ', ' ', ' '},
    [IC_FOLDER]  = {' ', 0x25BA, ' '},         // a folder, the arrow says it opens
    [IC_FILE]    = {'[', 0x2261, ']'},         // a page of lines
    [IC_SEARCH]  = {' ', 'Q', ' '},            // a magnifying glass
    [IC_FILES]   = {' ', 0x2302, ' '},         // the house of the card
    [IC_CAMERA]  = {0x2584, 0x25D9, 0x2584},   // a camera with its lens
    [IC_EXIT]    = {'[', 0x2192, ' '},         // out of the door
    [IC_TOPICS]  = {' ', 0xA7, ' '},
    [IC_PACK]    = {'[', 0x2592, ']'},         // a box of things
    [IC_GUY]     = {' ', 0x263B, ' '},         // the old school guy
    [IC_PICTURE] = {' ', 0x263C, ' '},
    [IC_SOUND]   = {' ', 0x266B, ' '},
};

void app_icon_put(terminal_cell_t *scr, int cols, int rows, int r, int c, app_icon_t id, uint8_t attrs) {
    if (r < 0 || r >= rows) return;
    for (int i = 0; i < 3 && c + i < cols; i++) {
        scr[r * cols + c + i].cp = ICONS[id][i];
        scr[r * cols + c + i].attrs = attrs;
    }
}
