#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
// Hearted pictures offered to a phone. The web tool serves them only while this is switched on, and only the ones that are hearted.
#define SHARE_MAX 400
bool share_active(void);
void share_set_active(bool on);
int share_scan(void);                 // looks through the card for hearts.txt files, returns how many hearted pictures there are
const char *share_name(int i);        // the path on the card without the card name, like DCIM/100CANON/IMG_1.JPG
long share_size(int i);
int share_find(const char *rel);      // the number of a hearted picture, or -1
// Sends picture i through send(), at mode 0 full (the file as it is), 1 half or 2 quarter of each side. send returns 0 when the bytes were taken.
bool share_stream(int i, int mode, int (*send)(void *ctx, const uint8_t *d, size_t n), void *ctx);
bool share_zip(int mode, int (*send)(void *ctx, const uint8_t *d, size_t n), void *ctx);   // all hearted pictures as one zip file, stored, written as it goes
