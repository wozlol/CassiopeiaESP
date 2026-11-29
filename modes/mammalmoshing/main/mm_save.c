// Save files, one per town, on the SD card. Small, with a checksum, written to a temporary file first so that switching off
// in the middle of a save never loses the town: the older file is only removed once the new one is complete.
#include <errno.h>
#include <sys/stat.h>
#include "mm.h"



const char *save_problem;
static const uint32_t MAGIC = 0x56534D4Du;   // "MMSV"
#define VERSION 1

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xEDB88320u & (uint32_t)-(int32_t)(c & 1)); }
    return ~c;
}
typedef struct { uint8_t *p; size_t n, cap; bool bad; } Buf;
static void w8(Buf *b, uint32_t v) { if (b->n + 1 > b->cap) { b->bad = true; return; } b->p[b->n++] = (uint8_t)v; }
static void w16(Buf *b, uint32_t v) { w8(b, v); w8(b, v >> 8); }
static void w32(Buf *b, uint32_t v) { w16(b, v); w16(b, v >> 16); }
static uint32_t r8(Buf *b) { if (b->n + 1 > b->cap) { b->bad = true; return 0; } return b->p[b->n++]; }
static uint32_t r16(Buf *b) { uint32_t a = r8(b); return a | r8(b) << 8; }
static uint32_t r32(Buf *b) { uint32_t a = r16(b); return a | r16(b) << 16; }

static void path_for(int slot, const char *ext, char *out, size_t cap) { snprintf(out, cap, "%s/town%d.%s", plat_save_dir(), slot + 1, ext); }

