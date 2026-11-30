// Run the actual VFS on a host with limited internal memory, like the ESP.
#include <stdlib.h>
#include <assert.h>
#include "esp_heap_caps.h"
static void *internal_calloc(size_t count, size_t size) {
    if (count * size > 64 * 1024) return NULL;
    return calloc(count, size);
}
void *heap_caps_calloc(size_t count, size_t size, unsigned caps) {
    assert(caps == (MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    return calloc(count, size);
}
#define calloc internal_calloc
#include "../vault_vfs.c"
#undef calloc

// Names are returned in fixed 256-byte slots; types match DT_DIR and DT_REG.
int test_vault_list(const char *path, char *names, unsigned char *types, int capacity) {
    DIR *d = v_opendir(path);
    if (!d) return -1;
    int count = 0;
    struct dirent *e;
    while ((e = v_readdir(d))) {
        if (count >= capacity) { v_closedir(d); return -2; }
        memcpy(names + 256 * count, e->d_name, 256);
        types[count++] = e->d_type;
    }
    v_closedir(d);
    return count;
}
