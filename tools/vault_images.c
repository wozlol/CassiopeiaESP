// Desktop generation of the exact Vault .b thumbnail and .q JPEG overview/index.
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <math.h>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_BMP
#define STBI_ONLY_GIF
#include "stb_image.h"

// The firmware decoder reopens its source for each pass. On the desktop its
// source is decrypted in RAM, so no unencrypted copy is written to disk.
static const unsigned char *image_source;
static size_t image_length;
static FILE *image_fopen(const char *path, const char *mode) {
    (void)path;
    return fmemopen((void *)image_source, image_length, mode);
}
#define fopen image_fopen
#include "../components/app_imgview/jpeg_fast.c"
#undef fopen

// Matches qhdr_t's ESP layout including its two trailing padding bytes.
typedef struct { uint32_t magic, key, count; uint16_t w, h, ow, oh, cks, pad; } cache_header;
_Static_assert(sizeof(cache_header) == 24, "Cache header layout changed");

void desktop_vault_free(void *p) { free(p); }

// EXIF helpers and orientation mapping below mirror the viewer.

static uint16_t rd16(const uint8_t *p, bool le) { return le ? (uint16_t)(p[0] | (p[1] << 8)) : (uint16_t)((p[0] << 8) | p[1]); }
static uint32_t rd32(const uint8_t *p, bool le) { return le ? ((uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24)) : (((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]); }
// d is the start of a JPEG and n how much of it is here. Sets the orientation (1 to 8) and where the small preview is, from the start of d.
static void exif_scan(const uint8_t *d, size_t n, int *orient, size_t *toff, size_t *tlen) {
    *orient = 1; *toff = *tlen = 0;
    for (size_t i = 2; i + 4 <= n && d[i] == 0xFF;) {
        uint8_t m = d[i + 1];
        if (m == 0xDA || m == 0xD9) break;
        size_t sl = ((size_t)d[i + 2] << 8) | d[i + 3];
        if (m == 0xE1 && i + 16 <= n && !memcmp(d + i + 4, "Exif\0\0", 6)) {
            const uint8_t *T = d + i + 10;
            size_t avail = sl >= 8 ? sl - 8 : 0;
            if (i + 10 + avail > n) avail = n - i - 10;
            if (avail < 16) return;
            bool le = T[0] == 'I';
            if (!(T[0] == 'I' || T[0] == 'M')) return;
            uint32_t ifd = rd32(T + 4, le);
            for (int pass = 0; pass < 2 && ifd && ifd + 2 <= avail; pass++) {
                int cnt = rd16(T + ifd, le);
                if (ifd + 2 + (size_t)cnt * 12 + 4 > avail) return;
                uint32_t off = 0, len = 0;
                for (int e = 0; e < cnt; e++) {
                    const uint8_t *en = T + ifd + 2 + (size_t)e * 12;
                    uint16_t tag = rd16(en, le);
                    if (pass == 0 && tag == 0x0112) { int o = rd16(en + 8, le); if (o >= 1 && o <= 8) *orient = o; }
                    if (pass == 1 && tag == 0x0201) off = rd32(en + 8, le);
                    if (pass == 1 && tag == 0x0202) len = rd32(en + 8, le);
                }
                if (pass == 1 && off && len && (size_t)off + len <= avail) { *toff = i + 10 + off; *tlen = len; }
                ifd = rd32(T + ifd + 2 + (size_t)cnt * 12, le);   // the next list is the preview's
            }
            return;
        }
        i += 2 + sl;
    }
}
// Where a pixel of the picture as it should be seen comes from in the picture as it is stored. rw and rh are the stored size.
static inline void orient_map(int o, int ox, int oy, int rw, int rh, int *rx, int *ry) {
    switch (o) {
        case 2: *rx = rw - 1 - ox; *ry = oy; break;
        case 3: *rx = rw - 1 - ox; *ry = rh - 1 - oy; break;
        case 4: *rx = ox; *ry = rh - 1 - oy; break;
        case 5: *rx = oy; *ry = ox; break;
        case 6: *rx = oy; *ry = rh - 1 - ox; break;
        case 7: *rx = rw - 1 - oy; *ry = rh - 1 - ox; break;
        case 8: *rx = rw - 1 - oy; *ry = ox; break;
        default: *rx = ox; *ry = oy; break;
    }
}

// All pixel buffers use the panel's byte order: big-endian RGB565.
int desktop_vault_caches(const uint8_t *data, size_t length, uint32_t key,
                         void **thumb, size_t *tn, void **quick, size_t *qn,
                         void **quarter, size_t *rn) {
    *thumb = *quick = *quarter = NULL;
    *tn = *qn = *rn = 0;
    if (length > 0x7fffffff) return -1;
    int w, h, nc;
    uint8_t *rgb = stbi_load_from_memory(data, (int)length, &w, &h, &nc, 3);
    if (!rgb) return -1;
    int o = 1;
    size_t off, len;
    if (length > 2 && data[0] == 255 && data[1] == 216) exif_scan(data, length, &o, &off, &len);
    const int tw = 116, th = 102;
    uint8_t *b = malloc(8 + tw * th * 2);
    if (!b) { stbi_image_free(rgb); return -1; }
    uint32_t hd[2] = {(tw << 16) | th, key};
    memcpy(b, hd, 8);
    int dw = o >= 5 ? h : w, dh = o >= 5 ? w : h;
    float cover = fmaxf((float)tw / dw, (float)th / dh);
    float x0 = (dw - tw / cover) / 2, y0 = (dh - th / cover) / 2;
    for (int y = 0; y < th; y++) for (int x = 0; x < tw; x++) {
        int ax = (int)(x0 + x / cover), ay = (int)(y0 + y / cover);
        int bx = (int)(x0 + (x + 1) / cover), by = (int)(y0 + (y + 1) / cover);
        if (bx <= ax) bx = ax + 1;
        if (by <= ay) by = ay + 1;
        int sx, sy, ex, ey;
        orient_map(o, ax, ay, w, h, &sx, &sy);
        orient_map(o, bx - 1, by - 1, w, h, &ex, &ey);
        int lx = sx < ex ? sx : ex, hx = sx > ex ? sx : ex;
        int ly = sy < ey ? sy : ey, hy = sy > ey ? sy : ey;
        uint64_t r = 0, g = 0, blue = 0, count = 0;
        for (int yy = ly; yy <= hy && yy < h; yy++) for (int xx = lx; xx <= hx && xx < w; xx++) {
            if (xx < 0 || yy < 0) continue;
            const uint8_t *p = rgb + ((size_t)yy * w + xx) * 3;
            r += p[0] >> 3; g += p[1] >> 2; blue += p[2] >> 3; count++;
        }
        uint16_t v = count ? (uint16_t)(((r / count) << 11) | ((g / count) << 5) | (blue / count)) : 0;
        b[8 + (y * tw + x) * 2] = v >> 8;
        b[9 + (y * tw + x) * 2] = v & 255;
    }
    stbi_image_free(rgb);
    *thumb = b; *tn = 8 + tw * th * 2;
    image_source = data; image_length = length;
    jf_t *j = jf_open_path("desktop-memory", &w, &h);
    if (!j) { image_source = NULL; image_length = 0; return 0; }  // Only baseline JPEG has .q/.r caches.
    int ow = w / 8, oh = h / 8;
    size_t count = jf_index_count(j), cks = jf_index_ck_size();
    size_t bytes = sizeof(cache_header) + (size_t)ow * oh * 2 + count * (cks + 1);
    uint8_t *q = calloc(1, bytes);
    if (q && ow && oh && jf_region(j, 8, 0, 0, ow * 8, oh * 8, (uint16_t *)(q + sizeof(cache_header)))) {
        cache_header header = {0x32515721u, key, (uint32_t)count, w, h, ow, oh, cks, 0};
        memcpy(q, &header, sizeof header);
        size_t pos = sizeof header + (size_t)ow * oh * 2;
        if (jf_index_export(j, q + pos, q + pos + count * cks)) { *quick = q; *qn = bytes; q = NULL; }
    }
    free(q);
    int rw = w / 4, rh = h / 4;
    bytes = 16 + (size_t)rw * rh * 2;
    uint8_t *r = malloc(bytes);
    if (r && rw && rh && jf_region(j, 4, 0, 0, rw * 4, rh * 4, (uint16_t *)(r + 16))) {
        uint32_t magic = 0x31525721u;
        uint16_t dims[4] = {w, h, rw, rh};
        memcpy(r, &magic, 4); memcpy(r + 4, &key, 4); memcpy(r + 8, dims, 8);
        *quarter = r; *rn = bytes; r = NULL;
    }
    free(r);
    jf_close(j);
    image_source = NULL; image_length = 0;
    return 0;
}

// Compatibility check used by desktop tests: import the saved checkpoints into
// a fresh firmware decoder and compare a distant full-resolution region, plus
// the overview and quarter pixels against fresh decoder output.
int desktop_vault_check_cache(const uint8_t *data, size_t length, uint32_t key,
                              const uint8_t *q, size_t qn, const uint8_t *r, size_t rn) {
    if (qn < 24 || rn < 16) return 0;
    cache_header h;
    memcpy(&h, q, sizeof h);
    image_source = data; image_length = length;
    int w, height;
    jf_t *a = jf_open_path("desktop-memory", &w, &height);
    jf_t *b = jf_open_path("desktop-memory", &w, &height);
    int ok = a && b && h.magic == 0x32515721u && h.key == key && h.w == w && h.h == height
        && h.ow == w / 8 && h.oh == height / 8 && h.count == jf_index_count(a) && h.cks == jf_index_ck_size();
    size_t pixels = (size_t)h.ow * h.oh * 2;
    if (ok) ok = qn == 24 + pixels + (size_t)h.count * (h.cks + 1);
    uint16_t *out = NULL, *reference = NULL;
    if (ok) {
        size_t capacity = (size_t)w * height * 2;
        out = malloc(capacity); reference = malloc(capacity);
        ok = out && reference && jf_region(b, 8, 0, 0, h.ow * 8, h.oh * 8, reference)
            && !memcmp(reference, q + 24, pixels)
            && jf_index_import(a, q + 24 + pixels, q + 24 + pixels + (size_t)h.count * h.cks);
    }
    if (ok) {
        int rw = w < 64 ? w : 64, rh = height < 64 ? height : 64;
        ok = jf_region(a, 1, w - rw, height - rh, rw, rh, out)
            && jf_region(b, 1, w - rw, height - rh, rw, rh, reference)
            && !memcmp(out, reference, (size_t)rw * rh * 2);
    }
    if (ok) {
        uint32_t magic, rkey;
        uint16_t dims[4];
        memcpy(&magic, r, 4); memcpy(&rkey, r + 4, 4); memcpy(dims, r + 8, 8);
        int rw = w / 4, rh = height / 4;
        ok = magic == 0x31525721u && rkey == key && dims[0] == w && dims[1] == height
            && dims[2] == rw && dims[3] == rh && rn == 16 + (size_t)rw * rh * 2
            && jf_region(b, 4, 0, 0, rw * 4, rh * 4, reference)
            && !memcmp(reference, r + 16, (size_t)rw * rh * 2);
    }
    free(out); free(reference);
    jf_close(a); jf_close(b);
    image_source = NULL; image_length = 0;
    return ok;
}