static size_t serialize(const Save *s, uint8_t *mem, size_t cap) {
    Buf b = {mem, 0, cap, false};
    w32(&b, MAGIC); w16(&b, VERSION);
    w32(&b, s->seed); w32(&b, (uint32_t)s->day); w32(&b, (uint32_t)s->hour_x100);
    w32(&b, (uint32_t)s->money); w8(&b, (uint32_t)s->bag_lvl); w8(&b, s->has_shovel); w8(&b, (uint32_t)s->tool); w8(&b, (uint32_t)s->face);
    w16(&b, (uint32_t)(s->px + 0.5f)); w16(&b, (uint32_t)(s->py + 0.5f));
    w16(&b, s->caught_total); w32(&b, s->play_seconds); w32(&b, (uint32_t)s->max_money);
    for (int i = 0; i < NVIL; i++) { w16(&b, s->told[i]); w8(&b, s->met[i]); }
    w8(&b, (uint32_t)s->nholes);
    for (int i = 0; i < s->nholes; i++) { w8(&b, (uint32_t)s->holes[i].x); w8(&b, (uint32_t)s->holes[i].y); w16(&b, s->holes[i].day); }
    w16(&b, s->glint_day);
    for (int i = 0; i < 24; i++) w8(&b, s->glint_done[i]);
    for (int i = 0; i < NITEMS; i++) w16(&b, s->bag[i]);
    for (int i = 0; i < NITEMS; i++) w8(&b, s->seen[i]);
    w8(&b, s->magic); w8(&b, s->stretch);   // added after the first saves were made, older files simply end before these
    uint32_t c = crc32(mem, b.n);
    w32(&b, c);
    return b.bad ? 0 : b.n;
}
static bool deserialize(Save *s, const uint8_t *mem, size_t n) {
    if (n < 12) return false;
    uint32_t want = (uint32_t)mem[n - 4] | (uint32_t)mem[n - 3] << 8 | (uint32_t)mem[n - 2] << 16 | (uint32_t)mem[n - 1] << 24;
    if (crc32(mem, n - 4) != want) return false;
    Buf b = {(uint8_t *)mem, 0, n - 4, false};
    if (r32(&b) != MAGIC || r16(&b) != VERSION) return false;
    memset(s, 0, sizeof *s);
    s->seed = r32(&b); s->day = (int)r32(&b); s->hour_x100 = (int)r32(&b);
    s->money = (int)r32(&b); s->bag_lvl = (int)r8(&b); s->has_shovel = r8(&b) != 0; s->tool = (int)r8(&b); s->face = (int)r8(&b);
    s->px = (float)r16(&b); s->py = (float)r16(&b);
    s->caught_total = (uint16_t)r16(&b); s->play_seconds = r32(&b); s->max_money = (int)r32(&b);
    for (int i = 0; i < NVIL; i++) { s->told[i] = (uint16_t)r16(&b); s->met[i] = (uint8_t)r8(&b); }
    s->nholes = (int)r8(&b);
    if (s->nholes > MAXHOLES) return false;
    for (int i = 0; i < s->nholes; i++) { s->holes[i].x = (int16_t)r8(&b); s->holes[i].y = (int16_t)r8(&b); s->holes[i].day = (uint16_t)r16(&b); }
    s->glint_day = (uint16_t)r16(&b);
    for (int i = 0; i < 24; i++) s->glint_done[i] = (uint8_t)r8(&b);
    for (int i = 0; i < NITEMS; i++) s->bag[i] = (uint16_t)r16(&b);
    for (int i = 0; i < NITEMS; i++) s->seen[i] = (uint8_t)r8(&b);
    if (b.n + 2 <= b.cap) { s->magic = (uint8_t)r8(&b); s->stretch = (uint8_t)r8(&b); }
    if (b.bad) return false;
    if (s->magic > 1 || s->stretch > 2 || (!s->magic && s->stretch)) return false;
    if (s->bag_lvl < 0 || s->bag_lvl > 6 || s->tool < 0 || s->tool > 2 || s->face < 0 || s->face > 3) return false;
    if (s->px < 1 || s->px >= MAP_W - 1 || s->py < 1 || s->py >= MAP_H - 1) return false;
    for (int i = 0; i < s->nholes; i++) if (s->holes[i].x < 0 || s->holes[i].x >= MAP_W || s->holes[i].y < 0 || s->holes[i].y >= MAP_H) return false;
    return true;
}
static bool load_file(const char *path, Save *out) {
    FILE *f = fopen(path, "rb");
    if (!f) return false;
    uint8_t buf[2048];
    size_t n = fread(buf, 1, sizeof buf, f);
    bool eof_ok = feof(f);
    fclose(f);
    if (!eof_ok) return false;
    return deserialize(out, buf, n);
}
static bool load_slot(int slot, Save *out) {
    if (!plat_save_dir()) return false;
    char p[200];
    path_for(slot, "sav", p, sizeof p);
    if (load_file(p, out)) return true;
    path_for(slot, "tmp", p, sizeof p);   // a save that was cut off between removing the old file and renaming the new one
    return load_file(p, out);
}
bool save_read(int slot) {
    static Save tmp;
    if (!load_slot(slot, &tmp)) return false;
    SV = tmp;
    return true;
}
void save_scan(SlotInfo *out) {
    static Save tmp;
    for (int i = 0; i < NSLOTS_SAVE; i++) {
        memset(&out[i], 0, sizeof out[i]);
        if (!load_slot(i, &tmp)) continue;
        out[i].used = true; out[i].seed = tmp.seed;
        town_name_for(tmp.seed, out[i].town, sizeof out[i].town);
        out[i].day = tmp.day; out[i].season = (tmp.day / SEASON_DAYS) % 4; out[i].money = tmp.money;
        int n = 0; for (int k = 0; k < NITEMS; k++) if (tmp.seen[k]) n++;
        out[i].seen = n;
    }
}
bool save_write(int slot) {
    const char *dir = plat_save_dir();
    if (!dir) { save_problem = "no card"; return false; }
    static uint8_t mem[2048];
    size_t n = serialize(&SV, mem, sizeof mem);
    if (!n) { save_problem = "too big"; return false; }
    mkdir(dir, 0777);
    char tmp[200], fin[200];
    path_for(slot, "tmp", tmp, sizeof tmp); path_for(slot, "sav", fin, sizeof fin);
    FILE *f = fopen(tmp, "wb");
    if (!f) { save_problem = "cannot write"; return false; }
    bool ok = fwrite(mem, 1, n, f) == n;
    ok = fclose(f) == 0 && ok;
    if (!ok) { save_problem = "write failed"; remove(tmp); return false; }
    remove(fin);
    if (rename(tmp, fin) != 0) { save_problem = "rename failed"; return false; }
    save_problem = NULL;
    return true;
}
void save_delete(int slot) {
    if (!plat_save_dir()) return;
    char p[200];
    path_for(slot, "sav", p, sizeof p); remove(p);
    path_for(slot, "tmp", p, sizeof p); remove(p);
}
