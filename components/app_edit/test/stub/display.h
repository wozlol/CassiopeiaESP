#pragma once
#include <stdint.h>
#include <stdbool.h>
typedef struct { uint16_t cp, fg_color, bg_color; uint8_t attrs; } terminal_cell_t;
#define ATTR_BOLD 1
#define ATTR_REVERSE 4
#define ATTR_DIM 16
#define DISPLAY_DEFAULT_FG 0xFFFE
#define DISPLAY_DEFAULT_BG 0xFFFF
typedef enum { CURSOR_NONE = 0, CURSOR_UNDERSCORE, CURSOR_BLOCK } cursor_mode_t;
void display_set_cursor(int x, int y, cursor_mode_t m);
void display_set_scrollbar(int pos, int visible, int total);
