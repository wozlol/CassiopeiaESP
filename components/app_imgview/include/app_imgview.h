#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include "touch.h"
// The shared picture viewer, for the reader, the media viewer and the file manager.
// It opens JPEG and PNG pictures. It starts showing the whole picture. Each Enter zooms in one step: first to fill the screen width or height,
// then twice as much each time until one picture pixel is four screen pixels, and the next Enter starts over with the whole picture.
typedef enum { IV_NONE = 0, IV_NEXT, IV_PREV, IV_CLOSE, IV_HEART, IV_DELETE } iv_action_t;   // IV_HEART: Space was pressed. IV_DELETE: Ctrl and Backspace
bool imgview_open(uint8_t *data, uint32_t len);   // takes the heap buffer, it is freed on close or when this fails
bool imgview_file(const char *path);              // reads a picture file of up to 6 MB and opens it
void imgview_close(void);                         // frees the picture and brings the text screen back
bool imgview_active(void);
const char *imgview_error(void);                  // why the last open failed, in a plain sentence for the person
// What the caller must do after a key or touch. Enter, plus, minus, arrows when zoomed in and taps are handled inside.
// IV_NEXT and IV_PREV come when the whole picture is showing and an arrow is pressed. IV_CLOSE on any other key and on a long press.
iv_action_t imgview_key(uint16_t code);
iv_action_t imgview_touch(touch_event_t te);
// A small picture for a thumbnail view: tw by th pixels, the middle of the picture cropped to fill it, panel ordered RGB565 from the heap.
// Returns NULL when the file cannot be read as a picture. Do not call while a picture is open.
uint16_t *imgview_thumb(const char *path, int tw, int th);
// A white heart in the top right corner of the picture on screen, for a favorite. The caller keeps track of which pictures are favorites.
void imgview_set_heart(bool on);
// Draws the same heart into a 16 bit buffer (panel ordered RGB565), x and y are its top left, scale 2 is small, 3 is the viewer size.
void imgview_draw_heart(uint16_t *buf, int stride, int height, int x, int y, int scale);
// Pictures kept ready. Call after showing one with the paths of the ones likely to come next, nearest first, and they are prepared in the
// background so that flipping to them needs almost no waiting. imgview_cache_free() lets it all go, call it when leaving.
void imgview_preload(const char *const *paths, int n);
void imgview_cache_free(void);
// Opens another picture and keeps the zoom and the place that were on screen, as near as the new one allows.
bool imgview_switch(const char *path);
// Keys for a picture viewer where the arrows flip through pictures: Ctrl with an arrow moves the view, Alt with Up or Down zooms, a plain arrow
// returns IV_NEXT or IV_PREV even when zoomed in. imgview_touch2 with ctrl zooms out one step on a tap.
iv_action_t imgview_key2(uint16_t code, bool ctrl, bool alt);
iv_action_t imgview_touch2(touch_event_t te, bool ctrl);
// Lets go of what is kept for one file, call it before deleting or changing the file.
void imgview_forget(const char *path);
// Puts the zoom and place aside before the picture is closed, so the next imgview_switch carries them over.
void imgview_stash(void);
// An animated GIF plays itself, call this often while the picture is open. It shows the next frame when it is time and returns true when the
// screen changed. Space pauses, Ctrl with Up or Down changes the speed, Ctrl with Left or Right steps a frame, all through imgview_key2.
bool imgview_tick(void);
void imgview_note(const char *text);   // a small note over the picture, digits and a few symbols only
void imgview_redraw(void);   // draws the picture again, which also clears a note
bool imgview_animating(void);   // an animated GIF is playing
void imgview_set_quiet(bool q);   // true: no Loading note and no other note is drawn on the picture, for changes made by the slide show
void imgview_scan_dir(const char *dir, const char *current);   // the folder being looked at, so quick copies can be made for its other pictures while nothing else is going on
void imgview_scan_start(const char *dir, const char *current);   // begin making quick copies for this folder at once
// The size of the quick copies and thumbnails kept on the card, and a way to take them all away. complete is false when counting was cut short.
size_t imgview_cache_bytes(bool *complete);
int imgview_cache_purge(size_t *freed);   // returns how many files were removed
