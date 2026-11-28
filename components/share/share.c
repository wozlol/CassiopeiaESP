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
#define ROOT "/sdcard"
static char names[SHARE_MAX][96];
static long sizes[SHARE_MAX];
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
int share_scan(void) { count = 0; scan_dir(ROOT, "", 0); ESP_LOGI(TAG, "%d hearted pictures", count); return count; }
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
