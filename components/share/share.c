#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "jpeg_enc.h"
#include "jpeg_fast.h"
#include "share.h"

static const char *TAG = "share";
#ifndef ROOT
#define ROOT "/sdcard"
#endif
// The list lives in the extra RAM and is made the first time sharing scans, about 40 KB that the fast internal RAM keeps free the rest of the time.
static char (*names)[96];
static long *sizes;
static int count;
static volatile bool active;
bool share_active(void) { return active; }
void share_set_active(bool on) { active = on; }

static void scan_dir(const char *dir, const char *rel, int depth) {
    // the buffers are on the heap, this goes several folders deep and runs in a task with a small stack
    struct { char p[300], sub[300], subrel[96], line[128]; } *b = malloc(sizeof *b);
    if (!b) return;
    snprintf(b->p, sizeof b->p, "%.250s/hearts.txt", dir);
    FILE *f = fopen(b->p, "r");
    if (f) {
        while (fgets(b->line, sizeof b->line, f) && count < SHARE_MAX) {
            size_t n = strlen(b->line);
            while (n && (b->line[n - 1] == '\n' || b->line[n - 1] == '\r' || b->line[n - 1] == ' ')) b->line[--n] = 0;
            if (!n) continue;
            struct stat st;
            snprintf(b->p, sizeof b->p, "%.200s/%.90s", dir, b->line);
            if (stat(b->p, &st) != 0 || S_ISDIR(st.st_mode)) continue;
            snprintf(names[count], sizeof names[count], "%s%s%.60s", rel, rel[0] ? "/" : "", b->line);
            sizes[count++] = (long)st.st_size;
        }
        fclose(f);
    }
    DIR *d = depth < 5 ? opendir(dir) : NULL;
    struct dirent *e;
    while (d && (e = readdir(d)) && count < SHARE_MAX) {
        if (e->d_name[0] == '.' || strlen(e->d_name) > 60 || e->d_type != DT_DIR) continue;
        snprintf(b->sub, sizeof b->sub, "%.200s/%.60s", dir, e->d_name);
        snprintf(b->subrel, sizeof b->subrel, "%.30s%s%.60s", rel, rel[0] ? "/" : "", e->d_name);
        scan_dir(b->sub, b->subrel, depth + 1);
    }
    if (d) closedir(d);
    free(b);
}
int share_scan(void) {
    count = 0;
    if (!names) names = heap_caps_calloc(SHARE_MAX, sizeof *names, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!sizes) sizes = heap_caps_calloc(SHARE_MAX, sizeof *sizes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!names || !sizes) { ESP_LOGE(TAG, "no memory for the picture list"); return 0; }
    scan_dir(ROOT, "", 0); ESP_LOGI(TAG, "%d hearted pictures", count); return count; }
const char *share_name(int i) { return i >= 0 && i < count ? names[i] : ""; }
long share_size(int i) { return i >= 0 && i < count ? sizes[i] : 0; }
int share_find(const char *rel) { for (int i = 0; i < count; i++) if (!strcmp(names[i], rel)) return i; return -1; }

static bool send_file(const char *path, int (*send)(void *, const uint8_t *, size_t), void *ctx) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t *buf = heap_caps_malloc(16384, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    bool ok = buf != NULL;
    size_t n;
    while (ok && (n = fread(buf, 1, 16384, f)) > 0) ok = send(ctx, buf, n) == 0;
    free(buf);
    fclose(f);
    return ok;
}

// The Exif block of the original, so a turned picture stays turned.
static size_t read_exif(const char *path, uint8_t **out) {
    *out = NULL;
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    uint8_t *h = malloc(65536 + 8);
    size_t n = h ? fread(h, 1, 65536 + 8, f) : 0;
    fclose(f);
    size_t got = 0;
    for (size_t i = 2; i + 10 < n && h[0] == 0xFF && h[1] == 0xD8;) {
        if (h[i] != 0xFF) break;
        uint8_t m = h[i + 1];
        size_t len = ((size_t)h[i + 2] << 8) | h[i + 3];
        if (m == 0xE1 && len > 8 && i + 2 + len <= n && !memcmp(h + i + 4, "Exif", 4)) { *out = malloc(len + 2); if (*out) { memcpy(*out, h + i, len + 2); got = len + 2; } break; }
        if (m == 0xDA) break;
        i += 2 + len;
    }
    free(h);
    return got;
}

