// A baseline JPEG decoder that decodes only what a view needs. Every block's coefficients have to be read to find where the next one starts, but
// the ones outside the wanted part are skipped without being turned into pixels, and for a one eighth view only the average of each block is used.
// That is what makes a 24 megapixel camera file open in a couple of seconds, a plain decoder spends many seconds turning every block into pixels.
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "esp_heap_caps.h"
#include "esp_timer.h"
#include "jpeg_fast.h"
#ifdef ESP_PLATFORM
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define JF_PAUSE() vTaskDelay(1)
#else
#define JF_PAUSE() ((void)0)
#endif

typedef struct { int id, h, v, tq, dct, act, bw; uint8_t *pad; } comp_t;
typedef struct { uint16_t lut[512]; int maxcode[18], mincode[18], valptr[18]; uint8_t val[256]; bool ok; } huff_t;
typedef struct { uint32_t off, acc; uint8_t cnt, eod, marker; int16_t pred[3]; } ck_t;   // where the data stood at the start of an MCU: enough to carry on from there
#define CK_STEP 8   // one of these for every 8 MCUs along a row
struct jf {
    char path[260];
    FILE *f;
    long buf_off;   // the position in the file of buf[0]
    ck_t *ck;       // [mcuy][ckcols]
    uint8_t *ck_set;
    int ckcols;
    bool indexed;   // a pass over the whole picture was made, so parts can be reached without reading what is before them
    long data_off;
    int w, h, nc, hmax, vmax, mcux, mcuy, ri;
    comp_t c[3];
    huff_t dc[4], ac[4];
    uint16_t q[4][64];
    // bit reader
    uint8_t *buf;   // 32 KB, in the fast RAM: bigger reads from the card are quicker
    int bn, bp;
    int64_t io_us;  // time spent in reads from the card during the last pass
    uint32_t acc; int cnt;
    volatile int busy;   // a task is decoding with this one, a second one waits its turn
    bool at_eof;    // the end of the file was read into the buffer
    bool eod;       // a marker or the end of the file was reached
    int marker;     // the marker that stopped the data, 0 for none
};

static const uint8_t ZZ[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};

static void huff_build(huff_t *t, const uint8_t *bits /* 16 */, const uint8_t *vals, int total) {
    memset(t->lut, 0, sizeof t->lut);
    int code = 0, k = 0;
    for (int l = 1; l <= 16; l++) {
        t->valptr[l] = k; t->mincode[l] = code;
        for (int i = 0; i < bits[l - 1]; i++, code++, k++) {
            if (l <= 9) {   // codes up to nine bits are found with one table lookup
                int first = code << (9 - l), n = 1 << (9 - l);
                for (int j = 0; j < n; j++) t->lut[first + j] = (uint16_t)((l << 8) | vals[k]);
            }
        }
        t->maxcode[l] = bits[l - 1] ? code - 1 : -1;
        code <<= 1;
    }
    memcpy(t->val, vals, (size_t)total);
    t->ok = true;
}

#define JBUF 32768
static void fill_more(jf_t *j) {   // keeps what is left of the buffer and reads on after it
    j->buf_off += j->bp;
    int rem = j->bn - j->bp;
    if (rem > 0) memmove(j->buf, j->buf + j->bp, (size_t)rem);
    int64_t t0 = esp_timer_get_time();
    int n = (int)fread(j->buf + rem, 1, JBUF - (size_t)rem, j->f);
    j->io_us += esp_timer_get_time() - t0;
    if (n < (int)(JBUF - (size_t)rem)) j->at_eof = true;
    j->bn = rem + (n > 0 ? n : 0);
    j->bp = 0;
}
static inline void refill(jf_t *j) {
    while (j->cnt <= 24) {
        int b = 0;
        if (!j->eod) {
            if (j->bn - j->bp < 2) { fill_more(j); if (j->bn - j->bp < 1) j->eod = true; }
            if (!j->eod) {
                b = j->buf[j->bp++];
                if (b == 0xFF) {
                    int nx = j->bp < j->bn ? j->buf[j->bp] : 0xD9;
                    if (nx == 0) j->bp++;                       // a stuffed byte, the data really is FF
                    else { j->eod = true; j->marker = nx; b = 0; j->bp--; }   // a marker ends the data, bp stays on its FF
                }
            }
        }
        j->acc |= (uint32_t)b << (24 - j->cnt);
        j->cnt += 8;
    }
}
static inline int huff_decode(jf_t *j, const huff_t *t) {
    refill(j);
    uint16_t e = t->lut[j->acc >> 23];
    if (e) { int l = e >> 8; j->acc <<= l; j->cnt -= l; return e & 255; }
    int code = (int)(j->acc >> 22) & 0x3FF;   // ten bits to start with, then one more at a time
    int l = 10;
    for (;; l++) {
        if (l > 16) { j->acc <<= 16; j->cnt -= 16; return 0; }
        code = (int)(j->acc >> (32 - l));
        if (t->maxcode[l] >= 0 && code <= t->maxcode[l] && code >= t->mincode[l]) break;
    }
    j->acc <<= l; j->cnt -= l;
    return t->val[t->valptr[l] + code - t->mincode[l]];
}
static inline int get_bits(jf_t *j, int n) {
    if (n == 0) return 0;
    refill(j);
    int v = (int)(j->acc >> (32 - n));
    j->acc <<= n; j->cnt -= n;
    return v;
}
static inline void skip_bits(jf_t *j, int n) {
    while (n > 16) { refill(j); j->acc <<= 16; j->cnt -= 16; n -= 16; }
    refill(j); j->acc <<= n; j->cnt -= n;
}
static inline int extend(int v, int s) { return v < (1 << (s - 1)) ? v - (1 << s) + 1 : v; }

