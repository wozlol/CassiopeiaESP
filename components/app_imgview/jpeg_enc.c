#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "jpeg_enc.h"
#include "jpeg_tables.h"

static const uint8_t ZZ[64] = {0,1,8,16,9,2,3,10,17,24,32,25,18,11,4,5,12,19,26,33,40,48,41,34,27,20,13,6,7,14,21,28,35,42,49,56,57,50,43,36,29,22,15,23,30,37,44,51,58,59,52,45,38,31,39,46,53,60,61,54,47,55,62,63};

typedef struct { uint16_t code[256]; uint8_t len[256]; } hc_t;
struct jenc {
    int w, h, mw, mh, y_done;   // the padded size in MCUs, rows taken so far
    jenc_sink_t sink; void *ctx;
    uint8_t qy[64], qc[64];     // in zigzag order
    float rqy[64], rqc[64];     // 1 over the table, natural order
    hc_t dcl, dcc, acl, acc;
    uint32_t acc_bits; int nbits;
    int pred[3];
    uint8_t out[1024]; int on;
    bool fail;
    uint8_t *band;              // 16 rows of the padded width, RGB
    int band_rows;
    float cs[8][8];
};

static void flush(jenc_t *e) { if (e->on && !e->fail && e->sink(e->ctx, e->out, (size_t)e->on)) e->fail = true; e->on = 0; }
static void put_byte(jenc_t *e, uint8_t b) { if (e->on == (int)sizeof e->out) flush(e); e->out[e->on++] = b; }
static void put_bits(jenc_t *e, uint32_t code, int n) {
    e->acc_bits = (e->acc_bits << n) | (code & ((1u << n) - 1));
    e->nbits += n;
    while (e->nbits >= 8) {
        uint8_t b = (uint8_t)(e->acc_bits >> (e->nbits - 8));
        put_byte(e, b);
        if (b == 0xFF) put_byte(e, 0);
        e->nbits -= 8;
    }
}
static void put_marker_seg(jenc_t *e, uint8_t m, const uint8_t *d, int n) {
    put_byte(e, 0xFF); put_byte(e, m); put_byte(e, (uint8_t)((n + 2) >> 8)); put_byte(e, (uint8_t)(n + 2));
    for (int i = 0; i < n; i++) put_byte(e, d[i]);
}
static void build_hc(hc_t *t, const uint8_t *bits, const uint8_t *vals) {
    int code = 0, k = 0;
    memset(t, 0, sizeof *t);
    for (int l = 1; l <= 16; l++) {
        for (int i = 0; i < bits[l - 1]; i++, k++) { t->code[vals[k]] = (uint16_t)code++; t->len[vals[k]] = (uint8_t)l; }
        code <<= 1;
    }
}
static void scale_q(uint8_t *dst, const uint8_t *base, int quality) {
    int s = quality < 50 ? 5000 / quality : 200 - quality * 2;
    for (int i = 0; i < 64; i++) { int v = (base[i] * s + 50) / 100; dst[i] = (uint8_t)(v < 1 ? 1 : v > 255 ? 255 : v); }
}

jenc_t *jenc_new(int w, int h, int quality, jenc_sink_t sink, void *ctx, const uint8_t *exif, size_t exif_len) {
    jenc_t *e = calloc(1, sizeof *e);
    if (!e) return NULL;
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    e->w = w; e->h = h; e->sink = sink; e->ctx = ctx;
    e->mw = (w + 15) / 16; e->mh = (h + 15) / 16;
    e->band = malloc((size_t)e->mw * 16 * 16 * 3);
    if (!e->band) { free(e); return NULL; }
    scale_q(e->qy, JQ0, quality); scale_q(e->qc, JQ1, quality);
    for (int i = 0; i < 64; i++) { e->rqy[ZZ[i]] = 1.0f / e->qy[i]; e->rqc[ZZ[i]] = 1.0f / e->qc[i]; }
    build_hc(&e->dcl, JDCL_BITS, JDCL_VALS); build_hc(&e->dcc, JDCC_BITS, JDCC_VALS);
    build_hc(&e->acl, JACL_BITS, JACL_VALS); build_hc(&e->acc, JACC_BITS, JACC_VALS);
    for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) e->cs[u][x] = (float)((u == 0 ? sqrt(0.125) : 0.5) * cos((2 * x + 1) * u * 3.14159265358979 / 16.0));
    put_byte(e, 0xFF); put_byte(e, 0xD8);
    if (exif && exif_len > 4 && exif_len < 65536) for (size_t i = 0; i < exif_len; i++) put_byte(e, exif[i]);
    uint8_t seg[200];
    seg[0] = 0; memcpy(seg + 1, e->qy, 64); put_marker_seg(e, 0xDB, seg, 65);
    seg[0] = 1; memcpy(seg + 1, e->qc, 64); put_marker_seg(e, 0xDB, seg, 65);
    uint8_t sof[15] = {8, (uint8_t)(h >> 8), (uint8_t)h, (uint8_t)(w >> 8), (uint8_t)w, 3, 1, 0x22, 0, 2, 0x11, 1, 3, 0x11, 1};
    put_marker_seg(e, 0xC0, sof, 15);
    static const struct { uint8_t id; const uint8_t *bits, *vals; int nv; } DHT[4] = {
        {0x00, JDCL_BITS, JDCL_VALS, sizeof JDCL_VALS}, {0x10, JACL_BITS, JACL_VALS, sizeof JACL_VALS},
        {0x01, JDCC_BITS, JDCC_VALS, sizeof JDCC_VALS}, {0x11, JACC_BITS, JACC_VALS, sizeof JACC_VALS}};
    for (int i = 0; i < 4; i++) {
        seg[0] = DHT[i].id; memcpy(seg + 1, DHT[i].bits, 16); memcpy(seg + 17, DHT[i].vals, (size_t)DHT[i].nv);
        put_marker_seg(e, 0xC4, seg, 17 + DHT[i].nv);
    }
    uint8_t sos[10] = {3, 1, 0x00, 2, 0x11, 3, 0x11, 0, 63, 0};
    put_marker_seg(e, 0xDA, sos, 10);
    return e;
}

