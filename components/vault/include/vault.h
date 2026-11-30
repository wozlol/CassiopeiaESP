#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <sys/types.h>
// A hidden folder of encrypted files on the card, one password. Not in any public document, see the code.
#define VAULT_DIR "/sdcard/.system"
#define VAULT_MOUNT "/sdcard/.vault"   // the files as they look while it is unlocked
void vault_set_dir(const char *dir);   // for tests
bool vault_exists(void);
bool vault_create(const char *password);   // erases anything that was there and starts a new vault with this password, unlocked
bool vault_unlock(const char *password);   // false for a wrong password, and for no vault
const char *vault_last_error(void);        // specific memory error, or NULL for the ordinary password/card error
void vault_lock(void);
bool vault_unlocked(void);
int vault_count(void);
const char *vault_name(int i);
bool vault_copy_name(int i, char *out, size_t cap);   // copies a name while metadata is locked
uint64_t vault_file_size(int i);
int vault_find(const char *name);   // a file by its whole name, folders are part of the name like a/b/c.jpg
typedef struct vf vf_t;
vf_t *vault_open(int i);
uint64_t vault_size(const vf_t *f);
ssize_t vault_read(vf_t *f, uint64_t off, void *dst, size_t n);
void vault_close(vf_t *f);
vf_t *vault_put_begin(const char *name);   // a new file arrives, in pieces
bool vault_put_write(vf_t *f, const void *data, size_t n);
bool vault_put_end(vf_t *f, bool ok);      // false, and nothing kept, when ok was false
bool vault_remove(int i);
// Receiving from the computer, on while the handheld shows the receive screen.
void vault_set_receiving(bool on);
bool vault_receiving(void);
// The files as a folder at VAULT_MOUNT.
void vault_vfs_register(void);
