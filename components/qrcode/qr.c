// A small QR code maker: byte mode, error correction level L, versions 1 to 5.
#include <string.h>
#include "qr.h"

static const int DATA_CW[6] = {0, 19, 34, 55, 80, 108};
static const int EC_CW[6] = {0, 7, 10, 15, 20, 26};
static const int CAP[6] = {0, 17, 32, 53, 78, 106};

static unsigned char EXP[512], LOG[256];
static void gf_init(void) {
    if (EXP[1]) return;
    int x = 1;
    for (int i = 0; i < 255; i++) { EXP[i] = (unsigned char)x; LOG[x] = (unsigned char)i; x <<= 1; if (x & 0x100) x ^= 0x11D; }
    for (int i = 255; i < 512; i++) EXP[i] = EXP[i - 255];
}
static unsigned char gf_mul(unsigned char a, unsigned char b) { return a && b ? EXP[LOG[a] + LOG[b]] : 0; }

static void rs_ecc(const unsigned char *data, int n, unsigned char *ecc, int ne) {
    unsigned char gen[32] = {1};
    int deg = 0;
    for (int i = 0; i < ne; i++) {   // multiply by (x - 2^i)
        for (int j = deg + 1; j > 0; j--) gen[j] = (unsigned char)(gen[j - 1] ^ gf_mul(gen[j], EXP[i]));
        gen[0] = gf_mul(gen[0], EXP[i]);
        deg++;
    }
    // gen holds the coefficients from the lowest power up, the leading 1 is at gen[ne]
    memset(ecc, 0, (size_t)ne);
    for (int i = 0; i < n; i++) {
        unsigned char f = data[i] ^ ecc[0];
        memmove(ecc, ecc + 1, (size_t)ne - 1);
        ecc[ne - 1] = 0;
        for (int j = 0; j < ne; j++) ecc[j] ^= gf_mul(gen[ne - 1 - j], f);
    }
}

static int SZ;
static unsigned char (*M)[QR_MAX_SIZE], (*F)[QR_MAX_SIZE];   // modules and function pattern marks, [y][x]
static void setf(int x, int y, int dark) { if (x < 0 || y < 0 || x >= SZ || y >= SZ) return; M[y][x] = (unsigned char)dark; F[y][x] = 1; }

