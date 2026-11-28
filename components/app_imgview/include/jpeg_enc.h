#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
// A baseline JPEG writer that takes the picture in bands, so a big picture never has to be in memory whole. 4:2:0, the standard tables.
typedef int (*jenc_sink_t)(void *ctx, const uint8_t *data, size_t n);   // returns 0 when the bytes were taken
typedef struct jenc jenc_t;
// exif: the Exif block of the original (a whole APP1 segment, starting with FF E1), or NULL. quality 1 to 100.
jenc_t *jenc_new(int w, int h, int quality, jenc_sink_t sink, void *ctx, const uint8_t *exif, size_t exif_len);
// Rows of 24 bit RGB, w * 3 bytes a row, top to bottom. Every call except the last must have a multiple of 16 rows.
bool jenc_rows(jenc_t *e, const uint8_t *rgb, int rows);
bool jenc_finish(jenc_t *e);   // ends the file and frees the writer
