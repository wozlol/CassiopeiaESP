#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct gif gif_t;
// d is the whole file, which must stay where it is. w and h come back as the size of the picture.
gif_t *gif_open(const uint8_t *d, size_t n, int *w, int *h);
// Makes the next frame on the canvas, and how long it is to be seen. After the last frame it starts again. False when the file is damaged.
bool gif_next(gif_t *g, int *delay_ms);
void gif_rewind(gif_t *g);                // the next frame is the first
uint16_t *gif_canvas(gif_t *g);           // the picture so far, panel ordered RGB565
int gif_frame_no(const gif_t *g);         // how many frames were made since the start
void gif_close(gif_t *g);
int gif_total(const gif_t *g);            // how many frames, 0 until the end has been reached once
bool gif_more(const gif_t *g);            // there is a frame after the one just made
bool gif_seek(gif_t *g, int idx, int *delay_ms);   // makes frame idx (from 0) the one on the canvas
