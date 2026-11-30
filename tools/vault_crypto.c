// Desktop bridge to the same cryptography used by the handheld.
#include <stdlib.h>
#include "monocypher.h"

int desktop_vault_keys(unsigned char out[64], const unsigned char *password,
                       unsigned int length, const unsigned char salt[16],
                       unsigned int memory, unsigned int passes) {
    if (memory < 64 || memory > 65536 || passes < 1 || passes > 16) return -1;
    void *work = malloc((size_t)memory * 1024);
    if (!work) return -1;
    crypto_argon2_config config = {CRYPTO_ARGON2_ID, memory, passes, 1};
    crypto_argon2_inputs inputs = {password, salt, length, 16};
    crypto_argon2(out, 64, work, config, inputs, crypto_argon2_no_extras);
    free(work);
    return 0;
}
