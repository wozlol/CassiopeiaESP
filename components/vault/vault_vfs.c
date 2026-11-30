// The unlocked vault as a read only folder, so the picture viewer, the sound player and the text reader open its files like any others.
#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_vfs.h"
#include "vault.h"

#define NFD 8
static vf_t *fds[NFD];
static const char *rel(const char *p) { while (*p == '/') p++; return p; }

static int v_open(const char *path, int flags, int mode) {
    (void)mode;
    if ((flags & 3) != 0) { errno = EROFS; return -1; }   // read only
    int i = vault_find(rel(path));
    if (i < 0) { errno = ENOENT; return -1; }
    for (int k = 0; k < NFD; k++) if (!fds[k]) {
        fds[k] = vault_open(i);
        if (!fds[k]) { errno = EIO; return -1; }
        return k;
    }
    errno = EMFILE;
    return -1;
}
static int v_close(int fd) { if (fd < 0 || fd >= NFD || !fds[fd]) { errno = EBADF; return -1; } vault_close(fds[fd]); fds[fd] = NULL; return 0; }
static uint64_t pos_of[NFD];
static ssize_t v_read(int fd, void *dst, size_t n) {
    if (fd < 0 || fd >= NFD || !fds[fd]) { errno = EBADF; return -1; }
    ssize_t got = vault_read(fds[fd], pos_of[fd], dst, n);
    if (got > 0) pos_of[fd] += (uint64_t)got;
    return got;
}
static off_t v_lseek(int fd, off_t off, int mode) {
    if (fd < 0 || fd >= NFD || !fds[fd]) { errno = EBADF; return -1; }
    int64_t base = mode == SEEK_SET ? 0 : mode == SEEK_CUR ? (int64_t)pos_of[fd] : (int64_t)vault_size(fds[fd]);
    int64_t np = base + off;
    if (np < 0) { errno = EINVAL; return -1; }
    pos_of[fd] = (uint64_t)np;
    return (off_t)np;
}
static int v_fstat(int fd, struct stat *st) {
    if (fd < 0 || fd >= NFD || !fds[fd]) { errno = EBADF; return -1; }
    memset(st, 0, sizeof *st);
    st->st_mode = S_IFREG | 0444;
    st->st_size = (off_t)vault_size(fds[fd]);
    return 0;
}
static bool is_dir_prefix(const char *p) {   // some file has this folder in its name
    size_t n = strlen(p);
    char name[120];
    for (int i = 0; i < vault_count(); i++) if (vault_copy_name(i, name, sizeof name) && !strncmp(name, p, n) && name[n] == '/') return true;
    return false;
}
static int v_stat(const char *path, struct stat *st) {
    const char *p = rel(path);
    memset(st, 0, sizeof *st);
    if (!vault_unlocked()) { errno = ENOENT; return -1; }
    if (!*p || is_dir_prefix(p)) { st->st_mode = S_IFDIR | 0555; return 0; }
    int i = vault_find(p);
    if (i < 0) { errno = ENOENT; return -1; }
    st->st_mode = S_IFREG | 0444;
    st->st_size = (off_t)vault_file_size(i);
    return 0;
}
// Deleting a picture also deletes the copies kept for it (thumbnail, first view), which are named <folder>/.cache/<name>.<one letter>.
static void remove_copies(const char *name) {
    char pre[160];
    const char *slash = strrchr(name, '/');
    int n = slash ? snprintf(pre, sizeof pre, "%.*s/.cache/%s.", (int)(slash - name), name, slash + 1) : snprintf(pre, sizeof pre, ".cache/%s.", name);
    if (n <= 0 || (size_t)n >= sizeof pre) return;
    for (int k = vault_count() - 1; k >= 0; k--) {
        char nm[120];
        if (!vault_copy_name(k, nm, sizeof nm)) continue;
        if (!strncmp(nm, pre, (size_t)n) && nm[n] && !nm[n + 1]) vault_remove(k);
    }
}
static int v_unlink(const char *path) {
    const char *p = rel(path);
    int i = vault_find(p);
    if (i < 0) { errno = ENOENT; return -1; }
    char name[160];
    snprintf(name, sizeof name, "%s", p);
    if (!vault_remove(i)) { errno = EIO; return -1; }
    remove_copies(name);
    return 0;
}
static int v_rmdir(const char *path) { (void)path; return 0; }   // folders are only part of the names, an empty one is simply gone

typedef struct { DIR dir; int n, pos; struct { char name[100]; bool isdir; } *e; struct dirent de; } vdir_t;
static DIR *v_opendir(const char *path) {
    const char *p = rel(path);
    if (!vault_unlocked() || (*p && !is_dir_prefix(p))) { errno = ENOENT; return NULL; }
    vdir_t *d = calloc(1, sizeof *d);
    if (!d) { errno = ENOMEM; return NULL; }
    int capacity = 0;
    size_t pl = strlen(p);
    for (int i = 0; i < vault_count(); i++) {
        char name[120];
        if (!vault_copy_name(i, name, sizeof name)) continue;
        const char *nm = name;
        if (pl) { if (strncmp(nm, p, pl) || nm[pl] != '/') continue; nm += pl + 1; }
        if (nm[0] == '.') continue;   // the copies kept for the pictures are never listed
        size_t len = strcspn(nm, "/");
        bool isdir = nm[len] == '/';
        if (len >= sizeof d->e[0].name) continue;
        int dup = -1;
        for (int k = 0; k < d->n; k++) if (!strncmp(d->e[k].name, nm, len) && d->e[k].name[len] == 0) { dup = k; break; }
        if (dup >= 0) { if (isdir) d->e[dup].isdir = true; continue; }
        if (d->n == capacity) {
            int next = capacity + 32;
            void *entries = heap_caps_calloc((size_t)next, sizeof *d->e, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!entries) { free(d->e); free(d); errno = ENOMEM; return NULL; }
            if (d->n) memcpy(entries, d->e, (size_t)d->n * sizeof *d->e);
            free(d->e); d->e = entries; capacity = next;
        }
        memcpy(d->e[d->n].name, nm, len);
        d->e[d->n].name[len] = 0;
        d->e[d->n].isdir = isdir;
        d->n++;
    }
    return (DIR *)d;
}
static struct dirent *v_readdir(DIR *pdir) {
    vdir_t *d = (vdir_t *)pdir;
    if (d->pos >= d->n) return NULL;
    memset(&d->de, 0, sizeof d->de);
    d->de.d_type = d->e[d->pos].isdir ? DT_DIR : DT_REG;
    strlcpy(d->de.d_name, d->e[d->pos].name, sizeof d->de.d_name);
    d->pos++;
    return &d->de;
}
static int v_closedir(DIR *pdir) { vdir_t *d = (vdir_t *)pdir; free(d->e); free(d); return 0; }

void vault_vfs_register(void) {
    static bool done;
    if (done) return;
    static const esp_vfs_t vfs = {
        .flags = ESP_VFS_FLAG_DEFAULT,
        .open = v_open, .close = v_close, .read = v_read, .lseek = v_lseek, .fstat = v_fstat,
        .stat = v_stat, .unlink = v_unlink, .rmdir = v_rmdir,
        .opendir = v_opendir, .readdir = v_readdir, .closedir = v_closedir,
    };
    done = esp_vfs_register(VAULT_MOUNT, &vfs, NULL) == ESP_OK;
}