static void restart_sync(jf_t *j) {   // at a restart: throw away the leftover bits, step over the marker, start fresh
    j->acc = 0; j->cnt = 0;
    if (j->bn - j->bp < 2) fill_more(j);
    if (j->marker >= 0xD0 && j->marker <= 0xD7) {   // the reader stopped right at it
        j->bp += 2; j->eod = false; j->marker = 0;
        return;
    }
    for (;;) {   // not found yet: look for it
        if (j->bn - j->bp < 2) { fill_more(j); if (j->bn - j->bp < 2) { j->eod = true; return; } }
        if (j->buf[j->bp] == 0xFF) {
            int nx = j->buf[j->bp + 1];
            if (nx >= 0xD0 && nx <= 0xD7) { j->bp += 2; j->eod = false; j->marker = 0; return; }
            if (nx != 0 && nx != 0xFF) { j->eod = true; j->marker = nx; return; }
        }
        j->bp++;
    }
}

jf_t *jf_open_path(const char *path, int *w, int *h) {
    jf_t *j = heap_caps_calloc(1, sizeof *j, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!j) return NULL;
    snprintf(j->path, sizeof j->path, "%s", path);
    FILE *f = fopen(path, "rb");
    if (!f) { free(j); return NULL; }
    j->f = f;
    uint8_t b2[2];
    if (fread(b2, 1, 2, f) != 2 || b2[0] != 0xFF || b2[1] != 0xD8) goto bad;
    bool got_sof = false;
    for (;;) {
        uint8_t m[4];
        int c;
        do { c = fgetc(f); } while (c != 0xFF && c != EOF);
        do { c = fgetc(f); } while (c == 0xFF);
        if (c == EOF) goto bad;
        int mk = c;
        if (mk == 0xD8 || mk == 0x01 || (mk >= 0xD0 && mk <= 0xD7) || mk == 0) continue;
        if (fread(m, 1, 2, f) != 2) goto bad;
        int len = (m[0] << 8) | m[1];
        if (len < 2) goto bad;
        uint8_t *seg = malloc((size_t)len);
        if (!seg) goto bad;
        if (fread(seg, 1, (size_t)len - 2, f) != (size_t)len - 2) { free(seg); goto bad; }
        int sl = len - 2;
        if (mk == 0xC0 || mk == 0xC1) {   // baseline, or extended sequential with 8 bit samples
            if (sl < 6 || seg[0] != 8) { free(seg); goto bad; }
            j->h = (seg[1] << 8) | seg[2]; j->w = (seg[3] << 8) | seg[4]; j->nc = seg[5];
            if ((j->nc != 1 && j->nc != 3) || sl < 6 + 3 * j->nc || j->w < 1 || j->h < 1) { free(seg); goto bad; }
            for (int i = 0; i < j->nc; i++) {
                j->c[i].id = seg[6 + 3 * i]; j->c[i].h = seg[7 + 3 * i] >> 4; j->c[i].v = seg[7 + 3 * i] & 15; j->c[i].tq = seg[8 + 3 * i] & 3;
                if (j->nc == 1) j->c[i].h = j->c[i].v = 1;
                if (j->c[i].h < 1 || j->c[i].h > 2 || j->c[i].v < 1 || j->c[i].v > 2) { free(seg); goto bad; }
                if (j->c[i].h > j->hmax) j->hmax = j->c[i].h;
                if (j->c[i].v > j->vmax) j->vmax = j->c[i].v;
            }
            j->mcux = (j->w + 8 * j->hmax - 1) / (8 * j->hmax); j->mcuy = (j->h + 8 * j->vmax - 1) / (8 * j->vmax);
            got_sof = true;
        } else if (mk == 0xC2 || mk == 0xC3 || (mk >= 0xC5 && mk <= 0xCF && mk != 0xC8 && mk != 0xCC && mk != 0xC4)) { free(seg); goto bad; }   // progressive, lossless, arithmetic: not here
        else if (mk == 0xDB) {
            for (int o = 0; o < sl;) {
                int pq = seg[o] >> 4, tq = seg[o] & 3;
                o++;
                if (o + (pq ? 128 : 64) > sl) break;
                for (int i = 0; i < 64; i++) j->q[tq][ZZ[i]] = pq ? (uint16_t)((seg[o + 2 * i] << 8) | seg[o + 2 * i + 1]) : seg[o + i];   // kept in natural order
                o += pq ? 128 : 64;
            }
        } else if (mk == 0xC4) {
            for (int o = 0; o + 17 <= sl;) {
                int tc = seg[o] >> 4, th = seg[o] & 3;
                int total = 0;
                for (int l = 0; l < 16; l++) total += seg[o + 1 + l];
                if (total > 256 || o + 17 + total > sl) break;
                huff_build(tc == 0 ? &j->dc[th] : &j->ac[th], seg + o + 1, seg + o + 17, total);
                o += 17 + total;
            }
        } else if (mk == 0xDD) { if (sl >= 2) j->ri = (seg[0] << 8) | seg[1]; }
        else if (mk == 0xDA) {   // the one scan of a baseline picture
            if (!got_sof || sl < 1 + 2 * seg[0] + 3 || seg[0] != j->nc) { free(seg); goto bad; }
            for (int i = 0; i < j->nc; i++) {
                int sel = -1;
                for (int k = 0; k < j->nc; k++) if (j->c[k].id == seg[1 + 2 * i]) sel = k;
                if (sel < 0) { free(seg); goto bad; }
                j->c[sel].dct = seg[2 + 2 * i] >> 4; j->c[sel].act = seg[2 + 2 * i] & 3;
            }
            j->data_off = ftell(f);
            free(seg);
            *w = j->w; *h = j->h;
            j->ckcols = (j->mcux + CK_STEP - 1) / CK_STEP;
            fclose(f); j->f = NULL;
            return j;
        }
        free(seg);
    }
bad:
    fclose(f);
    free(j);
    return NULL;
}
void jf_close(jf_t *j) { if (!j) return; free(j->ck); free(j->ck_set); free(j); }
bool jf_indexed(const jf_t *j) { return j && j->indexed; }

