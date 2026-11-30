#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "vault.h"

static void put(const char *name, const char *text) {
    vf_t *f = vault_put_begin(name);
    assert(f);
    assert(vault_put_write(f, text, strlen(text)));
    assert(vault_put_end(f, true));
}

int main(void) {
    char dir[] = "/tmp/casioesp-vault-test-XXXXXX";
    assert(mkdtemp(dir));
    vault_set_dir(dir);
    assert(vault_create("test password"));
    assert(vault_unlocked() && vault_count() == 0);
    put("folder/note.txt", "first upload");
    vault_lock();
    assert(!vault_unlock("wrong password"));
    assert(!vault_unlocked());
    assert(vault_unlock("test password"));
    assert(vault_count() == 1);
    put("folder/note.txt", "replacement upload");
    vault_lock();
    assert(vault_unlock("test password"));
    assert(vault_count() == 1);
    int i = vault_find("folder/note.txt");
    assert(i >= 0);
    vf_t *f = vault_open(i);
    assert(f);
    char text[40] = {0};
    assert(vault_read(f, 0, text, sizeof text) == 18);
    assert(!strcmp(text, "replacement upload"));
    vault_close(f);
    assert(vault_remove(i));
    vault_lock();
    assert(vault_unlock("test password"));
    assert(vault_count() == 0);
    vault_lock();

    // Recover a header left by the old creation failure, before any index existed.
    char path[256];
    snprintf(path, sizeof path, "%s/i", dir);
    assert(unlink(path) == 0);
    assert(vault_unlock("test password"));
    assert(vault_count() == 0);
    vault_lock();
    snprintf(path, sizeof path, "%s/h", dir);
    assert(unlink(path) == 0);
    assert(rmdir(dir) == 0);
    puts("Vault create, unlock, upload, replace, delete and incomplete-creation recovery passed.");
}
