#include <stdbool.h>
#include "app_icons.h"

static const uint16_t ICONS[][3] = {
    [IC_NONE]    = {' ', ' ', ' '},
    [IC_FOLDER]  = {' ', 0x25BA, ' '},         // a folder, the arrow says it opens
    [IC_FILE]    = {'[', 0x2261, ']'},         // a page of lines
    [IC_SEARCH]  = {' ', 'Q', ' '},            // a magnifying glass
    [IC_FILES]   = {' ', 0x2302, ' '},         // the house of the card
    [IC_CAMERA]  = {'`', 'O', '\''},            // a camera: three light blocks, a big round lens in the middle and a tiny mark each side
    [IC_EXIT]    = {'[', 0x2192, ' '},         // out of the door
    [IC_TOPICS]  = {' ', 0xA7, ' '},
    [IC_PACK]    = {'[', 0x2592, ']'},         // a box of things
    [IC_GUY]     = {' ', 0x263B, ' '},         // the old school guy
    [IC_PICTURE] = {' ', 0x263C, ' '},
    [IC_SOUND]   = {' ', 0x266B, ' '},
    [IC_SESSIONS] = {'>', '_', ' '},           // a prompt
    [IC_CLIP]    = {'(', 0x2261, ')'},         // a clip holding lines
    [IC_WIFI]    = {' ', 0x2248, ' '},         // waves
    [IC_COMPUTER] = {'[', 0x25AC, ']'},        // a screen with its stand
    [IC_THEME]   = {' ', 0x2666, ' '},         // a color gem
    [IC_FONT]    = {'A', 'a', ' '},
    [IC_BRIGHT]  = {0x2571, 0x263C, 0x2572},   // a sun with rays
    [IC_BG]      = {' ', 0x2591, ' '},         // a faint pattern
    [IC_CAPS]    = {'[', 0x2191, ']'},         // a key with the shift arrow
    [IC_THEMED]  = {0x2666, '*', ' '},         // a gem being edited
    [IC_TS]      = {' ', 0x2194, ' '},         // a tunnel
    [IC_WEB]     = {'w', 'w', 'w'},
    [IC_BATT]    = {'[', 0x2588, '+'},         // a battery
    [IC_SEC]     = {' ', 0x25D9, ' '},         // a lock
    [IC_STATUS]  = {'(', 'i', ')'},
    [IC_HEART]   = {' ', 0x2665, ' '},
};

// Cells that are drawn the other way round from text: light blocks with the shapes cut out of them.
static const uint8_t REVERSED[IC_COUNT][3] = {[IC_CAMERA] = {1, 1, 1}};

// attrs is the look of the row. On the row that is selected, which is reversed, a reversed icon turns back the other way so it still stands out.
void app_icon_put(terminal_cell_t *scr, int cols, int rows, int r, int c, app_icon_t id, uint8_t attrs) {
    if (r < 0 || r >= rows) return;
    for (int i = 0; i < 3 && c + i < cols; i++) {
        bool rev = ((attrs & ATTR_REVERSE) != 0) != (REVERSED[id][i] != 0);
        scr[r * cols + c + i].cp = ICONS[id][i];
        scr[r * cols + c + i].attrs = (uint8_t)((attrs & ~ATTR_REVERSE) | (rev ? ATTR_REVERSE : 0));
    }
}