// ---- the transform. A view shrunk by 1, 2, 4 or 8 only needs the lowest n by n frequencies of each block, n = 8, 4, 2 or 1, and an n point
// inverse transform of them gives the block shrunk to n by n pixels. The scale is n/8 for the two directions together.
static float CS[9][8][8];   // CS[n][x][u]: the n point inverse transform
static bool cos_ready;
static void cos_init(void) {
    for (int n = 1; n <= 8; n *= 2) for (int x = 0; x < n; x++) for (int u = 0; u < n; u++)
        CS[n][x][u] = (float)((u == 0 ? sqrt(1.0 / n) : sqrt(2.0 / n)) * cos((2 * x + 1) * u * 3.14159265358979 / (2.0 * n)));
    cos_ready = true;
}
// coef: the dequantized block in natural order (8 wide). out: n by n samples, 0 to 255.
static void idct_n(const int16_t *coef, int n, uint8_t *out) {
    float scale = (float)n / 8.0f;
    if (n == 1) { int p = (int)lrintf(coef[0] * scale) + 128; out[0] = (uint8_t)(p < 0 ? 0 : p > 255 ? 255 : p); return; }
    float t[64];
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        float s = 0;
        for (int u = 0; u < n; u++) s += CS[n][x][u] * coef[y * 8 + u];
        t[y * 8 + x] = s;
    }
    for (int x = 0; x < n; x++) for (int y = 0; y < n; y++) {
        float s = 0;
        for (int v = 0; v < n; v++) s += CS[n][y][v] * t[v * 8 + x];
        int p = (int)lrintf(s * scale) + 128;
        out[y * n + x] = (uint8_t)(p < 0 ? 0 : p > 255 ? 255 : p);
    }
}
static inline uint16_t pack565(int r, int g, int b) {
    r = r < 0 ? 0 : r > 255 ? 255 : r; g = g < 0 ? 0 : g > 255 ? 255 : g; b = b < 0 ? 0 : b > 255 ? 255 : b;
    uint16_t v = (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
    return (uint16_t)((v >> 8) | (v << 8));
}

static inline uint8_t clamp8(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }
typedef struct {
    jf_t *j;
    int den, n, mw, mh, mow, moh, ow, oh, x0, y0, mx0, mx1, my0;
    uint16_t *out;
    uint8_t *out8;   // when set, 24 bit pixels go here instead
    int pred[3], x0d, y0d;
    const struct fast *F;   // tables for the quick way through blocks that are only skipped, NULL when there was no room for them
    int16_t coef[64];
    uint8_t blk[3][4][64];   // the blocks of one MCU, n by n samples each, by component
    volatile int *stop;   // when this flag goes up the decode stops at the next row, NULL for none
} ctx_t;
static inline void store_px(ctx_t *x, size_t i, int r, int g, int b) {
    if (x->out8) { x->out8[i * 3] = clamp8(r); x->out8[i * 3 + 1] = clamp8(g); x->out8[i * 3 + 2] = clamp8(b); }
    else x->out[i] = pack565(r, g, b);
}

static void ck_save(jf_t *j, int my, int mx, const int *pred) {
    if (!j->ck) return;
    ck_t *c = &j->ck[(size_t)my * j->ckcols + mx / CK_STEP];
    c->off = (uint32_t)(j->buf_off + j->bp); c->acc = j->acc; c->cnt = (uint8_t)j->cnt; c->eod = j->eod; c->marker = (uint8_t)j->marker;
    for (int i = 0; i < 3; i++) c->pred[i] = (int16_t)pred[i];
    j->ck_set[(size_t)my * j->ckcols + mx / CK_STEP] = 1;
}
static bool ck_load(jf_t *j, int my, int cc, int *pred) {
    size_t i = (size_t)my * j->ckcols + cc;
    if (!j->ck || !j->ck_set[i]) return false;
    const ck_t *c = &j->ck[i];
    if (fseek(j->f, (long)c->off, SEEK_SET) != 0) return false;
    j->bn = j->bp = 0; j->buf_off = (long)c->off; j->at_eof = false;
    j->acc = c->acc; j->cnt = c->cnt; j->eod = c->eod; j->marker = c->marker;
    for (int k = 0; k < 3; k++) pred[k] = c->pred[k];
    return true;
}


// ---- The quick way through a block that is only skipped, and through the one eighth view where only the first value of each block is used.
// The bit reader lives in local variables, a code and the extra bits behind it are one table lookup, and the buffer is checked once for each MCU
// instead of for every byte. This is where nearly all of the time of a first look at a camera picture goes.
#define GUARD 2560   // the most bytes one MCU can use, so within it the buffer needs no end check
#define SK_EOB 0x400
typedef struct fast { uint16_t dc[4][512]; uint16_t ac[4][512]; uint16_t acl[4][512]; } fast_t;   // acl: the codes as they are, length in the high byte and the symbol in the low byte
static void fast_build(fast_t *F, const jf_t *j) {
    for (int t = 0; t < 4; t++) for (int i = 0; i < 512; i++) {
        F->dc[t][i] = j->dc[t].lut[i];   // length in the high byte, the size of the difference in the low byte
        uint16_t e = j->ac[t].lut[i], v = 0;
        F->acl[t][i] = e;
        if (e) {
            int l = e >> 8, sym = e & 255, r = sym >> 4, sz = sym & 15;
            if (sz) v = (uint16_t)((l + sz) | ((r + 1) << 5));   // bits to step over (the code and the extra bits), and how far on the coefficients go
            else if (r == 15) v = (uint16_t)(l | (16 << 5));
            else v = (uint16_t)(l | SK_EOB);
        }
        F->ac[t][i] = v;
    }
}
static int long_code(const huff_t *t, uint32_t acc, int *len) {   // a code of ten bits or more
    for (int l = 10; l <= 16; l++) {
        int code = (int)(acc >> (32 - l));
        if (t->maxcode[l] >= 0 && code <= t->maxcode[l] && code >= t->mincode[l]) { *len = l; return t->val[t->valptr[l] + code - t->mincode[l]]; }
    }
    *len = 16;
    return 0;
}
#define FILL() while (cnt <= 24) { uint32_t b_; \
    if (p < endp) { b_ = *p; if (b_ == 0xFF) { uint32_t nx_ = p + 1 < endp ? p[1] : 0xD9; if (nx_ == 0) p += 2; else { b_ = 0; marker = (int)nx_; eod = true; } } else p++; } \
    else { b_ = 0; eod = true; } \
    acc |= b_ << (24 - cnt); cnt += 8; }
