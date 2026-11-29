#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "display.h"
#include "touch.h"
// A plain text editor for the file manager. It has no screen or loop of its own: the file manager hands it keys and touches and asks it to draw into its
// text buffer. The file is loaded when it is opened and every byte is freed when it is closed, so nothing stays in memory between edits.
// Keys work like Notepad and nano, not like vim: type to insert, Shift with the arrows selects, Ctrl S saves, Esc opens the menu.
typedef enum { EDIT_KEEP = 0, EDIT_CLOSED, EDIT_CLOSED_SLEEP } edit_res_t;   // still open, closed, closed and the person asked for Off

#define EDIT_MAX_FILE (512 * 1024)   // a bigger file is refused
// Loads an existing file. False with a plain reason in err when it is too big, looks like a binary file or cannot be read.
bool edit_open(const char *path, char *err, size_t errcap);
bool edit_active(void);
bool edit_dirty(void);             // there are changes that are not saved
void edit_close(void);             // frees everything, without saving
void edit_draw(terminal_cell_t *scr, int cols, int rows);
// A key press with the state of the modifiers. hid is the USB key code.
edit_res_t edit_key(uint16_t code, bool shift, bool ctrl, bool alt);
// Off was pressed or the idle timer asked for it. Closes at once and returns EDIT_CLOSED_SLEEP when nothing is unsaved, otherwise asks first.
edit_res_t edit_sleep(void);
edit_res_t edit_touch(touch_event_t te, int cell_w, int cell_h);
void edit_note(const char *msg);   // a short message on the bottom row for a moment
// For tests on a computer: the text now in the buffer.
const char *edit_text(int *len);
