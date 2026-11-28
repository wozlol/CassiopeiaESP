#pragma once
#include <stdint.h>
#include "display.h"
// Small pictures made of characters, three cells wide. Every one of them is in all six sizes of the font, so they look right at any text size.
typedef enum { IC_NONE, IC_FOLDER, IC_FILE, IC_SEARCH, IC_FILES, IC_CAMERA, IC_EXIT, IC_TOPICS, IC_PACK, IC_GUY, IC_PICTURE, IC_SOUND } app_icon_t;
// Writes the icon into three cells of a screen buffer, starting at row r and column c.
void app_icon_put(terminal_cell_t *scr, int cols, int rows, int r, int c, app_icon_t id, uint8_t attrs);
#define ICON_COLS 5   // the icon with a space each side, the text of a row starts here
