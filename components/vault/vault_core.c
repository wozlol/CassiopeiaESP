// The hidden vault: argon2id turns the password into two keys, the files are XChaCha20 streams that can be read from any place, and the list of
// names lives in one box sealed with a message check. Nothing on the card says what is in it.
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "monocypher.h"
#include "vault.h"
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static SemaphoreHandle_t vmx;
#define VLOCK() do { if (!vmx) vmx = xSemaphoreCreateRecursiveMutex(); xSemaphoreTakeRecursive(vmx, portMAX_DELAY); } while (0)
#define VUNLOCK() xSemaphoreGiveRecursive(vmx)
#define RANDOM(b, n) esp_fill_random(b, n)
static void *big_alloc(size_t n) { void *p = heap_caps_aligned_alloc(8, n, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT); return p ? p : heap_caps_aligned_alloc(8, n, MALLOC_CAP_8BIT); }
#else
#include <fcntl.h>
#include <unistd.h>
static void RANDOM(void *b, size_t n) { int f = open("/dev/urandom", O_RDONLY); if (read(f, b, n) != (ssize_t)n) abort(); close(f); }
static void *big_alloc(size_t n) { return aligned_alloc(8, (n + 7) & ~7u); }
#define ESP_LOGI(t, ...) ((void)0)
#define VLOCK() ((void)0)
#define VUNLOCK() ((void)0)
#endif

#define ARGON_M 4096   // kilobytes of memory
#define ARGON_T 3      // passes
#define MAXREC 6000   // the list is made once at this size, so readers never see it move
typedef struct { char name[120]; uint64_t size; uint8_t id[8]; } rec_t;
static char dir[160] = VAULT_DIR;
static rec_t *recs;
static int nrecs;
static uint8_t kf[32], ki[32];
static bool is_open;
static rec_t *alloc_records(void) {
    rec_t *p = big_alloc(MAXREC * sizeof *p);
    if (p) memset(p, 0, MAXREC * sizeof *p);
    return p;
}
static volatile bool receiving;
void vault_set_dir(const char *d) { snprintf(dir, sizeof dir, "%s", d); }
void vault_set_receiving(bool on) { receiving = on; }
bool vault_receiving(void) { return receiving; }

static void path_of(char *out, size_t cap, const char *leaf) { snprintf(out, cap, "%s/%s", dir, leaf); }
static void hex_id(char *out, const uint8_t id[8]) { for (int i = 0; i < 8; i++) sprintf(out + i * 2, "%02x", id[i]); }
static void file_path(char *out, size_t cap, const uint8_t id[8]) { char h[17]; hex_id(h, id); snprintf(out, cap, "%s/f%s", dir, h); }

bool vault_exists(void) { char p[200]; struct stat st; path_of(p, sizeof p, "h"); return stat(p, &st) == 0; }
bool vault_unlocked(void) { return is_open; }
int vault_count(void) { return is_open ? nrecs : 0; }
const char *vault_name(int i) { return is_open && i >= 0 && i < nrecs ? recs[i].name : ""; }
uint64_t vault_file_size(int i) { return is_open && i >= 0 && i < nrecs ? recs[i].size : 0; }
int vault_find(const char *name) { if (is_open) for (int i = 0; i < nrecs; i++) if (!strcmp(recs[i].name, name)) return i; return -1; }

void vault_lock(void) {
    VLOCK();
    is_open = false;
    crypto_wipe(kf, sizeof kf); crypto_wipe(ki, sizeof ki);
    free(recs); recs = NULL; nrecs = 0;
    VUNLOCK();
}

static bool derive(const char *pw, const uint8_t salt[16], uint32_t m, uint32_t t, uint8_t k1[32], uint8_t k2[32]) {
    uint8_t *work = big_alloc((size_t)m * 1024);
    if (!work) return false;
    uint8_t out[64];
    crypto_argon2_config cfg = {CRYPTO_ARGON2_ID, m, t, 1};
    crypto_argon2_inputs in = {(const uint8_t *)pw, salt, (uint32_t)strlen(pw), 16};
    crypto_argon2(out, 64, work, cfg, in, crypto_argon2_no_extras);
    free(work);
    memcpy(k1, out, 32); memcpy(k2, out + 32, 32);
    crypto_wipe(out, sizeof out);
    return true;
}

