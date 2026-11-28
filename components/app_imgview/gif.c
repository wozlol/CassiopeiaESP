// An animated GIF decoder that makes one frame at a time onto a canvas, so a long animation never has to be held whole.
#include <stdlib.h>
#include <string.h>
#include "esp_heap_caps.h"
#include "gif.h"

struct gif {
    const uint8_t *d; size_t n, start, pos;
    int w, h;
    uint16_t *canvas, *saved;
    uint8_t *idx;
    uint16_t gpal[256]; int gcount;   // the global palette as panel ordered RGB565
    int frame_no, total;   // frames made since the start, and how many there are once the end was reached
    int last_dispose, lx, ly, lw, lh;   // how the frame on screen is to be taken away before the next one
    int trans, delay, dispose;          // of the next frame, from its extension block
    uint16_t prefix[4096]; uint8_t suffix[4096], stack[4097];
};

static uint16_t col565(const uint8_t *p) {
    uint16_t v = (uint16_t)(((p[0] & 0xF8) << 8) | ((p[1] & 0xFC) << 3) | (p[2] >> 3));
    return (uint16_t)((v >> 8) | (v << 8));
}
gif_t *gif_open(const uint8_t *d, size_t n, int *w, int *h) {
    if (n < 13 || memcmp(d, "GIF8", 4) || (d[4] != '7' && d[4] != '9')) return NULL;
    gif_t *g = heap_caps_calloc(1, sizeof *g, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g) return NULL;
    g->d = d; g->n = n;
    g->w = d[6] | (d[7] << 8); g->h = d[8] | (d[9] << 8);
    if (g->w < 1 || g->h < 1 || (long)g->w * g->h > 4000000L) { free(g); return NULL; }
    size_t p = 13;
    if (d[10] & 0x80) {
        g->gcount = 2 << (d[10] & 7);
        if (p + (size_t)g->gcount * 3 > n) { free(g); return NULL; }
        for (int i = 0; i < g->gcount; i++) g->gpal[i] = col565(d + p + 3 * i);
        p += (size_t)g->gcount * 3;
    }
    g->start = g->pos = p;
    g->canvas = heap_caps_calloc((size_t)g->w * g->h, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    g->idx = heap_caps_malloc((size_t)g->w * g->h, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!g->canvas || !g->idx) { gif_close(g); return NULL; }
    g->trans = -1;
    *w = g->w; *h = g->h;
    return g;
}
void gif_close(gif_t *g) { if (!g) return; free(g->canvas); free(g->saved); free(g->idx); free(g); }
uint16_t *gif_canvas(gif_t *g) { return g->canvas; }
int gif_frame_no(const gif_t *g) { return g->frame_no; }
void gif_rewind(gif_t *g) { g->pos = g->start; g->frame_no = 0; g->last_dispose = 0; memset(g->canvas, 0, (size_t)g->w * g->h * 2); g->trans = -1; }

// reads the data sub-blocks of the image into out, returns false on a damaged one
static bool lzw(gif_t *g, int minbits, uint8_t *out, size_t outn) {
    const uint8_t *d = g->d; size_t n = g->n, p = g->pos;
    if (minbits < 2 || minbits > 8) return false;
    int clear = 1 << minbits, eoi = clear + 1, next = clear + 2, bits = minbits + 1, mask = (1 << bits) - 1;
    uint32_t acc = 0; int nb = 0, prev = -1, first = 0;
    size_t o = 0; int blk = 0;
    bool done = false;
    while (!done) {
        while (nb < bits) {
            if (blk == 0) { if (p >= n) { done = true; break; } blk = d[p++]; if (blk == 0) { done = true; break; } }
            if (p >= n) { done = true; break; }
            acc |= (uint32_t)d[p++] << nb; nb += 8; blk--;
        }
        if (done && nb < bits) break;
        int code = (int)(acc & (uint32_t)mask); acc >>= bits; nb -= bits;
        if (code == clear) { bits = minbits + 1; mask = (1 << bits) - 1; next = clear + 2; prev = -1; continue; }
        if (code == eoi) break;
        if (prev == -1) { if (code >= clear) break; if (o < outn) out[o++] = (uint8_t)code; prev = code; first = code; continue; }
        int in = code, sp = 0;
        if (code >= next) { g->stack[sp++] = (uint8_t)first; code = prev; }
        while (code >= clear) { if (sp >= 4096) return false; g->stack[sp++] = g->suffix[code]; code = g->prefix[code]; }
        first = code;
        g->stack[sp++] = (uint8_t)first;
        while (sp > 0 && o < outn) out[o++] = g->stack[--sp];
        if (next < 4096) {
            g->prefix[next] = (uint16_t)prev; g->suffix[next] = (uint8_t)first; next++;
            if (next == (1 << bits) && bits < 12) { bits++; mask = (1 << bits) - 1; }
        }
        prev = in;
    }
    // on to the end of the sub-blocks
    while (blk > 0 && p < n) { p += (size_t)blk; blk = 0; if (p < n) {} }
    while (p < n) { int b = d[p++]; if (b == 0) break; p += (size_t)b; }
    g->pos = p;
    return true;
}

// Makes the next frame on the canvas. At the end it starts again from the first one. delay_ms is how long this frame is to be seen.
bool gif_next(gif_t *g, int *delay_ms) {
    const uint8_t *d = g->d;
    // take away the last frame the way it asked to be taken away
    if (g->last_dispose == 2) {
        for (int y = g->ly; y < g->ly + g->lh && y < g->h; y++) for (int x = g->lx; x < g->lx + g->lw && x < g->w; x++) g->canvas[(size_t)y * g->w + x] = 0;
    } else if (g->last_dispose == 3 && g->saved) memcpy(g->canvas, g->saved, (size_t)g->w * g->h * 2);
    g->last_dispose = 0;
    bool wrapped = false;
    for (;;) {
        if (g->pos >= g->n) { if (wrapped || g->frame_no == 0) return false; g->total = g->frame_no; gif_rewind(g); wrapped = true; continue; }
        int b = d[g->pos++];
        if (b == 0x3B) { if (wrapped || g->frame_no == 0) return false; g->total = g->frame_no; gif_rewind(g); wrapped = true; continue; }   // the end: start over
        if (b == 0x21) {   // an extension
            if (g->pos >= g->n) return false;
            int label = d[g->pos++];
            if (label == 0xF9 && g->pos + 5 < g->n) {   // graphic control: how long, how to take it away, which color is clear
                int flags = d[g->pos + 1];
                g->dispose = (flags >> 2) & 7;
                g->delay = (d[g->pos + 2] | (d[g->pos + 3] << 8)) * 10;
                g->trans = (flags & 1) ? d[g->pos + 4] : -1;
            }
            while (g->pos < g->n) { int s = d[g->pos++]; if (s == 0) break; g->pos += (size_t)s; }
            continue;
        }
        if (b != 0x2C) continue;
        if (g->pos + 9 > g->n) return false;
        int fx = d[g->pos] | (d[g->pos + 1] << 8), fy = d[g->pos + 2] | (d[g->pos + 3] << 8), fw = d[g->pos + 4] | (d[g->pos + 5] << 8), fh = d[g->pos + 6] | (d[g->pos + 7] << 8);
        int fl = d[g->pos + 8];
        g->pos += 9;
        uint16_t lpal[256];
        const uint16_t *pal = g->gpal;
        if (fl & 0x80) {
            int cnt = 2 << (fl & 7);
            if (g->pos + (size_t)cnt * 3 > g->n) return false;
            for (int i = 0; i < cnt; i++) lpal[i] = col565(d + g->pos + 3 * i);
            for (int i = cnt; i < 256; i++) lpal[i] = 0;
            g->pos += (size_t)cnt * 3;
            pal = lpal;
        }
        if (g->pos >= g->n || fw < 1 || fh < 1 || (long)fw * fh > (long)g->w * g->h) return false;
        int minbits = d[g->pos++];
        if (g->dispose == 3) { if (!g->saved) g->saved = heap_caps_malloc((size_t)g->w * g->h * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); if (g->saved) memcpy(g->saved, g->canvas, (size_t)g->w * g->h * 2); }
        memset(g->idx, 0, (size_t)fw * fh);
        if (!lzw(g, minbits, g->idx, (size_t)fw * fh)) return false;
        bool inter = fl & 0x40;
        static const int start[4] = {0, 4, 2, 1}, step[4] = {8, 8, 4, 2};
        int row = 0, pass = 0, y = 0;
        for (int i = 0; i < fh; i++) {
            if (inter) { y = row; row += step[pass]; while (row >= fh && pass < 3) { pass++; row = start[pass]; } }
            else y = i;
            int cy = fy + y;
            if (cy >= g->h) continue;
            for (int x = 0; x < fw; x++) {
                int cx = fx + x;
                if (cx >= g->w) break;
                int ci = g->idx[(size_t)i * fw + x];
                if (ci == g->trans) continue;
                g->canvas[(size_t)cy * g->w + cx] = pal[ci];
            }
        }
        g->last_dispose = g->dispose; g->lx = fx; g->ly = fy; g->lw = fw; g->lh = fh;
        g->frame_no++;
        *delay_ms = g->delay < 20 ? 100 : g->delay;   // no delay, or less than a fiftieth of a second, is shown like browsers do
        g->dispose = 0; g->delay = 0; g->trans = -1;
        return true;
    }
}

int gif_total(const gif_t *g) { return g->total; }
// True when there is another picture after the one just made, so a still GIF is not played over and over.
bool gif_more(const gif_t *g) {
    size_t p = g->pos;
    while (p < g->n) {
        int b = g->d[p++];
        if (b == 0x2C) return true;
        if (b == 0x3B) return false;
        if (b == 0x21) { p++; while (p < g->n) { int s = g->d[p++]; if (s == 0) break; p += (size_t)s; } }
    }
    return false;
}
// Goes to frame idx (counted from 0): one on from the present one is quick, any other means starting over from the first.
bool gif_seek(gif_t *g, int idx, int *delay_ms) {
    int cur = g->frame_no - 1;
    if (idx == cur) { *delay_ms = 100; return true; }
    if (idx != cur + 1) gif_rewind(g);
    while (g->frame_no <= idx) { if (!gif_next(g, delay_ms)) return false; if (g->frame_no == 1 && idx > 0 && g->total == 1) break; }
    return true;
}