static void mcu_fast(ctx_t *x, bool inside) {
    jf_t *j = x->j;
    const fast_t *F = x->F;
    uint32_t acc = j->acc;
    int cnt = j->cnt, marker = j->marker;
    const uint8_t *buf = j->buf, *p = buf + j->bp, *endp = buf + j->bn;
    bool eod = j->eod;
    for (int ci = 0; ci < j->nc; ci++) {
        const comp_t *c = &j->c[ci];
        const uint16_t *tdc = F->dc[c->dct], *tac = F->ac[c->act];
        for (int bi = 0, nb = c->h * c->v; bi < nb; bi++) {
            FILL();
            uint16_t e = tdc[acc >> 23];
            int s, l;
            if (e) { l = e >> 8; s = e & 255; }
            else s = long_code(&j->dc[c->dct], acc, &l);
            acc <<= l; cnt -= l;
            int diff = 0;
            if (s) {
                if (s > 16) s = 16;
                FILL();
                int v = (int)(acc >> (32 - s));
                acc <<= s; cnt -= s;
                diff = extend(v, s);
            }
            x->pred[ci] += diff;
            int k = 1;
            do {
                FILL();
                uint32_t a = tac[acc >> 23];
                if (a) {
                    int t = (int)(a & 31);
                    acc <<= t; cnt -= t;
                    if (a & SK_EOB) break;
                    k += (int)(a >> 5) & 31;
                } else {
                    int sym = long_code(&j->ac[c->act], acc, &l);
                    acc <<= l; cnt -= l;
                    int r = sym >> 4, sz = sym & 15;
                    if (sz) { FILL(); acc <<= sz; cnt -= sz; k += r + 1; }
                    else if (r == 15) k += 16;
                    else break;
                }
            } while (k < 64);
            if (inside) { int pv = ((x->pred[ci] * j->q[c->tq][0] + 4) >> 3) + 128; x->blk[ci][bi][0] = (uint8_t)(pv < 0 ? 0 : pv > 255 ? 255 : pv); }
        }
    }
    j->acc = acc; j->cnt = cnt; j->bp = (int)(p - buf); j->eod = eod; j->marker = marker;
}