static void finder(int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++) for (int dx = -4; dx <= 4; dx++) {
        int d = dx < 0 ? -dx : dx, e = dy < 0 ? -dy : dy, dist = d > e ? d : e;
        setf(cx + dx, cy + dy, dist != 2 && dist != 4);
    }
}
static void align(int cx, int cy) {
    for (int dy = -2; dy <= 2; dy++) for (int dx = -2; dx <= 2; dx++) {
        int d = dx < 0 ? -dx : dx, e = dy < 0 ? -dy : dy, dist = d > e ? d : e;
        setf(cx + dx, cy + dy, dist != 1);
    }
}
static void format_bits(int mask) {
    int data = (1 << 3) | mask;   // level L is 01
    int rem = data << 10;
    for (int i = 4; i >= 0; i--) if ((rem >> (i + 10)) & 1) rem ^= 0x537 << i;
    int bits = ((data << 10) | rem) ^ 0x5412;
    for (int i = 0; i <= 5; i++) setf(8, i, (bits >> i) & 1);
    setf(8, 7, (bits >> 6) & 1); setf(8, 8, (bits >> 7) & 1); setf(7, 8, (bits >> 8) & 1);
    for (int i = 9; i < 15; i++) setf(14 - i, 8, (bits >> i) & 1);
    for (int i = 0; i < 8; i++) setf(SZ - 1 - i, 8, (bits >> i) & 1);
    for (int i = 8; i < 15; i++) setf(8, SZ - 15 + i, (bits >> i) & 1);
    setf(8, SZ - 8, 1);
}
static int mask_on(int m, int x, int y) {
    switch (m) {
        case 0: return (x + y) % 2 == 0;
        case 1: return y % 2 == 0;
        case 2: return x % 3 == 0;
        case 3: return (x + y) % 3 == 0;
        case 4: return (x / 3 + y / 2) % 2 == 0;
        case 5: return x * y % 2 + x * y % 3 == 0;
        case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
        default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}
static int penalty(void) {
    int p = 0;
    for (int pass = 0; pass < 2; pass++) for (int a = 0; a < SZ; a++) {   // runs of five or more, rows then columns
        int run = 1;
        for (int b = 1; b < SZ; b++) {
            int cur = pass ? M[b][a] : M[a][b], prev = pass ? M[b - 1][a] : M[a][b - 1];
            if (cur == prev) { run++; if (run == 5) p += 3; else if (run > 5) p++; } else run = 1;
        }
    }
    for (int y = 0; y + 1 < SZ; y++) for (int x = 0; x + 1 < SZ; x++) if (M[y][x] == M[y][x + 1] && M[y][x] == M[y + 1][x] && M[y][x] == M[y + 1][x + 1]) p += 3;
    static const unsigned char PAT[2][11] = {{1,0,1,1,1,0,1,0,0,0,0}, {0,0,0,0,1,0,1,1,1,0,1}};
    for (int pass = 0; pass < 2; pass++) for (int a = 0; a < SZ; a++) for (int b = 0; b + 11 <= SZ; b++) for (int k = 0; k < 2; k++) {
        int ok = 1;
        for (int i = 0; i < 11 && ok; i++) ok = (pass ? M[b + i][a] : M[a][b + i]) == PAT[k][i];
        if (ok) p += 40;
    }
    int dark = 0;
    for (int y = 0; y < SZ; y++) for (int x = 0; x < SZ; x++) dark += M[y][x];
    int pct = dark * 100 / (SZ * SZ), dev = pct > 50 ? pct - 50 : 50 - pct;
    p += (dev / 5) * 10;
    return p;
}

int qr_encode(const char *text, unsigned char *modules) {
    gf_init();
    int n = (int)strlen(text), v = 1;
    while (v <= 5 && n > CAP[v]) v++;
    if (v > 5) return 0;
    int dcw = DATA_CW[v], ecw = EC_CW[v];
    unsigned char data[110], ecc[32], all[140];
    memset(data, 0, sizeof data);
    int bit = 0;
#define PUT(val, cnt) do { for (int _i = (cnt) - 1; _i >= 0; _i--) { if (((val) >> _i) & 1) data[bit >> 3] |= (unsigned char)(0x80 >> (bit & 7)); bit++; } } while (0)
    PUT(4, 4);
    PUT(n, 8);
    for (int i = 0; i < n; i++) PUT((unsigned char)text[i], 8);
    int term = dcw * 8 - bit;
    bit += term > 4 ? 4 : term;
    bit = (bit + 7) & ~7;
    for (int i = bit / 8, pad = 0; i < dcw; i++, pad ^= 1) data[i] = pad ? 0x11 : 0xEC;
    rs_ecc(data, dcw, ecc, ecw);
    memcpy(all, data, (size_t)dcw);
    memcpy(all + dcw, ecc, (size_t)ecw);
    int total = dcw + ecw;

    static unsigned char mbuf[QR_MAX_SIZE][QR_MAX_SIZE], fbuf[QR_MAX_SIZE][QR_MAX_SIZE], best[QR_MAX_SIZE][QR_MAX_SIZE];
    memset(mbuf, 0, sizeof mbuf); memset(fbuf, 0, sizeof fbuf);
    M = mbuf; F = fbuf; SZ = 17 + 4 * v;
    finder(3, 3); finder(SZ - 4, 3); finder(3, SZ - 4);
    for (int i = 8; i < SZ - 8; i++) { setf(i, 6, i % 2 == 0); setf(6, i, i % 2 == 0); }
    if (v >= 2) align(SZ - 7, SZ - 7);
    format_bits(0);   // reserves the format places, written again below
    int i = 0;
    for (int right = SZ - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < SZ; vert++) for (int j = 0; j < 2; j++) {
            int x = right - j, up = ((right + 1) & 2) == 0, y = up ? SZ - 1 - vert : vert;
            if (!F[y][x] && i < total * 8) { M[y][x] = (all[i >> 3] >> (7 - (i & 7))) & 1; i++; }
        }
    }
    int best_mask = 0, best_pen = 1 << 30;
    for (int m = 0; m < 8; m++) {
        for (int y = 0; y < SZ; y++) for (int x = 0; x < SZ; x++) if (!F[y][x] && mask_on(m, x, y)) M[y][x] ^= 1;
        format_bits(m);
        int p = penalty();
        if (p < best_pen) { best_pen = p; best_mask = m; memcpy(best, mbuf, sizeof best); }
        for (int y = 0; y < SZ; y++) for (int x = 0; x < SZ; x++) if (!(F[y][x]) && mask_on(m, x, y)) M[y][x] ^= 1;
    }
    (void)best_mask;
    for (int y = 0; y < SZ; y++) for (int x = 0; x < SZ; x++) modules[y * SZ + x] = best[y][x];
    return SZ;
}