static void fdct_quant(jenc_t *e, float *blk, const float *rq, int *zz) {   // blk: 64 level shifted samples, in and out
    float t[64];
    for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) { float s = 0; for (int x = 0; x < 8; x++) s += e->cs[u][x] * blk[y * 8 + x]; t[y * 8 + u] = s; }
    for (int u = 0; u < 8; u++) for (int v = 0; v < 8; v++) { float s = 0; for (int y = 0; y < 8; y++) s += e->cs[v][y] * t[y * 8 + u]; blk[v * 8 + u] = s; }
    for (int i = 0; i < 64; i++) { float q = blk[ZZ[i]] * rq[ZZ[i]]; zz[i] = (int)lrintf(q); }
}
static int nbits_of(int v) { int a = v < 0 ? -v : v, n = 0; while (a) { n++; a >>= 1; } return n; }
static void emit_block(jenc_t *e, const int *zz, int comp, const hc_t *dc, const hc_t *ac) {
    int diff = zz[0] - e->pred[comp];
    e->pred[comp] = zz[0];
    int n = nbits_of(diff);
    put_bits(e, dc->code[n], dc->len[n]);
    if (n) put_bits(e, (uint32_t)(diff < 0 ? diff - 1 : diff), n);
    int run = 0;
    for (int i = 1; i < 64; i++) {
        if (zz[i] == 0) { run++; continue; }
        while (run > 15) { put_bits(e, ac->code[0xF0], ac->len[0xF0]); run -= 16; }
        int s = nbits_of(zz[i]);
        put_bits(e, ac->code[(run << 4) | s], ac->len[(run << 4) | s]);
        put_bits(e, (uint32_t)(zz[i] < 0 ? zz[i] - 1 : zz[i]), s);
        run = 0;
    }
    if (run) put_bits(e, ac->code[0], ac->len[0]);
}
static void encode_band(jenc_t *e) {   // the 16 rows held in band, the width padded to whole MCUs
    int stride = e->mw * 16;
    for (int mx = 0; mx < e->mw; mx++) {
        float Y[4][64], cb[64], cr[64];
        for (int by = 0; by < 2; by++) for (int bx = 0; bx < 2; bx++) for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
            const uint8_t *p = e->band + ((size_t)(by * 8 + y) * stride + mx * 16 + bx * 8 + x) * 3;
            Y[by * 2 + bx][y * 8 + x] = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2] - 128.0f;
        }
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
            float sb = 0, sr = 0;
            for (int dy = 0; dy < 2; dy++) for (int dx = 0; dx < 2; dx++) {
                const uint8_t *p = e->band + ((size_t)(y * 2 + dy) * stride + mx * 16 + x * 2 + dx) * 3;
                sb += -0.168736f * p[0] - 0.331264f * p[1] + 0.5f * p[2];
                sr += 0.5f * p[0] - 0.418688f * p[1] - 0.081312f * p[2];
            }
            cb[y * 8 + x] = sb * 0.25f; cr[y * 8 + x] = sr * 0.25f;
        }
        int zz[64];
        for (int b = 0; b < 4; b++) { fdct_quant(e, Y[b], e->rqy, zz); emit_block(e, zz, 0, &e->dcl, &e->acl); }
        fdct_quant(e, cb, e->rqc, zz); emit_block(e, zz, 1, &e->dcc, &e->acc);
        fdct_quant(e, cr, e->rqc, zz); emit_block(e, zz, 2, &e->dcc, &e->acc);
    }
}
bool jenc_rows(jenc_t *e, const uint8_t *rgb, int rows) {
    int stride = e->mw * 16;
    for (int r = 0; r < rows && !e->fail; r++) {
        uint8_t *dst = e->band + (size_t)e->band_rows * stride * 3;
        memcpy(dst, rgb + (size_t)r * e->w * 3, (size_t)e->w * 3);
        for (int x = e->w; x < stride; x++) memcpy(dst + (size_t)x * 3, dst + (size_t)(e->w - 1) * 3, 3);   // the edge is repeated
        e->y_done++;
        if (++e->band_rows == 16) { encode_band(e); e->band_rows = 0; }
    }
    return !e->fail;
}
bool jenc_finish(jenc_t *e) {
    if (e->band_rows) {   // the last rows: the bottom row is repeated to fill the band
        int stride = e->mw * 16;
        while (e->band_rows < 16) { memcpy(e->band + (size_t)e->band_rows * stride * 3, e->band + (size_t)(e->band_rows - 1) * stride * 3, (size_t)stride * 3); e->band_rows++; }
        encode_band(e);
    }
    if (e->nbits) put_bits(e, 0x7F, 8 - e->nbits);
    put_byte(e, 0xFF); put_byte(e, 0xD9);
    flush(e);
    bool ok = !e->fail;
    free(e->band); free(e);
    return ok;
}
