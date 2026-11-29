#pragma once
#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
typedef struct jf jf_t;
// Reads the headers of a baseline JPEG file. Returns NULL for anything else (progressive, arithmetic coding). The file is not kept open.
jf_t *jf_open_path(const char *path, int *w, int *h);
// True once a pass over the whole picture has been made. It leaves an index of places in the data, so a part can then be decoded without
// reading what is before it. The first whole picture decode makes it.
bool jf_indexed(const jf_t *j);
// Decodes the part of the picture inside the rectangle x0, y0, rw, rh (in picture pixels, rw and rh a multiple of den) shrunk by den (1, 2, 4 or 8)
// into out, rw/den by rh/den pixels, panel ordered RGB565.
bool jf_region(jf_t *j, int den, int x0, int y0, int rw, int rh, uint16_t *out);
bool jf_region_bg(jf_t *j, int den, int x0, int y0, int rw, int rh, uint16_t *out);   // for work on another picture, stops early when the flag from jf_set_fg_flag is set
bool jf_region_stop(jf_t *j, int den, int x0, int y0, int rw, int rh, uint16_t *out, volatile int *stop);   // stops at the next row when *stop goes up
void jf_set_fg_flag(volatile int *flag);
void jf_close(jf_t *j);
int jf_io_ms(const jf_t *j);   // how much of the last decode was spent reading the card, in milliseconds
size_t jf_index_count(const jf_t *j);   // how many places the index holds
size_t jf_index_ck_size(void);          // the size of one
bool jf_index_export(const jf_t *j, void *ck, uint8_t *set);   // copies the index out, buffers of count times size and of count bytes
bool jf_index_import(jf_t *j, const void *ck, const uint8_t *set);   // puts a copied index back, so the picture counts as indexed
const char *jf_last_fail(void);   // why the last decode returned false, in words
void jf_cancel(bool on);   // true: decodes that are running stop at the next row and return false
bool jf_region_rgb(jf_t *j, int den, int x0, int y0, int rw, int rh, uint8_t *out);   // like jf_region with 24 bit pixels