// The 8 by 8 inverse transform in whole numbers, the way the common JPEG library does it (accurate integer version). coef is already multiplied by the table.
#define CB 13
#define P1 2
#define FX(x) ((int32_t)((x) * (1 << CB) + 0.5))
#define DESC(x, n) (((x) + ((int32_t)1 << ((n) - 1))) >> (n))
static void idct8_fast(const int16_t *coef, uint8_t *out) {
    int32_t ws[64];
    for (int c = 0; c < 8; c++) {
        const int16_t *in = coef + c;
        int32_t *w = ws + c;
        if (!(in[8] | in[16] | in[24] | in[32] | in[40] | in[48] | in[56])) {
            int32_t dc = (int32_t)in[0] * (1 << P1);
            for (int r = 0; r < 8; r++) w[r * 8] = dc;
            continue;
        }
        int32_t z2 = in[16], z3 = in[48];
        int32_t z1 = (z2 + z3) * FX(0.541196100);
        int32_t t2 = z1 + z3 * (-FX(1.847759065)), t3 = z1 + z2 * FX(0.765366865);
        z2 = in[0]; z3 = in[32];
        int32_t t0 = (z2 + z3) * (1 << CB), t1 = (z2 - z3) * (1 << CB);
        int32_t t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
        t0 = in[56]; t1 = in[40]; t2 = in[24]; t3 = in[8];
        z1 = t0 + t3; z2 = t1 + t2; z3 = t0 + t2;
        int32_t z4 = t1 + t3, z5 = (z3 + z4) * FX(1.175875602);
        t0 *= FX(0.298631336); t1 *= FX(2.053119869); t2 *= FX(3.072711026); t3 *= FX(1.501321110);
        z1 *= -FX(0.899976223); z2 *= -FX(2.562915447); z3 *= -FX(1.961570560); z4 *= -FX(0.390180644);
        z3 += z5; z4 += z5;
        t0 += z1 + z3; t1 += z2 + z4; t2 += z2 + z3; t3 += z1 + z4;
        w[0] = DESC(t10 + t3, CB - P1); w[56] = DESC(t10 - t3, CB - P1);
        w[8] = DESC(t11 + t2, CB - P1); w[48] = DESC(t11 - t2, CB - P1);
        w[16] = DESC(t12 + t1, CB - P1); w[40] = DESC(t12 - t1, CB - P1);
        w[24] = DESC(t13 + t0, CB - P1); w[32] = DESC(t13 - t0, CB - P1);
    }
    for (int r = 0; r < 8; r++) {
        const int32_t *w = ws + r * 8;
        uint8_t *o = out + r * 8;
        int32_t z2 = w[2], z3 = w[6];
        int32_t z1 = (z2 + z3) * FX(0.541196100);
        int32_t t2 = z1 + z3 * (-FX(1.847759065)), t3 = z1 + z2 * FX(0.765366865);
        int32_t t0 = (w[0] + w[4]) * (1 << CB), t1 = (w[0] - w[4]) * (1 << CB);
        int32_t t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
        t0 = w[7]; t1 = w[5]; t2 = w[3]; t3 = w[1];
        z1 = t0 + t3; z2 = t1 + t2; z3 = t0 + t2;
        int32_t z4 = t1 + t3, z5 = (z3 + z4) * FX(1.175875602);
        t0 *= FX(0.298631336); t1 *= FX(2.053119869); t2 *= FX(3.072711026); t3 *= FX(1.501321110);
        z1 *= -FX(0.899976223); z2 *= -FX(2.562915447); z3 *= -FX(1.961570560); z4 *= -FX(0.390180644);
        z3 += z5; z4 += z5;
        t0 += z1 + z3; t1 += z2 + z4; t2 += z2 + z3; t3 += z1 + z4;
        int32_t v[8] = {DESC(t10 + t3, CB + P1 + 3), DESC(t11 + t2, CB + P1 + 3), DESC(t12 + t1, CB + P1 + 3), DESC(t13 + t0, CB + P1 + 3),
                        DESC(t13 - t0, CB + P1 + 3), DESC(t12 - t1, CB + P1 + 3), DESC(t11 - t2, CB + P1 + 3), DESC(t10 - t3, CB + P1 + 3)};
        for (int k = 0; k < 8; k++) { int p = v[k] + 128; o[k] = (uint8_t)(p < 0 ? 0 : p > 255 ? 255 : p); }
    }
}

