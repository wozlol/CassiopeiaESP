#pragma once
#include <stdbool.h>
#define QR_MAX_SIZE 37   // version 5
// Makes a QR code for a short text (up to 106 bytes), low error correction. modules gets size*size bytes, 1 is dark. Returns the size, or 0 when the text is too long.
int qr_encode(const char *text, unsigned char *modules);
