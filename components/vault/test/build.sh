#!/bin/sh
set -eu
cd "$(dirname "$0")"
task_build=$(mktemp -d /tmp/casioesp-vault-build-XXXXXX)
trap 'rm -rf "$task_build"' EXIT
cc -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer -std=gnu11 -Wall \
    -I ../include -I ../../monocypher \
    vault_test.c ../vault_core.c ../../monocypher/monocypher.c -o "$task_build/vault_test"
"$task_build/vault_test"