// An MCU in the wanted part, shrunk to n by n for each block (n is 2, 4 or 8). The values that the shrunk block uses are read, and the rest of the
// block is stepped over with the quick tables.
static const uint8_t KMAX[9] = {0, 0, 4, 0, 24, 0, 0, 0, 63};   // the last place in the zigzag order that a block shrunk to n by n uses
static void mcu_window(ctx_t *x) {
    jf_t *j = x->j;
    const fast_t *F = x->F;
    const int n = x->n, kmax = KMAX[n];
    uint32_t acc = j->acc;
    int cnt = j->cnt, marker = j->marker;
    const uint8_t *buf = j->buf, *p = buf + j->bp, *endp = buf + j->bn;
    bool eod = j->eod;
    for (int ci = 0; ci < j->nc; ci++) {
        const comp_t *c = &j->c[ci];
        const uint16_t *tdc = F->dc[c->dct], *tac = F->ac[c->act], *tal = F->acl[c->act], *q = j->q[c->tq];
        for (int bi = 0, nb = c->h * c->v; bi < nb; bi++) {
            FILL();
            uint16_t e = tdc[acc >> 23];
            int s, l;
            if (e) { l = e >> 8; s = e & 255; }
            else s = long_code(&j->dc[c->dct], acc, &l);
            acc <<= l; cnt -= l;
            int diff = 0;
            if (s) {
                if (s > 16) s = 16;
                FILL();
                int v = (int)(acc >> (32 - s));
                acc <<= s; cnt -= s;
                diff = extend(v, s);
            }
            x->pred[ci] += diff;
            int16_t *coef = x->coef;
            memset(coef, 0, sizeof x->coef);
            coef[0] = (int16_t)(x->pred[ci] * q[0]);
            bool ac = false;
            int k = 1;
            while (k <= kmax) {   // the places this size uses
                FILL();
                uint16_t t = tal[acc >> 23];
                int sym;
                if (t) { l = t >> 8; sym = t & 255; }
                else sym = long_code(&j->ac[c->act], acc, &l);
                acc <<= l; cnt -= l;
                int r = sym >> 4, sz = sym & 15;
                if (!sz) { if (r == 15) { k += 16; continue; } k = 64; break; }
                k += r;
                if (k > 63) { k = 64; break; }
                FILL();
                int v = extend((int)(acc >> (32 - sz)), sz);
                acc <<= sz; cnt -= sz;
                int nat = ZZ[k];
                if ((nat & 7) < n && (nat >> 3) < n) { coef[nat] = (int16_t)(v * q[nat]); ac = true; }
                k++;
            }
            while (k < 64) {   // the rest is only stepped over
                FILL();
                uint32_t a = tac[acc >> 23];
                if (a) {
                    int t = (int)(a & 31);
                    acc <<= t; cnt -= t;
                    if (a & SK_EOB) break;
                    k += (int)(a >> 5) & 31;
                } else {
                    int sym = long_code(&j->ac[c->act], acc, &l);
                    acc <<= l; cnt -= l;
                    int r = sym >> 4, sz = sym & 15;
                    if (sz) { FILL(); acc <<= sz; cnt -= sz; k += r + 1; }
                    else if (r == 15) k += 16;
                    else break;
                }
            }
            uint8_t *o = x->blk[ci][bi];
            if (!ac) {   // only the first value: the whole block is one level
                int pv = (int)lrintf(coef[0] * 0.125f) + 128;
                memset(o, pv < 0 ? 0 : pv > 255 ? 255 : pv, (size_t)n * n);
            } else if (n == 8) idct8_fast(coef, o);
            else idct_n(coef, n, o);
        }
    }
    j->acc = acc; j->cnt = cnt; j->bp = (int)(p - buf); j->eod = eod; j->marker = marker;
}

// Reads one MCU, and when it is in the wanted part turns it into pixels.
static void do_mcu(ctx_t *x, int mx, int my, int mcu) {
    jf_t *j = x->j;
    int n = x->n;
    if (j->ri && mcu && mcu % j->ri == 0) { restart_sync(j); x->pred[0] = x->pred[1] = x->pred[2] = 0; }
    bool inside = mx >= x->mx0 && mx <= x->mx1 && my >= x->my0;
    bool quick = x->F != NULL;
    if (quick) {
        if (j->bn - j->bp < GUARD && !j->at_eof) fill_more(j);
        if (!inside || n == 1) mcu_fast(x, inside); else mcu_window(x);
    }
    for (int ci = 0; ci < j->nc && !quick; ci++) {
        comp_t *c = &j->c[ci];
        const huff_t *td = &j->dc[c->dct], *ta = &j->ac[c->act];
        for (int bi = 0; bi < c->h * c->v; bi++) {
            int s = huff_decode(j, td);
            int diff = s ? extend(get_bits(j, s), s) : 0;
            x->pred[ci] += diff;
            if (!inside || n == 1) {   // the rest of this block is only skipped
                int k = 1;
                while (k < 64) {
                    int sym = huff_decode(j, ta);
                    int r = sym >> 4, sz = sym & 15;
                    if (!sz) { if (r == 15) { k += 16; continue; } break; }
                    k += r + 1;
                    skip_bits(j, sz);
                }
                if (inside) { int p = ((x->pred[ci] * j->q[c->tq][0] + 4) >> 3) + 128; x->blk[ci][bi][0] = (uint8_t)(p < 0 ? 0 : p > 255 ? 255 : p); }
                continue;
            }
            memset(x->coef, 0, sizeof x->coef);
            x->coef[0] = (int16_t)(x->pred[ci] * j->q[c->tq][0]);
            int k = 1;
            while (k < 64) {
                int sym = huff_decode(j, ta);
                int r = sym >> 4, sz = sym & 15;
                if (!sz) { if (r == 15) { k += 16; continue; } break; }
                k += r;
                if (k > 63) break;
                int v = extend(get_bits(j, sz), sz);
                int nat = ZZ[k];
                if ((nat & 7) < n && (nat >> 3) < n) x->coef[nat] = (int16_t)(v * j->q[c->tq][nat]);   // only the low frequencies are used
                k++;
            }
            idct_n(x->coef, n, x->blk[ci][bi]);
        }
    }
    if (!inside) return;
    if (n == 1 && (j->nc == 1 || (j->c[1].h == 1 && j->c[1].v == 1 && j->c[2].h == 1 && j->c[2].v == 1))) {   // one eighth: the chroma is one value for the whole MCU
        int crr = 0, cgg = 0, cbb = 0;
        if (j->nc == 3) {
            int Cb = (int)x->blk[1][0][0] - 128, Cr = (int)x->blk[2][0][0] - 128;
            crr = (91881 * Cr) >> 16; cgg = (22554 * Cb + 46802 * Cr) >> 16; cbb = (116130 * Cb) >> 16;
        }
        for (int py = 0; py < x->moh; py++) {
            int oy = my * x->moh + py - x->y0d;
            if (oy < 0 || oy >= x->oh || my * x->mh + py * x->den >= j->h) continue;
            for (int px = 0; px < x->mow; px++) {
                int ox = mx * x->mow + px - x->x0d;
                if (ox < 0 || ox >= x->ow || mx * x->mw + px * x->den >= j->w) continue;
                int Y = x->blk[0][py * j->c[0].h + px][0];
                if (j->nc == 1) store_px(x, (size_t)oy * x->ow + ox, Y, Y, Y); else store_px(x, (size_t)oy * x->ow + ox, Y + crr, Y - cgg, Y + cbb);
            }
        }
        return;
    }
    for (int py = 0; py < x->moh; py++) for (int px = 0; px < x->mow; px++) {   // one pixel for each sample of the shrunk blocks
        int ox = mx * x->mow + px - x->x0 / x->den, oy = my * x->moh + py - x->y0 / x->den;
        if (ox < 0 || oy < 0 || ox >= x->ow || oy >= x->oh || mx * x->mw + px * x->den >= j->w || my * x->mh + py * x->den >= j->h) continue;
        int yb = (py / n) * j->c[0].h + (px / n);
        int Y = x->blk[0][yb][(py % n) * n + (px % n)];
        int r, g, b;
        if (j->nc == 1) r = g = b = Y;
        else {
            int csx = px * j->c[1].h / j->hmax, csy = py * j->c[1].v / j->vmax;
            int cbi = (csy / n) * j->c[1].h + (csx / n), cri = (csy / n) * j->c[2].h + (csx / n);
            int Cb = (int)x->blk[1][cbi][(csy % n) * n + (csx % n)] - 128, Cr = (int)x->blk[2][cri][(csy % n) * n + (csx % n)] - 128;
            r = Y + ((91881 * Cr) >> 16); g = Y - ((22554 * Cb + 46802 * Cr) >> 16); b = Y + ((116130 * Cb) >> 16);
        }
        store_px(x, (size_t)oy * x->ow + ox, r, g, b);
    }
}

