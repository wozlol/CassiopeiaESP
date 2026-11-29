// The remembered Wi-Fi networks, up to eight, newest first. This file is only the list and how it is packed into bytes.
// net.c seals the bytes with the PIN key and keeps them in flash.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define KN_MAX 8
#define KN_SSID 33   // 32 letters and the end mark
#define KN_PASS 65   // 64 letters and the end mark
#define KN_ENTRY (KN_SSID + KN_PASS)
#define KN_PACKED_MAX (2 + KN_MAX * KN_ENTRY)

typedef struct { char ssid[KN_SSID]; char pass[KN_PASS]; } kn_entry_t;
typedef struct { int n; kn_entry_t e[KN_MAX]; } kn_list_t;

static inline int kn_find(const kn_list_t *l, const char *ssid) {
    for (int i = 0; i < l->n; i++) if (strcmp(l->e[i].ssid, ssid) == 0) return i;
    return -1;
}

// A network that is already there is updated and moves to the front. A ninth network pushes the oldest one out.
static inline void kn_add(kn_list_t *l, const char *ssid, const char *pass) {
    int at = kn_find(l, ssid);
    if (at < 0) at = l->n < KN_MAX ? l->n++ : KN_MAX - 1;
    for (int i = at; i > 0; i--) l->e[i] = l->e[i - 1];
    snprintf(l->e[0].ssid, KN_SSID, "%s", ssid);
    snprintf(l->e[0].pass, KN_PASS, "%s", pass);
}

static inline bool kn_remove(kn_list_t *l, const char *ssid) {
    int at = kn_find(l, ssid);
    if (at < 0) return false;
    for (int i = at; i < l->n - 1; i++) l->e[i] = l->e[i + 1];
    memset(&l->e[l->n - 1], 0, sizeof l->e[0]);
    l->n--;
    return true;
}

// One byte of format, one byte of count, then each network as its name and password in fixed fields. Out needs KN_PACKED_MAX bytes.
static inline size_t kn_pack(const kn_list_t *l, uint8_t *out) {
    out[0] = 1;
    out[1] = (uint8_t)l->n;
    for (int i = 0; i < l->n; i++) {
        memcpy(out + 2 + i * KN_ENTRY, l->e[i].ssid, KN_SSID);
        memcpy(out + 2 + i * KN_ENTRY + KN_SSID, l->e[i].pass, KN_PASS);
    }
    return 2 + (size_t)l->n * KN_ENTRY;
}

// False for anything that is not exactly what kn_pack makes.
static inline bool kn_unpack(const uint8_t *in, size_t n, kn_list_t *l) {
    memset(l, 0, sizeof *l);
    if (n < 2 || in[0] != 1 || in[1] > KN_MAX || n != 2 + (size_t)in[1] * KN_ENTRY) return false;
    l->n = in[1];
    for (int i = 0; i < l->n; i++) {
        memcpy(l->e[i].ssid, in + 2 + i * KN_ENTRY, KN_SSID);
        memcpy(l->e[i].pass, in + 2 + i * KN_ENTRY + KN_SSID, KN_PASS);
        l->e[i].ssid[KN_SSID - 1] = 0;
        l->e[i].pass[KN_PASS - 1] = 0;
    }
    return true;
}
