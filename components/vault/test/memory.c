#include <assert.h>
#include <stdlib.h>
#include <stdint.h>
#include <errno.h>
static struct { void *p; size_t n; } blocks[10000];
static size_t used, peak, limit = 8 * 1024 * 1024;
void *vault_test_alloc(size_t n) {
    if (n > limit || used > limit - n) { errno = ENOMEM; return NULL; }
    void *p = aligned_alloc(8, (n + 7) & ~(size_t)7);
    if (!p) return NULL;
    for (int i = 0; i < 10000; i++) if (!blocks[i].p) {
        blocks[i].p = p; blocks[i].n = n; used += n;
        if (used > peak) peak = used;
        return p;
    }
    abort();
}
void vault_test_free(void *p) {
    if (!p) return;
    for (int i = 0; i < 10000; i++) if (blocks[i].p == p) {
        used -= blocks[i].n; blocks[i].p = NULL; break;
    }
    free(p);
}
void test_vault_memory_limit(size_t n) { limit = n; peak = used; }
size_t test_vault_memory_used(void) { return used; }
size_t test_vault_memory_peak(void) { return peak; }