bool share_stream(int i, int mode, int (*send)(void *, const uint8_t *, size_t), void *ctx) {
    if (i < 0 || i >= count) return false;
    char path[300];
    snprintf(path, sizeof path, ROOT "/%s", names[i]);
    if (mode <= 0) return send_file(path, send, ctx);
    int den = mode == 1 ? 2 : 4, w = 0, h = 0;
    jf_t *j = jf_open_path(path, &w, &h);
    if (!j) return send_file(path, send, ctx);   // not a plain baseline JPEG, it goes as it is
    int64_t t0 = 0;
    (void)t0;
    int rw = (w / den) * den, rh = (h / den) * den, ow = rw / den;
    bool ok = false;
    int w8 = (w / 8) * 8, h8 = (h / 8) * 8;
    uint16_t *ov = heap_caps_malloc((size_t)(w8 / 8) * (h8 / 8) * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    int band_src = 32 * den;   // 32 rows of the new picture at a time
    uint8_t *band = heap_caps_malloc((size_t)ow * 32 * 3, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    uint8_t *exif = NULL;
    size_t exif_n = read_exif(path, &exif);
    jenc_t *e = NULL;
    if (ov && band && jf_region(j, 8, 0, 0, w8, h8, ov)) {   // this pass makes the index, so each band is found without reading from the start
        e = jenc_new(ow, rh / den, 92, send, ctx, exif, exif_n);
        ok = e != NULL;
        for (int y = 0; ok && y < rh; y += band_src) {
            int hs = rh - y < band_src ? rh - y : band_src;
            ok = jf_region_rgb(j, den, 0, y, rw, hs, band) && jenc_rows(e, band, hs / den);
        }
        if (e) ok = jenc_finish(e) && ok;
    }
    free(ov); free(band); free(exif);
    jf_close(j);
    return ok;
}

// ---- all of them as one zip file, stored without compression, written as it goes so nothing is held in memory
static uint32_t crc_tab[256];
static uint32_t crc_upd(uint32_t crc, const uint8_t *d, size_t n) {
    if (!crc_tab[1]) for (uint32_t i = 0; i < 256; i++) { uint32_t c = i; for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1; crc_tab[i] = c; }
    crc = ~crc;
    while (n--) crc = crc_tab[(crc ^ *d++) & 0xFF] ^ (crc >> 8);
    return ~crc;
}
typedef struct { int (*send)(void *, const uint8_t *, size_t); void *ctx; uint32_t crc; uint32_t n; } zs_t;
static int zsink(void *c, const uint8_t *d, size_t n) { zs_t *z = c; z->crc = crc_upd(z->crc, d, n); z->n += (uint32_t)n; return z->send(z->ctx, d, n); }
static void p16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void p32(uint8_t *p, uint32_t v) { p16(p, v); p16(p + 2, v >> 16); }
typedef struct { char name[64]; uint32_t crc, size, off; } zent_t;
bool share_zip(int mode, int (*send)(void *, const uint8_t *, size_t), void *ctx) {
    int n = share_scan();
    zent_t *z = calloc((size_t)(n ? n : 1), sizeof *z);
    if (!z) return false;
    uint32_t off = 0;
    bool ok = true;
    int made = 0;
    for (int i = 0; i < n && ok; i++) {
        const char *base = strrchr(names[i], '/');
        base = base ? base + 1 : names[i];
        snprintf(z[made].name, sizeof z[made].name, "%.60s", base);
        for (int k = 0, dup = 1; k < made; k++) if (!strcmp(z[k].name, z[made].name)) {   // the same name from another folder gets a number
            char t[64], *dot = strrchr(base, '.');
            snprintf(t, sizeof t, "%.*s_%d%s", dot ? (int)(dot - base) : (int)strlen(base), base, ++dup, dot ? dot : "");
            snprintf(z[made].name, sizeof z[made].name, "%.60s", t);
            k = -1;
        }
        size_t nl = strlen(z[made].name);
        uint8_t h[30 + 64] = {0x50, 0x4B, 0x03, 0x04};
        p16(h + 4, 20); p16(h + 6, 0x0808); p16(h + 8, 0); p16(h + 10, 0); p16(h + 12, 0x21);   // version, sizes follow the data, UTF-8 names, stored, 1980-01-01
        p16(h + 26, (uint32_t)nl); p16(h + 28, 0);
        memcpy(h + 30, z[made].name, nl);
        z[made].off = off;
        ok = send(ctx, h, 30 + nl) == 0;
        zs_t zs = {send, ctx, 0, 0};
        if (ok) ok = share_stream(i, mode, zsink, &zs);
        uint8_t d[16] = {0x50, 0x4B, 0x07, 0x08};
        p32(d + 4, zs.crc); p32(d + 8, zs.n); p32(d + 12, zs.n);
        if (ok) ok = send(ctx, d, 16) == 0;
        z[made].crc = zs.crc; z[made].size = zs.n;
        off += (uint32_t)(30 + nl) + zs.n + 16;
        made++;
    }
    uint32_t cd = off;
    for (int i = 0; i < made && ok; i++) {
        size_t nl = strlen(z[i].name);
        uint8_t c[46 + 64] = {0x50, 0x4B, 0x01, 0x02};
        p16(c + 4, 20); p16(c + 6, 20); p16(c + 8, 0x0808); p16(c + 10, 0); p16(c + 12, 0); p16(c + 14, 0x21);
        p32(c + 16, z[i].crc); p32(c + 20, z[i].size); p32(c + 24, z[i].size); p16(c + 28, (uint32_t)nl);
        p32(c + 42, z[i].off);
        memcpy(c + 46, z[i].name, nl);
        ok = send(ctx, c, 46 + nl) == 0;
        off += (uint32_t)(46 + nl);
    }
    if (ok) {
        uint8_t e[22] = {0x50, 0x4B, 0x05, 0x06};
        p16(e + 8, (uint32_t)made); p16(e + 10, (uint32_t)made); p32(e + 12, off - cd); p32(e + 16, cd);
        ok = send(ctx, e, 22) == 0;
    }
    free(z);
    return ok;
}
