#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
#define VAULT_MOUNT "/tmp/edvault"
typedef struct vf vf_t;
vf_t *vault_put_begin(const char *name);
bool vault_put_write(vf_t *f, const void *data, size_t n);
bool vault_put_end(vf_t *f, bool ok);
