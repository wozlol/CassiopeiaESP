#pragma once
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
void jf_close(jf_t *j);
int jf_io_ms(const jf_t *j);   // how much of the last decode was spent reading the card, in milliseconds