static volatile int cancel_flag;   // set when the program is leaving, so decoding for later stops at the next row
void jf_cancel(bool on) { cancel_flag = on; }
static volatile int *fg_flag;
void jf_set_fg_flag(volatile int *flag) { fg_flag = flag; }
#define STOP(x) (cancel_flag || ((x)->stop && *(x)->stop))
static char fail_why[80] = "";
const char *jf_last_fail(void) { return fail_why; }
static bool jf_region_locked(jf_t *j, int den, int x0, int y0, int rw, int rh, uint16_t *out, uint8_t *out8, volatile int *stop) {
    if (!cos_ready) cos_init();
    fail_why[0] = 0;
    if (den != 1 && den != 2 && den != 4 && den != 8) { snprintf(fail_why, sizeof fail_why, "bad size step %d", den); return false; }
    ctx_t *x = heap_caps_calloc(1, sizeof *x, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!x) x = heap_caps_calloc(1, sizeof *x, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!x) { snprintf(fail_why, sizeof fail_why, "no memory for decoder state"); return false; }
    fast_t *F = heap_caps_malloc(sizeof *F, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);   // without room for it the slower way is used
    if (F) fast_build(F, j);
    x->F = F;
    x->stop = stop;
    x->j = j; x->den = den; x->n = 8 / den; x->mw = 8 * j->hmax; x->mh = 8 * j->vmax; x->mow = x->mw / den; x->moh = x->mh / den;
    x->ow = rw / den; x->oh = rh / den; x->x0 = x0; x->y0 = y0; x->out = out; x->out8 = out8; x->x0d = x0 / den; x->y0d = y0 / den;
    x->mx0 = x0 / x->mw; x->mx1 = (x0 + rw - 1) / x->mw; x->my0 = y0 / x->mh;
    int my1 = (y0 + rh - 1) / x->mh;
    if (x->mx1 >= j->mcux) x->mx1 = j->mcux - 1;
    if (my1 >= j->mcuy) my1 = j->mcuy - 1;
    memset(out8 ? (void *)out8 : (void *)out, 0, (size_t)x->ow * x->oh * (out8 ? 3 : 2));
    j->f = fopen(j->path, "rb");
    if (!j->f) { snprintf(fail_why, sizeof fail_why, "card file did not open, errno %d", errno); free(F); free(x); return false; }
    j->buf = heap_caps_malloc(JBUF, MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!j->buf) j->buf = heap_caps_malloc(JBUF, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!j->buf) { snprintf(fail_why, sizeof fail_why, "no memory for the read buffer"); fclose(j->f); j->f = NULL; free(F); free(x); return false; }
    j->io_us = 0;
    setvbuf(j->f, NULL, _IONBF, 0);   // it has its own buffer
    // the index is made on a pass that starts at the beginning and reaches every MCU
    bool whole = x->mx0 == 0 && x->mx1 == j->mcux - 1 && my1 == j->mcuy - 1 && x->my0 == 0;
    if (whole && !j->ck) {
        j->ck = heap_caps_calloc((size_t)j->mcuy * j->ckcols, sizeof(ck_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        j->ck_set = heap_caps_calloc((size_t)j->mcuy * j->ckcols, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!j->ck || !j->ck_set) { free(j->ck); free(j->ck_set); j->ck = NULL; j->ck_set = NULL; }
    }
    bool use_index = j->indexed;
    bool ok = true;
    if (use_index) {
        for (int my = x->my0; my <= my1 && ok; my++) {   // for each row, jump to the closest saved place left of the wanted part
            int cc = x->mx0 / CK_STEP;
            if (!ck_load(j, my, cc, x->pred)) { use_index = false; break; }
            int mx = cc * CK_STEP;
            if (STOP(x)) { ok = false; snprintf(fail_why, sizeof fail_why, "stopped for the picture on screen"); break; }
            for (; mx <= x->mx1; mx++) do_mcu(x, mx, my, my * j->mcux + mx);
        }
    }
    if (!use_index) {
        fseek(j->f, j->data_off, SEEK_SET);
        j->bn = j->bp = 0; j->buf_off = j->data_off; j->acc = 0; j->cnt = 0; j->eod = false; j->marker = 0; j->at_eof = false;
        x->pred[0] = x->pred[1] = x->pred[2] = 0;
        int mcu = 0;
        for (int my = 0; my <= my1 && ok; my++) for (int mx = 0; mx < j->mcux; mx++, mcu++) {
            if (STOP(x)) { ok = false; snprintf(fail_why, sizeof fail_why, "stopped for the picture on screen"); break; }
            if (whole && j->ck && mx % CK_STEP == 0) ck_save(j, my, mx, x->pred);
            do_mcu(x, mx, my, mcu);
        }
        if (ok && whole && j->ck) j->indexed = true;
    }
    fclose(j->f); j->f = NULL;
    free(j->buf); j->buf = NULL;
    free(F);
    free(x);
    return ok;
}
int jf_io_ms(const jf_t *j) { return (int)(j->io_us / 1000); }
// The decoder keeps its buffer and file in the one structure, so two tasks must not use it at the same moment.
bool jf_region(jf_t *j, int den, int x0, int y0, int rw, int rh, uint16_t *out) {
    while (__atomic_exchange_n(&j->busy, 1, __ATOMIC_ACQUIRE)) JF_PAUSE();
    bool ok = jf_region_locked(j, den, x0, y0, rw, rh, out, NULL, NULL);
    __atomic_store_n(&j->busy, 0, __ATOMIC_RELEASE);
    return ok;
}
// The same with a flag that stops it at the next row, for work the person must never wait for.
bool jf_region_bg(jf_t *j, int den, int x0, int y0, int rw, int rh, uint16_t *out) { return jf_region_stop(j, den, x0, y0, rw, rh, out, fg_flag); }   // for another picture: stops when the picture on screen needs a decoder
//
bool jf_region_stop(jf_t *j, int den, int x0, int y0, int rw, int rh, uint16_t *out, volatile int *stop) {
    while (__atomic_exchange_n(&j->busy, 1, __ATOMIC_ACQUIRE)) { if (stop && *stop) return false; JF_PAUSE(); }
    bool ok = jf_region_locked(j, den, x0, y0, rw, rh, out, NULL, stop);
    __atomic_store_n(&j->busy, 0, __ATOMIC_RELEASE);
    return ok;
}
bool jf_region_rgb(jf_t *j, int den, int x0, int y0, int rw, int rh, uint8_t *out) {   // the same with 24 bit pixels, three bytes each
    while (__atomic_exchange_n(&j->busy, 1, __ATOMIC_ACQUIRE)) JF_PAUSE();
    bool ok = jf_region_locked(j, den, x0, y0, rw, rh, NULL, out, NULL);
    __atomic_store_n(&j->busy, 0, __ATOMIC_RELEASE);
    return ok;
}

// The index can be kept elsewhere, for a later visit to the same picture.
size_t jf_index_count(const jf_t *j) { return (size_t)j->mcuy * j->ckcols; }
size_t jf_index_ck_size(void) { return sizeof(ck_t); }
bool jf_index_export(const jf_t *j, void *ck, uint8_t *set) {
    if (!j->indexed || !j->ck || !j->ck_set) return false;
    memcpy(ck, j->ck, jf_index_count(j) * sizeof(ck_t));
    memcpy(set, j->ck_set, jf_index_count(j));
    return true;
}
bool jf_index_import(jf_t *j, const void *ck, const uint8_t *set) {
    size_t n = jf_index_count(j);
    if (!j->ck) j->ck = heap_caps_calloc(n, sizeof(ck_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!j->ck_set) j->ck_set = heap_caps_calloc(n, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!j->ck || !j->ck_set) return false;
    memcpy(j->ck, ck, n * sizeof(ck_t));
    memcpy(j->ck_set, set, n);
    j->indexed = true;
    return true;
}