// ---- the list of names, sealed
static bool save_index(void) {
    size_t n = 4;
    for (int i = 0; i < nrecs; i++) n += 8 + 8 + 2 + strlen(recs[i].name);
    uint8_t *plain = big_alloc(n);
    if (!plain) return false;
    uint8_t *p = plain;
    uint32_t c = (uint32_t)nrecs;
    memcpy(p, &c, 4); p += 4;
    for (int i = 0; i < nrecs; i++) {
        uint16_t nl = (uint16_t)strlen(recs[i].name);
        memcpy(p, recs[i].id, 8); p += 8;
        memcpy(p, &recs[i].size, 8); p += 8;
        memcpy(p, &nl, 2); p += 2;
        memcpy(p, recs[i].name, nl); p += nl;
    }
    uint8_t *file = big_alloc(24 + 16 + n);
    if (!file) { free(plain); return false; }
    RANDOM(file, 24);
    crypto_aead_lock(file + 40, file + 24, ki, file, NULL, 0, plain, n);
    free(plain);
    char pt[200], pi[200];
    path_of(pt, sizeof pt, "i.t"); path_of(pi, sizeof pi, "i");
    FILE *f = fopen(pt, "wb");
    bool ok = f && fwrite(file, 1, 40 + n, f) == 40 + n;
    if (f) fclose(f);
    free(file);
    if (!ok) { remove(pt); return false; }
    remove(pi);
    return rename(pt, pi) == 0;
}
static bool load_index(void) {
    char pi[200];
    path_of(pi, sizeof pi, "i");
    FILE *f = fopen(pi, "rb");
    if (!f) { free(recs); recs = alloc_records(); nrecs = 0; return recs != NULL; }   // nothing was put in yet
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz < 44) { fclose(f); return false; }
    uint8_t *file = big_alloc((size_t)sz), *plain = big_alloc((size_t)sz);
    bool ok = file && plain && fread(file, 1, (size_t)sz, f) == (size_t)sz;
    fclose(f);
    if (ok) ok = crypto_aead_unlock(plain, file + 24, ki, file, NULL, 0, file + 40, (size_t)sz - 40) == 0;
    free(recs); recs = NULL; nrecs = 0;
    if (ok) {
        const uint8_t *p = plain, *end = plain + (sz - 40);
        uint32_t c;
        memcpy(&c, p, 4); p += 4;
        recs = alloc_records();
        ok = recs != NULL && c <= MAXREC;
        for (uint32_t i = 0; ok && i < c; i++) {
            uint16_t nl;
            if (p + 18 > end) { ok = false; break; }
            memcpy(recs[i].id, p, 8); p += 8;
            memcpy(&recs[i].size, p, 8); p += 8;
            memcpy(&nl, p, 2); p += 2;
            if (p + nl > end || nl >= sizeof recs[i].name) { ok = false; break; }
            memcpy(recs[i].name, p, nl); recs[i].name[nl] = 0; p += nl;
            nrecs++;
        }
    }
    free(file); free(plain);
    return ok;
}

// ---- making, opening
static void wipe_dir(void) {
    DIR *d = opendir(dir);
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char p[300];
        snprintf(p, sizeof p, "%s/%.60s", dir, e->d_name);
        remove(p);
    }
    closedir(d);
}
bool vault_create(const char *pw) {
    vault_lock();
    mkdir(dir, 0777);
    wipe_dir();
    uint8_t salt[16], chk[16];
    RANDOM(salt, 16);
    if (!derive(pw, salt, ARGON_M, ARGON_T, kf, ki)) return false;
    crypto_blake2b_keyed(chk, 16, ki, 32, (const uint8_t *)"check", 5);
    uint8_t hd[44] = {'S', 'V', '1', 0};
    uint32_t m = ARGON_M, t = ARGON_T;
    memcpy(hd + 4, &m, 4); memcpy(hd + 8, &t, 4); memcpy(hd + 12, salt, 16); memcpy(hd + 28, chk, 16);
    char p[200];
    path_of(p, sizeof p, "h");
    FILE *f = fopen(p, "wb");
    bool ok = f && fwrite(hd, 1, sizeof hd, f) == sizeof hd;
    if (f) fclose(f);
    recs = alloc_records();
    is_open = ok && recs != NULL;
    if (is_open) ok = save_index(); else ok = false;
    if (!ok) vault_lock();
    return ok;
}
bool vault_unlock(const char *pw) {
    vault_lock();
    char p[200];
    path_of(p, sizeof p, "h");
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    uint8_t hd[44];
    bool ok = fread(hd, 1, sizeof hd, f) == sizeof hd && !memcmp(hd, "SV1", 4);
    fclose(f);
    if (!ok) return false;
    uint32_t m, t;
    memcpy(&m, hd + 4, 4); memcpy(&t, hd + 8, 4);
    if (m < 64 || m > 65536 || t < 1 || t > 16) return false;
    if (!derive(pw, hd + 12, m, t, kf, ki)) return false;
    uint8_t chk[16];
    crypto_blake2b_keyed(chk, 16, ki, 32, (const uint8_t *)"check", 5);
    if (crypto_verify16(chk, hd + 28) != 0) { vault_lock(); return false; }
    is_open = true;
    if (!load_index()) { vault_lock(); return false; }
    return true;
}

