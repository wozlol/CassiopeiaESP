#pragma once
#include <stdbool.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <dirent.h>
#define ESP_VFS_FLAG_DEFAULT 0
#define ESP_OK 0
typedef struct {
    int flags;
    int (*open)(const char *, int, int);
    int (*close)(int);
    ssize_t (*read)(int, void *, size_t);
    off_t (*lseek)(int, off_t, int);
    int (*fstat)(int, struct stat *);
    int (*stat)(const char *, struct stat *);
    int (*unlink)(const char *);
    int (*rmdir)(const char *);
    DIR *(*opendir)(const char *);
    struct dirent *(*readdir)(DIR *);
    int (*closedir)(DIR *);
} esp_vfs_t;
static inline int esp_vfs_register(const char *path, const esp_vfs_t *vfs, void *ctx) {
    (void)path; (void)vfs; (void)ctx;
    return ESP_OK;
}