// ---- file streams
struct vf { FILE *f; uint8_t nonce[24]; uint64_t size, pos; int idx; rec_t rec; bool writing; char tmp[230], final_path[220]; };
static void xor_at(const uint8_t nonce[24], uint64_t off, uint8_t *buf, size_t n) {
    uint64_t ctr = off / 64;
    size_t skip = (size_t)(off % 64);
    if (skip) {
        uint8_t tmp[64] = {0};
        size_t take = n < 64 - skip ? n : 64 - skip;
        memcpy(tmp + skip, buf, take);
        crypto_chacha20_x(tmp, tmp, 64, kf, nonce, ctr);
        memcpy(buf, tmp + skip, take);
        buf += take; n -= take; ctr++;
    }
    if (n) crypto_chacha20_x(buf, buf, n, kf, nonce, ctr);
}
vf_t *vault_open(int i) {
    if (!is_open || i < 0 || i >= nrecs) return NULL;
    vf_t *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    char p[220];
    file_path(p, sizeof p, recs[i].id);
    v->f = fopen(p, "rb");
    if (!v->f || fread(v->nonce, 1, 24, v->f) != 24) { if (v->f) fclose(v->f); free(v); return NULL; }
    v->size = recs[i].size; v->idx = i;
    return v;
}
uint64_t vault_size(const vf_t *f) { return f->size; }
ssize_t vault_read(vf_t *f, uint64_t off, void *dst, size_t n) {
    if (off >= f->size) return 0;
    if (n > f->size - off) n = (size_t)(f->size - off);
    if (fseek(f->f, (long)(24 + off), SEEK_SET) != 0) return -1;
    size_t got = fread(dst, 1, n, f->f);
    xor_at(f->nonce, off, dst, got);
    return (ssize_t)got;
}
void vault_close(vf_t *f) { if (!f) return; if (f->f) fclose(f->f); free(f); }

static bool clean_name(const char *in, char *out, size_t cap) {
    while (*in == '/') in++;
    size_t n = strlen(in);
    if (!n || n >= cap || strstr(in, "..") || strchr(in, '\\')) return false;
    strcpy(out, in);
    return true;
}
vf_t *vault_put_begin(const char *name) {
    if (!is_open) return NULL;
    vf_t *v = calloc(1, sizeof *v);
    if (!v) return NULL;
    if (!clean_name(name, v->rec.name, sizeof v->rec.name)) { free(v); return NULL; }
    RANDOM(v->rec.id, 8);
    RANDOM(v->nonce, 24);
    file_path(v->final_path, sizeof v->final_path, v->rec.id);
    snprintf(v->tmp, sizeof v->tmp, "%s.t", v->final_path);
    v->f = fopen(v->tmp, "wb");
    if (!v->f || fwrite(v->nonce, 1, 24, v->f) != 24) { if (v->f) fclose(v->f); free(v); return NULL; }
    v->writing = true;
    return v;
}
bool vault_put_write(vf_t *f, const void *data, size_t n) {
    uint8_t buf[2048];
    const uint8_t *src = data;
    while (n) {
        size_t k = n < sizeof buf ? n : sizeof buf;
        memcpy(buf, src, k);
        xor_at(f->nonce, f->pos, buf, k);
        if (fwrite(buf, 1, k, f->f) != k) return false;
        f->pos += k; src += k; n -= k;
    }
    return true;
}
bool vault_put_end(vf_t *f, bool ok) {
    VLOCK();
    fclose(f->f);
    f->f = NULL;
    if (ok) ok = is_open && rename(f->tmp, f->final_path) == 0;
    if (!ok) { remove(f->tmp); free(f); VUNLOCK(); return false; }
    f->rec.size = f->pos;
    int old = vault_find(f->rec.name);   // the same name again replaces the file
    if (old >= 0) {
        char op[220];
        file_path(op, sizeof op, recs[old].id);
        remove(op);
        recs[old] = f->rec;
    } else {
        if (nrecs >= MAXREC) { remove(f->final_path); free(f); VUNLOCK(); return false; }
        recs[nrecs] = f->rec;
        nrecs++;
    }
    free(f);
    bool saved = save_index();
    VUNLOCK();
    return saved;
}
static bool vault_remove_locked(int i);
bool vault_remove(int i) {
    VLOCK();
    bool done = vault_remove_locked(i);
    VUNLOCK();
    return done;
}
static bool vault_remove_locked(int i) {
    if (!is_open || i < 0 || i >= nrecs) return false;
    char p[220];
    file_path(p, sizeof p, recs[i].id);
    remove(p);
    memmove(&recs[i], &recs[i + 1], (size_t)(nrecs - i - 1) * sizeof *recs);
    nrecs--;
    return save_index();
}
