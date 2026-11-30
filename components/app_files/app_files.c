// File manager for the SD card, a screen inside Mode 1. Same look and keys as the reader and the media viewer.
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "app_bright.h"
#include "app_slideshow.h"
#include "a11_keys.h"
#include "app_files.h"
#include "app_imgview.h"
#include "app_camera.h"
#include "app_icons.h"
#include "app_edit.h"
#include "app_popup.h"
#include "vault.h"
#include "app_sleep.h"
#include "app_switch.h"
#include "board.h"
#include "display.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_ota_ops.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "sdcard.h"
#include "settings.h"
#include "themes.h"
#include "status_led.h"
#include "touch.h"

#define ROOT SDCARD_MOUNT
#define HID_ENTER 40
#define HID_ESC 41
#define HID_BACKSPACE 42
#define HID_SPACE 44
#define HID_MINUS 45
#define HID_EQUALS 46
#define HID_PGUP 75
#define HID_PGDN 78
#define HID_RIGHT 79
#define HID_LEFT 80
#define HID_DOWN 81
#define HID_UP 82
static const int BRIGHT[] = {10, 25, 40, 60, 80, 100};

typedef enum { ST_LIST, ST_CONFIRM, ST_NEWDIR, ST_MSG, ST_PICTURE, ST_NOCARD, ST_THUMBS, ST_PDEL, ST_POPUP, ST_VPW, ST_VNEW, ST_VNEW2, ST_VERASE, ST_VRECV, ST_EDIT, ST_NEWFILE } state_t;
static state_t state = ST_LIST;
static char msg_text[200];
static terminal_cell_t *scr, *back_buf;
static int cols, rows, font_idx, theme_idx, bright_idx;
#define TC (cols - 1)
static bool shift, ctrl, alt, gui, gui_tap;
static app_exit_t quit_app;

typedef struct { char name[64]; bool dir; bool heart; long size; } ent_t;   // heart: it is in the folder's hearts.txt
static ent_t *ents;
static int nents, ents_cap, bsel, btop;
static bool list_incomplete;
static char cwd[256] = ROOT;
static char cut_path[400];   // what x marked, moved by p
static char del_path[400], del_name[64];
static bool del_dir;
static char nd_buf[48];
static int last_foot_n = 1;
static char pending_doc[400];
const char *files_take_doc(void) { static char out[400]; if (!pending_doc[0]) return NULL; snprintf(out, sizeof out, "%s", pending_doc); pending_doc[0] = 0; return out; }
static bool ejected_hold(void);
static int nc_sel;     // the choice on the no card screen
static bool ejected;   // the card was let go on purpose, the screen says it can be taken out
static void (*sound_handler)(const char *path);
void files_set_sound_handler(void (*h)(const char *path)) { sound_handler = h; }
static bool has_reader(void) { return sound_handler != NULL; }   // only the Library has the reader, and it is also the program that sets the sound handler
static bool enter_edits(void) { return !has_reader() || settings_get("fm_enter_edit", 0) != 0; }
static QueueHandle_t kq;          // the key queue of this run of the file manager
// Presses of the same arrow that are already waiting are taken now, one picture each, so pictures in between are never decoded.
static int queued_flips(uint16_t code) {
    int extra = 0;
    a11_event_t e;
    while (kq && xQueuePeek(kq, &e, 0) == pdTRUE) {
        if (e.code != code) break;
        xQueueReceive(kq, &e, 0);
        if (e.down) extra++;
    }
    return extra;
}
static app_slideshow_t slide;
static bool slide_typing;         // the person is typing their own time
static char slide_buf[8];
static int slide_len;
static void slide_start(int secs) {
    if (secs < 1) secs = 1;
    if (secs > 86400) secs = 86400;
    app_slideshow_start(&slide, secs, esp_timer_get_time());
    char n[24];
    if (secs % 60 == 0) snprintf(n, sizeof n, "> %dm", secs / 60); else snprintf(n, sizeof n, "> %ds", secs);
    imgview_note(n);
}
static void slide_prompt(void) { char n[24]; snprintf(n, sizeof n, "T %s_ s/m", slide_buf); imgview_note(n); }
static int pic_idx;
// thumbnails: the pictures of the folder, 4 across, scrolled by dragging
static int tlevel;   // 0 the size thumbnails started with, 1 and 2 are each a quarter smaller
static const int TL_COLS[3] = {4, 5, 7}, TL_W[3] = {120, 96, 68}, TL_H[3] = {106, 85, 60};
#define TCOLS (TL_COLS[tlevel])
#define TCW (TL_W[tlevel])
#define TCH (TL_H[tlevel])
#define TIW 116
#define TIH 102
#define TMAX_KEEP 32
static int *tpics, ntp, tsel, toff;   // indices into ents, how many, the selected one, scroll offset in pixels
static uint16_t **tthumb; static uint8_t *tfail;
static uint16_t *tscreen;
static bool from_thumbs;              // the picture on screen was opened from the thumbnails, closing it goes back to them   // the picture on screen, an index into ents

static void scr_alloc(void) {
    free(scr); free(back_buf);
    scr = heap_caps_calloc((size_t)cols * rows, sizeof *scr, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    back_buf = heap_caps_calloc((size_t)cols * rows, sizeof *scr, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    display_set_text_buffer(scr, cols, rows);
}
static void clear(void) {
    for (int i = 0; i < cols * rows; i++) scr[i] = (terminal_cell_t){' ', DISPLAY_DEFAULT_FG, DISPLAY_DEFAULT_BG, 0};
    display_set_cursor(0, 0, CURSOR_NONE);
}
static void put(int r, int c, const char *s, uint8_t attrs) {
    if (r < 0 || r >= rows) return;
    for (; *s && c < TC; s++, c++) { scr[r * cols + c].cp = (unsigned char)*s; scr[r * cols + c].attrs = attrs; }
}
static void rowattr(int r, uint8_t attrs) { for (int c = 0; c < cols; c++) scr[r * cols + c].attrs |= attrs; }
static void header(const char *t) { put(0, 1, t, ATTR_BOLD); rowattr(0, ATTR_REVERSE); }
static int wrap_len(const char *p, int width) {
    int n = (int)strlen(p);
    if (n <= width) return n;
    int k = width;
    while (k > 0 && p[k] != ' ') k--;
    return k > 0 ? k : width;
}
static int wrap_rows(const char *s, int width) {
    if (width < 8) width = 8;
    int n = 0;
    for (const char *p = s; *p; ) { p += wrap_len(p, width); n++; while (*p == ' ') p++; }
    return n ? n : 1;
}
static int foot_n_for(const char *t) { int n = wrap_rows(t, TC - 2); return n > 3 ? 3 : n; }
static int put_flow(int r, int c, const char *s, uint8_t attrs) {
    int width = TC - c - 1;
    if (width < 8) width = 8;
    for (const char *p = s; *p; ) {
        int k = wrap_len(p, width);
        char line[200];
        snprintf(line, sizeof line, "%.*s", k < 190 ? k : 190, p);
        put(r++, c, line, attrs);
        p += k;
        while (*p == ' ') p++;
    }
    return r;
}
static void footer(const char *t) {
    int n = foot_n_for(t);
    last_foot_n = n;
    int r0 = rows - n;
    for (int r = r0; r < rows; r++) rowattr(r, ATTR_REVERSE);
    int r = r0;
    for (const char *p = t; *p && r < rows; ) {
        int k = wrap_len(p, TC - 2);
        char line[160];
        snprintf(line, sizeof line, "%.*s", k < 150 ? k : 150, p);
        put(r++, 1, line, ATTR_REVERSE);
        p += k;
        while (*p == ' ') p++;
    }
}
static void fix_top(int sel, int *top, int vis, int n) {
    if (*top > n - vis) *top = n - vis;
    if (*top < 0) *top = 0;
    if (sel < *top) *top = sel;
    if (sel >= *top + vis) *top = sel - vis + 1;
}
static void apply_font(int idx) {
    if (idx < 0 || idx >= display_font_count()) return;
    font_idx = idx;
    display_set_font(idx, &cols, &rows);
    scr_alloc();
    settings_set("font", idx);
}
static void apply_brightness(int idx) {
    bright_idx = idx < 0 ? 5 : idx > 5 ? 0 : idx;
    app_bright_apply(bright_idx);   // the screen, the back light that follows it, and the saved level
}
// ---- the hidden vault. Nothing here is in the public documents.
static char vpw[64], vpw1[64], vmsg[60];
static int vpwl;
static bool vault_start, vault_from_start;
static const char *(*receive_handler)(bool on);
static app_exit_t (*menu_handler)(void);
void files_set_menu_handler(app_exit_t (*h)(void)) { menu_handler = h; }
static char vurl[80];
void files_set_receive_handler(const char *(*h)(bool on)) { receive_handler = h; }
void files_open_vault(void) { vault_start = true; }
static bool in_vault(void) { return !strncmp(cwd, VAULT_MOUNT, strlen(VAULT_MOUNT)); }
static void vault_begin(void) {
    imgview_cache_free();   // leave RAM for Argon2 and a large file index
    free(ents); ents = NULL; nents = ents_cap = 0;
    vpw[0] = 0; vpwl = 0; vmsg[0] = 0;
    state = vault_exists() ? ST_VPW : ST_VNEW;
}
static void msg_show(const char *fmt, const char *a);
static const char MAC_SCRIPT[] =
"#!/bin/bash\n"
"# Double click this on a Mac. It copies the hearted pictures of the folder it is in into the Downloads folder.\n"
"cd \"$(dirname \"$0\")\" || exit 1\n"
"if [ ! -f hearts.txt ]; then\n"
"  echo \"No hearted pictures in this folder.\"\n"
"  read -n 1 -s -r -p \"Press any key\"\n"
"  exit 0\n"
"fi\n"
"n=0\n"
"while IFS= read -r name; do\n"
"  name=\"${name%$'\\r'}\"\n"
"  if [ -n \"$name\" ] && [ -f \"$name\" ]; then\n"
"    cp -p \"$name\" \"$HOME/Downloads/\" && n=$((n+1))\n"
"  fi\n"
"done < hearts.txt\n"
"echo \"Copied $n pictures to your Downloads folder.\"\n"
"open \"$HOME/Downloads\"\n"
"read -n 1 -s -r -p \"Press any key to close\"\n";
static void write_copy_script(void) {   // for a Mac: a double click copies this folder's hearted pictures into Downloads. Made the first time a heart is added here.
    char p[300];
    struct stat st;
    snprintf(p, sizeof p, "%.255s/copy_hearts.command", cwd);
    if (stat(p, &st) == 0) return;
    FILE *f = fopen(p, "wb");
    if (f) { fwrite(MAC_SCRIPT, 1, sizeof MAC_SCRIPT - 1, f); fclose(f); }
}
static popup_t pop;   // the menu of the file list
static char enter_label[40];
static void size_text(size_t b, bool complete, char *out, size_t cap) {
    if (b >= 1024 * 1024) snprintf(out, cap, "%.1f MB%s", b / 1048576.0, complete ? "" : "+");
    else snprintf(out, cap, "%u KB%s", (unsigned)((b + 1023) / 1024), complete ? "" : "+");
}
static char cache_label[60];
#define POP_BACK 1000
static void popup_open_list(void) {   // every key of the list that the line at the bottom has no room for
    memset(&pop, 0, sizeof pop);
    pop.title = cut_path[0] ? "Menu, one is cut" : "Menu";
    int n = 0;
    pop.items[n++] = (popup_item_t){"v", "Thumbnails", 'v'};
    if (in_vault()) {
        if (nents) pop.items[n++] = (popup_item_t){"d", "Delete", 'd'};
        pop.items[n++] = (popup_item_t){"t", "New text file", 't'};
        if (nents && !ents[bsel].dir) pop.items[n++] = (popup_item_t){"i", "Edit text", 'i'};
        pop.items[n++] = (popup_item_t){"r", "Receive files", 'r'};
        pop.items[n++] = (popup_item_t){"z", "Erase, new password", 'z'};
        pop.items[n++] = (popup_item_t){"GUI", "Back", POP_BACK};
        pop.n = n;
        state = ST_POPUP;
        return;
    }
    if (nents) pop.items[n++] = (popup_item_t){"d", "Delete", 'd'};
    if (nents) pop.items[n++] = (popup_item_t){"x", cut_path[0] ? "Cut again" : "Cut", 'x'};
    if (cut_path[0]) pop.items[n++] = (popup_item_t){"p", "Paste here", 'p'};
    pop.items[n++] = (popup_item_t){"n", "New folder", 'n'};
    pop.items[n++] = (popup_item_t){"t", "New text file", 't'};
    if (nents && !ents[bsel].dir) pop.items[n++] = (popup_item_t){"i", "Edit text", 'i'};
    if (has_reader()) { snprintf(enter_label, sizeof enter_label, "Enter on text: %s", settings_get("fm_enter_edit", 0) ? "editor" : "reader"); pop.items[n++] = (popup_item_t){"o", enter_label, 'o'}; }
    pop.items[n++] = (popup_item_t){"c", "Camera folder", 'c'};
    pop.items[n++] = (popup_item_t){"e", "Eject card", 'e'};
    {   // the picture cache: how big it is, and a way to take it away
        bool full;
        size_t cb = imgview_cache_bytes(&full);
        char sz[24];
        size_text(cb, full, sz, sizeof sz);
        snprintf(cache_label, sizeof cache_label, "Purge picture cache (%s)", sz);
        pop.items[n++] = (popup_item_t){"u", cache_label, 'u'};
    }
    pop.items[n++] = (popup_item_t){"GUI", "Back", POP_BACK};
    pop.n = n;
    state = ST_POPUP;
}
static state_t msg_back = ST_LIST;   // where any key goes from a message
static void msg_show(const char *fmt, const char *a) { snprintf(msg_text, sizeof msg_text, fmt, a ? a : ""); state = ST_MSG; }
static char start_dir[300], start_pick[64];   // set by the program that wants the next run of the file manager to open here, on this picture
static bool start_thumbs;
void files_open_at(const char *dir, bool thumbs, const char *select) { snprintf(start_dir, sizeof start_dir, "%s", dir); start_thumbs = thumbs; snprintf(start_pick, sizeof start_pick, "%s", select ? select : ""); }
// Remembers which picture is selected when the person is in the Camera Folder, and whether this is the moment of Off, so the next On comes back to it.
static void camera_note_place(bool sleeping) {
    char cam[120], full[300];
    app_camera_folder(cam, sizeof cam);
    snprintf(full, sizeof full, "%s%s", ROOT, strcmp(cam, "/") ? cam : "");
    const char *name = NULL;
    if (!strcmp(cwd, full) && nents > 0) {
        if (state == ST_THUMBS && ntp > 0) name = ents[tpics[tsel]].name;
        else if ((state == ST_PICTURE || state == ST_PDEL) && pic_idx >= 0 && pic_idx < nents) name = ents[pic_idx].name;
        else if (bsel >= 0 && bsel < nents) name = ents[bsel].name;
    }
    app_camera_remember(name, cam, sdcard_serial(), sleeping);
}
static void camera_here(void) {   // the folder on screen becomes the Camera Folder
    const char *rel = cwd + strlen(ROOT);
    app_camera_set_folder(rel[0] ? rel : "/");
    msg_back = state == ST_THUMBS ? ST_THUMBS : ST_LIST;
    msg_show("Camera Folder is now %s. Hold Ctrl and press On to open it.", rel[0] ? rel : "/");
}

// ---------- the list ----------
static int ent_cmp(const void *a, const void *b) {
    const ent_t *x = a, *y = b;
    if (x->dir != y->dir) return x->dir ? -1 : 1;
    return strcasecmp(x->name, y->name);
}
// ---------- favorites: hearts.txt in the folder lists the pictures that were hearted, one name a line, easy to read on a computer ----------
static void hearts_load(const char *dir) {
    char p[400];
    snprintf(p, sizeof p, "%.255s/hearts.txt", dir);
    FILE *f = fopen(p, "r");
    if (!f) return;
    char line[160];
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        for (int i = 0; i < nents; i++) if (!ents[i].dir && !strcmp(ents[i].name, line)) { ents[i].heart = true; break; }
    }
    fclose(f);
}
// Adds the picture to hearts.txt, or takes it out if it is there. The rest of the file is kept as it is.
static void hearts_toggle(int idx) {
    char p[400];
    snprintf(p, sizeof p, "%.255s/hearts.txt", cwd);
    char *text = heap_caps_calloc(1, 40000, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT), *out = heap_caps_calloc(1, 40000, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!text || !out) { free(text); free(out); return; }
    FILE *f = fopen(p, "r");
    size_t n = 0;
    if (f) { n = fread(text, 1, 39000, f); fclose(f); }
    text[n] = 0;
    bool had = false;
    size_t on = 0;
    for (char *line = strtok(text, "\r\n"); line; line = strtok(NULL, "\r\n")) {
        if (!strcmp(line, ents[idx].name)) { had = true; continue; }
        on += (size_t)snprintf(out + on, 39900 - on, "%s\n", line);
    }
    if (!had) on += (size_t)snprintf(out + on, 39900 - on, "%s\n", ents[idx].name);
    if (on == 0) remove(p);
    else { FILE *g = fopen(p, "w"); if (g) { fwrite(out, 1, on, g); fclose(g); } }
    ents[idx].heart = !had;
    free(text); free(out);
    if (!had && !in_vault()) write_copy_script();
}
static void browse(const char *dir) {
    if (vault_unlocked() && strncmp(dir, VAULT_MOUNT, strlen(VAULT_MOUNT))) { imgview_cache_free(); vault_lock(); }   // leaving the vault locks it, after what was being made in the background is done
    free(ents); ents = NULL; ents_cap = 0;   // a large folder must not keep its allocation after leaving
    if (dir != cwd) snprintf(cwd, sizeof cwd, "%s", dir);
    nents = 0; bsel = 0; btop = 0; list_incomplete = false;
    DIR *d = opendir(dir);
    if (!d) { list_incomplete = true; return; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.' || strlen(e->d_name) >= sizeof ents[0].name) continue;
        char p[400];
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        struct stat st;
        if (stat(p, &st) != 0) continue;
        if (nents == ents_cap) {
            int cap = ents_cap + 128;
            ent_t *next = heap_caps_realloc(ents, (size_t)cap * sizeof *ents, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!next) { list_incomplete = true; break; }
            ents = next; ents_cap = cap;
        }
        ent_t *x = &ents[nents++];
        memset(x, 0, sizeof *x);   // a slot used before must not keep its old heart
        snprintf(x->name, sizeof x->name, "%.63s", e->d_name);
        x->dir = S_ISDIR(st.st_mode);
        x->size = x->dir ? 0 : (long)st.st_size;
    }
    closedir(d);
    qsort(ents, nents, sizeof(ent_t), ent_cmp);
    hearts_load(dir);
}
static bool is_jpeg(const char *n) {   // a picture the viewer can try: JPEG, PNG, BMP or GIF
    const char *e = strrchr(n, '.');
    return e && (!strcasecmp(e, ".jpg") || !strcasecmp(e, ".jpeg") || !strcasecmp(e, ".png") || !strcasecmp(e, ".bmp") || !strcasecmp(e, ".gif"));
}
static bool is_sound(const char *n) {
    const char *e = strrchr(n, '.');
    return e && (!strcasecmp(e, ".wav") || !strcasecmp(e, ".mp3"));
}
static bool is_doc(const char *n) {   // plain text and the markup the reader can show
    static const char *const EXT[] = {".txt", ".md", ".markdown", ".html", ".htm", ".text", ".log", ".csv", ".json", ".xml", ".ini", ".cfg", ".conf", ".yaml", ".yml", ".c", ".h", ".cpp", ".py", ".js", ".sh", ".tsv", ".srt", ".nfo", ".readme"};
    const char *e = strrchr(n, '.');
    if (!e) return false;
    for (size_t i = 0; i < sizeof EXT / sizeof EXT[0]; i++) if (!strcasecmp(e, EXT[i])) return true;
    return false;
}
static int next_picture(int from, int dir);
// Gets the pictures next to this one ready in the background: two ahead in the direction of travel and one behind.
static void preload_around(int idx, int dir) {
    const char *paths[4]; static char buf[4][400];   // three ahead in the direction of travel, one behind
    int n = 0, i = idx;
    for (int k = 0; k < 3; k++) { int nx = next_picture(i, dir); if (nx == i) break; i = nx; const char *e = strrchr(ents[i].name, '.'); if (!e || (strcasecmp(e, ".jpg") && strcasecmp(e, ".jpeg"))) continue; snprintf(buf[n], sizeof buf[n], "%.255s/%.100s", cwd, ents[i].name); paths[n] = buf[n]; n++; }
    int pv = next_picture(idx, -dir);
    const char *pe = pv != idx ? strrchr(ents[pv].name, '.') : NULL;
    if (pv != idx && pe && (!strcasecmp(pe, ".jpg") || !strcasecmp(pe, ".jpeg"))) { snprintf(buf[n], sizeof buf[n], "%.255s/%.100s", cwd, ents[pv].name); paths[n] = buf[n]; n++; }
    imgview_scan_dir(cwd, ents[idx].name);
    if (n) imgview_preload(paths, n);
}
// keep_view: carry the zoom and place over from the picture that was on screen. dir: which way the person is going.
static bool show_picture_dir(int idx, bool keep_view, int dir) {
    free(tscreen); tscreen = NULL;   // the thumbnail frame is not needed while a picture is open
    if (tthumb) for (int i = 0; i < ntp; i++) { free(tthumb[i]); tthumb[i] = NULL; }   // disk thumbnails can be read again on return
    char p[400];
    snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[idx].name);
    bool ok = keep_view ? imgview_switch(p) : imgview_file(p);
    if (ok && ents[idx].heart) imgview_set_heart(true);
    if (ok) preload_around(idx, dir);
    return ok;
}
static bool show_picture(int idx) { return show_picture_dir(idx, false, 1); }
static int next_picture(int from, int dir) {
    for (int i = from + dir; i >= 0 && i < nents; i += dir) if (!ents[i].dir && is_jpeg(ents[i].name)) return i;
    return from;
}
static bool is_picture_ent(int i);
// The same, and past the last picture it goes round to the first, and the other way.
static int next_picture_wrap(int from, int dir) {
    int n = next_picture(from, dir);
    if (n != from) return n;
    for (int i = dir > 0 ? 0 : nents - 1; i >= 0 && i < nents; i += dir > 0 ? 1 : -1) if (is_picture_ent(i)) return i;
    return from;
}
static void thumbs_free(void) {
    if (tthumb) for (int i = 0; i < ntp; i++) free(tthumb[i]);
    free(tthumb); free(tfail); free(tpics); free(tscreen);
    tthumb = NULL; tfail = NULL; tpics = NULL; tscreen = NULL; ntp = 0;
}
static void thumbs_scroll_to_sel(void) {
    int row = tsel / TCOLS;
    if (row * TCH < toff) toff = row * TCH;
    if ((row + 1) * TCH > toff + 320) toff = (row + 1) * TCH - 320;
    int maxoff = ((ntp + TCOLS - 1) / TCOLS) * TCH - 320;
    if (toff > maxoff) toff = maxoff;
    if (toff < 0) toff = 0;
}
static void leave_picture(void) {
    slide.seconds = 0; slide_typing = false; slide.paused = false;
    imgview_close();
    if (from_thumbs && ntp) {
        for (int k = 0; k < ntp; k++) if (tpics[k] == pic_idx) tsel = k;
        thumbs_scroll_to_sel();
        state = ST_THUMBS;
    } else state = ST_LIST;
}
static bool thumbs_enter(int from_idx) {
    thumbs_free();
    int cnt = 0;
    for (int i = 0; i < nents; i++) if (!ents[i].dir && is_jpeg(ents[i].name)) cnt++;
    if (cnt == 0) return false;
    tpics = heap_caps_calloc((size_t)cnt, sizeof(int), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    tthumb = heap_caps_calloc((size_t)cnt, sizeof(uint16_t *), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    tfail = heap_caps_calloc((size_t)cnt, 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tpics || !tthumb || !tfail) { thumbs_free(); return false; }
    ntp = 0; tsel = 0;
    for (int i = 0; i < nents; i++) if (!ents[i].dir && is_jpeg(ents[i].name)) { if (i == from_idx) tsel = ntp; tpics[ntp++] = i; }
    toff = 0;
    thumbs_scroll_to_sel();
    display_set_scrollbar(0, 0, 0);
    state = ST_THUMBS;
    if (ntp) imgview_scan_start(cwd, ents[tpics[tsel]].name);   // quick copies for this folder start now, while the thumbnails fill in
    return true;
}
static void thumbs_leave(void) {
    if (ntp) bsel = tpics[tsel];
    thumbs_free();
    display_raw(false);
    state = ST_LIST;
}
// A folder that is mostly pictures opens as thumbnails by itself.
static void auto_thumbs(void) {
    int pics = 0;
    for (int i = 0; i < nents; i++) if (!ents[i].dir && is_jpeg(ents[i].name)) pics++;
    if (pics >= 4 && pics * 2 >= nents) thumbs_enter(-1);
}
static void thumbs_draw(void) {
    if (!tscreen) tscreen = heap_caps_malloc((size_t)480 * 320 * 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!tscreen) return;
    memset(tscreen, 0, (size_t)480 * 320 * 2);
    for (int i = 0; i < ntp; i++) {
        int cx = (i % TCOLS) * TCW, cy = (i / TCOLS) * TCH - toff;
        if (cy + TCH <= 0 || cy >= 320) continue;
        for (int y = 2; y < TCH - 2; y++) {
            int sy = cy + y;
            if (sy < 0 || sy >= 320) continue;
            uint16_t *dst = tscreen + (size_t)sy * 480 + cx + 2;
            if (tthumb[i]) {
                if (tlevel == 0) { if (y - 2 < TIH) memcpy(dst, tthumb[i] + (size_t)(y - 2) * TIW, TIW * 2); }
                else {   // smaller: the picked samples of the same little picture
                    int sy2 = (y - 2) * TIH / (TCH - 4);
                    for (int x = 0; x < TCW - 4; x++) dst[x] = tthumb[i][(size_t)sy2 * TIW + x * TIW / (TCW - 4)];
                }
            }
            else for (int x = 0; x < TCW - 4; x++) dst[x] = tfail[i] ? 0x0000 : 0x0821;   // dark gray while it waits, black when it could not be made
        }
        if (ents[tpics[i]].heart) imgview_draw_heart(tscreen, 480, 320, cx + TCW - 9 * (tlevel ? 1 : 2) - 6, cy + 6, tlevel ? 1 : 2);
        if (i == tsel) {   // a white frame around the selected one
            for (int x = 0; x < TCW; x++) for (int t = 0; t < 2; t++) {
                int yt = cy + t, yb = cy + TCH - 1 - t;
                if (yt >= 0 && yt < 320) tscreen[(size_t)yt * 480 + cx + x] = 0xFFFF;
                if (yb >= 0 && yb < 320) tscreen[(size_t)yb * 480 + cx + x] = 0xFFFF;
            }
            for (int y = 0; y < TCH; y++) for (int t = 0; t < 2; t++) {
                int sy = cy + y;
                if (sy < 0 || sy >= 320) continue;
                tscreen[(size_t)sy * 480 + cx + t] = 0xFFFF;
                tscreen[(size_t)sy * 480 + cx + TCW - 1 - t] = 0xFFFF;
            }
        }
    }
    display_raw(true);
    display_draw_pixels(0, 0, 480, 320, tscreen);
}
// Makes one thumbnail that is on screen and not made yet, the selected one first. True when it made one, so the screen is drawn again.
static bool thumbs_step(void) {
    int first = (toff / TCH) * TCOLS, last = ((toff + 319) / TCH + 1) * TCOLS;
    if (last > ntp) last = ntp;
    int pick = -1;
    if (tsel >= first && tsel < last && !tthumb[tsel] && !tfail[tsel]) pick = tsel;
    for (int i = first; pick < 0 && i < last; i++) if (!tthumb[i] && !tfail[i]) pick = i;
    if (pick < 0) return false;
    int made = 0;
    for (int i = 0; i < ntp; i++) if (tthumb[i]) made++;
    int keep = last - first > TMAX_KEEP ? last - first : TMAX_KEEP;
    if (made >= keep) {   // retain visible thumbnails and only a small margin around them
        int far = -1, fd = -1, mid = (first + last) / 2;
        for (int i = 0; i < ntp; i++) if (tthumb[i] && abs(i - mid) > fd) { fd = abs(i - mid); far = i; }
        if (far >= 0) { free(tthumb[far]); tthumb[far] = NULL; }
    }
    char p[400];
    snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[tpics[pick]].name);
    tthumb[pick] = imgview_thumb(p, TIW, TIH);
    if (!tthumb[pick]) tfail[pick] = 1;
    return true;
}
// ---------- deleting a photo ----------
static char noask[8][260]; static int nnoask;   // folders where the question is not asked again, until the Casio restarts
static bool noask_here(void) { for (int i = 0; i < nnoask; i++) if (!strcmp(noask[i], cwd)) return true; return false; }
static void noask_add(void) { if (!noask_here() && nnoask < 8) snprintf(noask[nnoask++], sizeof noask[0], "%s", cwd); }
static int pdel_idx; static bool pdel_from_thumbs, pdel_was_thumbs;
static bool is_picture_ent(int i) { return i >= 0 && i < nents && !ents[i].dir && is_jpeg(ents[i].name); }
static void thumbs_remove(int ents_idx) {
    int k = -1;
    for (int i = 0; i < ntp; i++) if (tpics[i] == ents_idx) k = i;
    if (k < 0) return;
    free(tthumb[k]);
    for (int i = k; i < ntp - 1; i++) { tpics[i] = tpics[i + 1]; tthumb[i] = tthumb[i + 1]; tfail[i] = tfail[i + 1]; }
    ntp--;
    for (int i = 0; i < ntp; i++) if (tpics[i] > ents_idx) tpics[i]--;
    if (tsel >= ntp) tsel = ntp - 1;
    if (tsel < 0) tsel = 0;
}
static void do_delete(int idx, bool from_thumbs_view) {
    char p[400], name[64];
    snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[idx].name);
    snprintf(name, sizeof name, "%s", ents[idx].name);
    if (ents[idx].heart) hearts_toggle(idx);   // out of hearts.txt first
    imgview_forget(p);
    if (remove(p) != 0) { state = ST_LIST; msg_show("%s could not be deleted.", name); return; }
    for (int i = idx; i < nents - 1; i++) ents[i] = ents[i + 1];
    nents--;
    if (bsel >= nents) bsel = nents ? nents - 1 : 0;
    thumbs_remove(idx);
    if (from_thumbs_view) { if (ntp == 0) thumbs_leave(); else { state = ST_THUMBS; thumbs_scroll_to_sel(); } return; }
    // from the viewer: on to the next photo, at the same zoom and place
    int n = idx;
    while (n < nents && !is_picture_ent(n)) n++;
    if (n >= nents) { n = idx - 1; while (n >= 0 && !is_picture_ent(n)) n--; }
    if (n < 0) { if (ntp) thumbs_leave(); state = ST_LIST; return; }
    pic_idx = n; bsel = n; state = ST_PICTURE; from_thumbs = pdel_was_thumbs && ntp > 0;
    if (!show_picture_dir(n, true, 1)) { leave_picture(); msg_show("%s", imgview_error()); }
}
static void request_delete(int idx, bool from_thumbs_view) {
    slide.seconds = 0;   // a slide show stops for the question
    pdel_idx = idx; pdel_from_thumbs = from_thumbs_view; pdel_was_thumbs = from_thumbs;
    if (!from_thumbs_view) { imgview_stash(); imgview_close(); }
    else display_raw(false);
    if (noask_here()) { do_delete(idx, from_thumbs_view); return; }
    state = ST_PDEL;
}

static void go_up(void) {
    if (!strcmp(cwd, ROOT)) { quit_app = APP_BACK; return; }   // Esc at the top of the card leaves the file manager
    char *s = strrchr(cwd, '/');
    if (s && s > cwd) { *s = 0; browse(cwd); auto_thumbs(); }
}
static bool rm_tree(const char *path) {   // a file, or a folder with everything in it
    struct stat st;
    if (stat(path, &st) != 0) return false;
    if (!S_ISDIR(st.st_mode)) return unlink(path) == 0;
    DIR *d = opendir(path);
    if (!d) return false;
    struct dirent *e;
    bool ok = true;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[400];
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        if (!rm_tree(p)) ok = false;
    }
    closedir(d);
    return ok && rmdir(path) == 0;
}

// ---------- drawing ----------
static void draw_screen(void) {
    clear();
    char b[320];
    if (state == ST_CONFIRM) {
        header("Delete");
        snprintf(b, sizeof b, "Delete %s%s?", del_name, del_dir ? " and everything in it" : "");
        int r = put_flow(2, 1, b, ATTR_BOLD);
        put_flow(r + 1, 1, "This cannot be undone.", 0);
        footer("y deletes it   any other key cancels");
        return;
    }
    if (state == ST_PDEL) {
        header("Delete");
        snprintf(b, sizeof b, "Delete %s?", ents[pdel_idx].name);
        int r = put_flow(2, 1, b, ATTR_BOLD);
        put_flow(r + 1, 3, "y   Yes", 0);
        put_flow(r + 2, 3, "a   Yes, and stop asking in this folder", 0);
        put_flow(r + 3, 3, "Esc   No", 0);
        footer("It asks again after a restart");
        return;
    }
    if (state == ST_VPW || state == ST_VNEW || state == ST_VNEW2) {
        header(state == ST_VPW ? "Password" : state == ST_VNEW ? "New password" : "Repeat it");
        char stars[64] = "";
        for (int i = 0; i < vpwl && i < 40; i++) stars[i] = '*';
        snprintf(b, sizeof b, " %s_", stars);
        put(3, 1, b, ATTR_BOLD);
        if (vmsg[0]) put_flow(5, 1, vmsg, 0);
        footer("Enter  Esc");
        return;
    }
    if (state == ST_VERASE) {
        header("Erase");
        put_flow(2, 1, "Erase everything in it and choose a new password?", ATTR_BOLD);
        footer("y erases   any other key cancels");
        return;
    }
    if (state == ST_VRECV) {
        header("Receive");
        if (vurl[0]) { put_flow(2, 1, "On the computer, open:", 0); put_flow(4, 1, vurl, ATTR_BOLD); put_flow(7, 1, "Then drop files on the page.", 0); }
        else put_flow(2, 1, "No address on the home Wi-Fi. Turn on Wi-Fi, Web admin and its Home Wi-Fi switch.", 0);
        footer("Esc stops");
        return;
    }
    if (state == ST_NEWDIR) {
        header("New folder");
        put(2, 1, "Name for the new folder:", 0);
        snprintf(b, sizeof b, " %s_", nd_buf);
        put(3, 1, b, ATTR_BOLD);
        footer("Enter makes it   Esc cancels");
        return;
    }
    if (state == ST_EDIT) { edit_draw(scr, cols, rows); return; }
    if (state == ST_NEWFILE) {
        header("New text file");
        put(2, 1, "Name for the new file:", 0);
        snprintf(b, sizeof b, " %s_", nd_buf);
        put(3, 1, b, ATTR_BOLD);
        put_flow(5, 1, "Without a dot in the name it becomes a .txt file.", 0);
        footer("Enter makes it and opens it   Esc cancels");
        return;
    }
    if (state == ST_NOCARD) {
        header("Files");
        put_flow(2, 1, ejected ? "The card is safe to take out. Put a card in and press Enter." : sdcard_problem() == 2 ? "This card could not be read. Put another card in, or go back." : "No card. Put a card in and it opens by itself.", ATTR_BOLD);
        int r = 5;
        static const char *const OPT[] = {"Look for the card again", "Back", "Back to the terminal (restarts)", "Open the loader (restarts)"};
        int nopt = sound_handler ? 4 : 3;   // the terminal needs a restart only from the Library
        for (int i = 0; i < nopt; i++) {
            const char *label = (i == 2 && !sound_handler) ? OPT[3] : OPT[i];
            put(r + i, 2, label, 0);
            if (i == nc_sel) rowattr(r + i, ATTR_REVERSE);
        }
        footer("Up Down move   Enter chooses   Esc or GUI goes back");
        return;
    }
    if (state == ST_MSG) {
        header("Files");
        put_flow(2, 1, msg_text, 0);
        footer("Any key to go on");
        return;
    }
    if (in_vault()) snprintf(b, sizeof b, "Vault  %.200s", cwd + strlen(VAULT_MOUNT));
    else snprintf(b, sizeof b, "Files  %.200s", cwd + strlen(ROOT));
    header(b);
    const char *hint = state == ST_POPUP ? "Enter picks  Esc closes" : list_incomplete ? "Partial list: low memory  Esc up  m menu" : "Enter open  d delete  Esc up  m menu";
    last_foot_n = foot_n_for(hint);
    int visible = rows - 1 - last_foot_n;
    fix_top(bsel, &btop, visible, nents);
    display_set_scrollbar(btop, visible, nents);
    int below = 1 + (nents < visible ? nents : visible) + 1;   // the first row under the list
    if (!sdcard_ok()) put_flow(below, 1, "No card, or it could not be read.", 0);
    else if (nents == 0) put_flow(2, 1, list_incomplete ? "Folder could not be read. Try closing and reopening Files." : "Nothing here.", ATTR_BOLD);
    for (int i = 0; i < visible && btop + i < nents; i++) {
        ent_t *x = &ents[btop + i];
        app_icon_t ic = x->dir ? IC_FOLDER : is_jpeg(x->name) ? IC_PICTURE : is_sound(x->name) ? IC_SOUND : IC_FILE;
        if (x->dir) snprintf(b, sizeof b, "%.200s", x->name);
        else if (x->size >= 1024 * 1024) snprintf(b, sizeof b, "%.200s  (%.1f MB)", x->name, x->size / 1048576.0);
        else snprintf(b, sizeof b, "%.200s  (%ld KB)", x->name, (x->size + 1023) / 1024);
        put(1 + i, ICON_COLS, b, 0);
        bool picked = btop + i == bsel && state != ST_POPUP;
        if (x->heart) {   // hearted pictures show a heart after the size, red unless the row is the selected one
            int hc = ICON_COLS + (int)strlen(b) + 1;
            if (hc >= TC) hc = TC - 1;
            terminal_cell_t *hcell = &scr[(1 + i) * cols + hc];
            hcell->cp = 0x2665; hcell->attrs = ATTR_BOLD;
            if (!picked) hcell->fg_color = RGB565(255, 64, 96);
        }
        if (picked) rowattr(1 + i, ATTR_REVERSE);
        app_icon_put(scr, cols, rows, 1 + i, 1, ic, picked ? ATTR_REVERSE : 0);
    }
    if (state == ST_POPUP) popup_draw(scr, cols, rows, last_foot_n, &pop);
    footer(hint);
}
static void draw(void) {
    if (!back_buf || state == ST_PICTURE || state == ST_THUMBS) return;
    terminal_cell_t *live = scr;
    scr = back_buf;
    draw_screen();
    scr = live;
    memcpy(live, back_buf, (size_t)cols * rows * sizeof *scr);
}

// ---------- keys ----------
static void to_loader(void) {
    display_busy_mark();   // first thing, so the press is answered at once
    esp_ota_set_boot_partition(esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, NULL));
    esp_restart();
}
static char edit_name[64];
static void reselect(const char *name) {
    for (int i = 0; i < nents; i++) if (!strcmp(ents[i].name, name)) { bsel = i; return; }
}
// The text editor is loaded when a file is opened in it and freed when it closes, nothing of it stays in memory between edits.
static void edit_launch(const char *full) {
    char err[120];
    const char *b = strrchr(full, '/');
    snprintf(edit_name, sizeof edit_name, "%s", b ? b + 1 : full);
    if (!edit_open(full, err, sizeof err)) { msg_show("%s", err); return; }
    state = ST_EDIT;
}
static void edit_finished(void) {   // back to the list with the file that was edited selected, its size may have changed
    state = ST_LIST;
    browse(cwd);
    reselect(edit_name);
}
static void key_list(uint16_t code) {
    char c = a11_hid_to_char(code, shift, false);
    if (ctrl && alt && code == 22) { vault_from_start = false; vault_begin(); return; }   // Ctrl Alt S
    if (in_vault() && (c == 'x' || c == 'p' || c == 'n' || c == 'c')) return;   // the vault is read, deleted from and filled from the computer only
    if (in_vault() && c == 'z') { state = ST_VERASE; return; }
    if (in_vault() && c == 'r') {
        if (!receive_handler) {
            msg_show("%s", "Receive files is in Terminal. Open Terminal, GUI then Files, press Ctrl Alt S to unlock the vault, then m and Receive files.");
            return;
        }
        const char *u = receive_handler(true);
        snprintf(vurl, sizeof vurl, "%s", u ? u : "");
        state = ST_VRECV;
        return;
    }
    if (alt && code == HID_UP) code = HID_PGUP;       // Alt with Up and Down is a page, with Left and Right the start and the end
    else if (alt && code == HID_DOWN) code = HID_PGDN;
    else if (alt && code == HID_LEFT) { bsel = 0; return; }
    else if (alt && code == HID_RIGHT) { bsel = nents ? nents - 1 : 0; return; }
    int vis = rows - 1 - last_foot_n;
    if (code == HID_UP && bsel > 0) bsel--;
    else if (code == HID_DOWN && bsel + 1 < nents) bsel++;
    else if (code == HID_PGUP) bsel = bsel > vis ? bsel - vis : 0;
    else if (code == HID_PGDN) bsel = bsel + vis < nents ? bsel + vis : (nents ? nents - 1 : 0);
    else if (code == HID_ENTER && nents && ents[bsel].dir) { char p[400]; snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[bsel].name); browse(p); auto_thumbs(); }
    else if (c == 'v') thumbs_enter(nents ? bsel : -1);
    else if (c == 'm') popup_open_list();
    else if (c == 'c') camera_here();
    else if (code == HID_ENTER && nents && is_jpeg(ents[bsel].name)) {
        pic_idx = bsel;
        state = ST_PICTURE;
        if (!show_picture(bsel)) { leave_picture(); msg_show("%s", imgview_error()); }
    }
    else if (code == HID_ENTER && nents && is_sound(ents[bsel].name) && sound_handler) {
        char p[400];
        snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[bsel].name);
        sound_handler(p);   // the player runs, and when it returns the file list comes back
        font_idx = settings_get("font", font_idx);
        display_set_font(font_idx, &cols, &rows);
        scr_alloc();
    }
    else if (code == HID_ENTER && nents && is_doc(ents[bsel].name) && enter_edits()) {   // Mode 1 has no reader, and the Library can be set to the editor
        char p[400];
        snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[bsel].name);
        edit_launch(p);
    }
    else if (code == HID_ENTER && nents && is_doc(ents[bsel].name)) {
        snprintf(pending_doc, sizeof pending_doc, "%.255s/%.100s", cwd, ents[bsel].name);
        quit_app = APP_BACK;   // the reader shows it and comes back here when it is closed
    }
    else if (code == HID_ENTER && nents) msg_show("%s is not a kind of file this can open.", ents[bsel].name);
    else if (c == 'u') {   // takes away the quick copies and thumbnails, they are made again when pictures are looked at
        size_t freed = 0;
        int cnt = imgview_cache_purge(&freed);
        char sz[24], m[80];
        size_text(freed, true, sz, sizeof sz);
        snprintf(m, sizeof m, "Picture cache purged, %d files and %s freed.", cnt, sz);
        msg_show("%s", m);
    }
    else if (c == 'e') { ejected = true; sdcard_unmount(); nc_sel = 0; state = ST_NOCARD; }   // lets go of the card so it can be taken out safely
    else if (code == HID_ESC || (code == HID_BACKSPACE && !ctrl)) go_up();
    else if ((c == 'd' || (ctrl && code == HID_BACKSPACE)) && nents) {
        snprintf(del_name, sizeof del_name, "%s", ents[bsel].name);
        snprintf(del_path, sizeof del_path, "%.255s/%.63s", cwd, ents[bsel].name);
        del_dir = ents[bsel].dir;
        state = ST_CONFIRM;
    }
    else if (c == 'x' && nents) { snprintf(cut_path, sizeof cut_path, "%.255s/%.63s", cwd, ents[bsel].name); }
    else if (c == 'p' && cut_path[0]) {
        const char *base = strrchr(cut_path, '/');
        base = base ? base + 1 : cut_path;
        char dst[400];
        snprintf(dst, sizeof dst, "%.255s/%.63s", cwd, base);
        struct stat st;
        if (!strcmp(dst, cut_path)) cut_path[0] = 0;
        else if (strncmp(dst, cut_path, strlen(cut_path)) == 0 && dst[strlen(cut_path)] == '/') msg_show("A folder cannot be moved into itself.", NULL);
        else if (stat(dst, &st) == 0) msg_show("There is already something called %s here. Nothing was moved.", base);
        else if (rename(cut_path, dst) == 0) { cut_path[0] = 0; browse(cwd); }
        else msg_show("Could not move %s.", base);
    }
    else if (c == 'n') { nd_buf[0] = 0; state = ST_NEWDIR; }
    else if (c == 'o' && has_reader()) {   // what Enter does on a text file
        bool now = settings_get("fm_enter_edit", 0) == 0;
        settings_set("fm_enter_edit", now);
        msg_show(now ? "Enter now opens text files in the editor." : "Enter now opens text files in the reader.", NULL);
    }
    else if (c == 't') { nd_buf[0] = 0; state = ST_NEWFILE; }
    else if (c == 'i' && nents && !ents[bsel].dir) {
        char p[400];
        snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[bsel].name);
        if (is_jpeg(ents[bsel].name) || is_sound(ents[bsel].name)) msg_show("%s is not a text file.", ents[bsel].name);
        else edit_launch(p);
    }
}
static void vault_leave(void) {
    state = ST_LIST;
    if (vault_from_start) { vault_from_start = false; quit_app = APP_BACK; }
    else browse(in_vault() && !vault_unlocked() ? ROOT : cwd);
}
static void draw(void);
static void key_vault(uint16_t code) {
    char c = a11_hid_to_char(code, shift, false);
    if (code == HID_ESC) { vault_leave(); return; }
    if (code == HID_BACKSPACE) { if (vpwl) vpw[--vpwl] = 0; vmsg[0] = 0; return; }
    if (code == HID_ENTER) {
        vmsg[0] = 0;
        if (state == ST_VPW) {
            snprintf(vmsg, sizeof vmsg, "...");
            draw();   // checking the password takes a moment
            bool ok = vault_unlock(vpw);
            memset(vpw, 0, sizeof vpw); vpwl = 0;
            if (ok) { browse(VAULT_MOUNT); state = ST_LIST; vmsg[0] = 0; }
            else snprintf(vmsg, sizeof vmsg, "%s", vault_last_error() ? vault_last_error() : "Could not unlock. Check password and card.");
        } else if (state == ST_VNEW) {
            if (vpwl < 8) snprintf(vmsg, sizeof vmsg, "At least 8 characters.");
            else { memcpy(vpw1, vpw, sizeof vpw); memset(vpw, 0, sizeof vpw); vpwl = 0; state = ST_VNEW2; }
        } else {
            if (strcmp(vpw, vpw1)) { memset(vpw, 0, sizeof vpw); memset(vpw1, 0, sizeof vpw1); vpwl = 0; state = ST_VNEW; snprintf(vmsg, sizeof vmsg, "Not the same. Start again."); }
            else {
                snprintf(vmsg, sizeof vmsg, "...");
                draw();
                bool ok = vault_create(vpw);
                memset(vpw, 0, sizeof vpw); memset(vpw1, 0, sizeof vpw1); vpwl = 0;
                if (ok) { browse(VAULT_MOUNT); state = ST_LIST; vmsg[0] = 0; }
                else { state = ST_VNEW; snprintf(vmsg, sizeof vmsg, "Could not create vault. Check card and free memory."); }
            }
        }
        return;
    }
    if (c >= 32 && c < 127 && vpwl < 60) { vpw[vpwl++] = c; vpw[vpwl] = 0; vmsg[0] = 0; }
}
static void key_newdir(uint16_t code) {
    char c = a11_hid_to_char(code, shift, false);
    size_t n = strlen(nd_buf);
    if (code == HID_ESC) state = ST_LIST;
    else if (code == HID_BACKSPACE) { if (n) nd_buf[n - 1] = 0; }
    else if (code == HID_ENTER) {
        if (!n) { state = ST_LIST; return; }
        char p[400];
        snprintf(p, sizeof p, "%.255s/%s", cwd, nd_buf);
        struct stat st;
        if (stat(p, &st) == 0) msg_show("There is already something called %s here.", nd_buf);
        else if (mkdir(p, 0777) == 0) { state = ST_LIST; browse(cwd); }
        else msg_show("Could not make %s.", nd_buf);
    }
    else if (c >= 32 && c < 127 && c != '/' && c != '\\' && c != ':' && c != '*' && c != '?' && c != '"' && c != '<' && c != '>' && c != '|' && n < sizeof nd_buf - 1) { nd_buf[n] = c; nd_buf[n + 1] = 0; }
}
static void key_newfile(uint16_t code) {
    char c = a11_hid_to_char(code, shift, false);
    size_t n = strlen(nd_buf);
    if (code == HID_ESC) state = ST_LIST;
    else if (code == HID_BACKSPACE) { if (n) nd_buf[n - 1] = 0; }
    else if (code == HID_ENTER) {
        if (!n) { state = ST_LIST; return; }
        char name[64];
        snprintf(name, sizeof name, "%s%s", nd_buf, strchr(nd_buf, '.') ? "" : ".txt");   // no dot in the name, so it becomes a .txt
        char p[400];
        snprintf(p, sizeof p, "%.255s/%s", cwd, name);
        struct stat st;
        if (stat(p, &st) == 0) { msg_show("There is already something called %s here.", name); return; }
        if (in_vault()) {   // an empty file made inside the vault, it is encrypted like the others
            vf_t *vf = vault_put_begin(p + strlen(VAULT_MOUNT) + 1);
            if (!vf || !vault_put_end(vf, true)) { msg_show("Could not make %s.", name); return; }
        } else {
            FILE *f = fopen(p, "wb");
            if (!f) { msg_show("Could not make %s.", name); return; }
            fclose(f);
        }
        state = ST_LIST;
        browse(cwd);
        reselect(name);
        edit_launch(p);
    }
    else if (c >= 32 && c < 127 && c != '/' && c != '\\' && c != ':' && c != '*' && c != '?' && c != '"' && c != '<' && c != '>' && c != '|' && n < sizeof nd_buf - 1) { nd_buf[n] = c; nd_buf[n + 1] = 0; }
}
static void handle_key(a11_event_t ev) {
    uint16_t code = ev.code;
    if (code == A11_HID_CAPS_LOCK) code = A11_HID_LEFT_CTRL;
    if (code == A11_HID_LEFT_SHIFT) { shift = ev.down; if (ev.down) gui_tap = false; return; }
    if (code == A11_HID_LEFT_CTRL) { ctrl = ev.down; if (ev.down) gui_tap = false; return; }
    if (code == A11_HID_LEFT_ALT) { alt = ev.down; if (ev.down) gui_tap = false; return; }
    if (code == A11_HID_LEFT_GUI) {
        gui = ev.down;
        if (ev.down) gui_tap = true;
        else if (gui_tap) {   // GUI on its own opens the GUI menu, and again closes it. Esc is the way back.
            gui_tap = false;
            if (state == ST_EDIT && edit_dirty()) { edit_note("Save or close first, then open the GUI menu"); return; }
            if (menu_handler) {
                bool was_pic = state == ST_PICTURE;
                app_exit_t r = menu_handler();
                font_idx = settings_get("font", font_idx);
                display_set_font(font_idx, &cols, &rows);
                scr_alloc();
                if (r != APP_NONE) quit_app = r;
                else if (was_pic) imgview_redraw();
                else if (state == ST_THUMBS) { display_raw(true); thumbs_draw(); }
            } else quit_app = APP_BACK;
        }
        return;
    }
    if (!ev.down) return;
    gui_tap = false;
    if (code == A11_KEY_OFF) {
        if (state == ST_EDIT) {   // unsaved text is asked about first
            if (edit_sleep() == EDIT_CLOSED_SLEEP) { camera_note_place(true); quit_app = APP_SLEEP; }
            return;
        }
        camera_note_place(true); quit_app = APP_SLEEP; return;
    }
    if (app_bright_wake(&bright_idx, code)) return;   // with the backlight off the first key only turns it on
    if (code == A11_KEY_BACKLIGHT) { app_bright_button(&bright_idx, ctrl); return; }
    if (gui && code == HID_ESC && !(state == ST_EDIT && edit_dirty())) to_loader();   // not with unsaved text, GUI and Esc held still goes to the loader
    if (ctrl && state != ST_PICTURE && (code == HID_MINUS || code == HID_EQUALS)) { apply_font(font_idx + (code == HID_EQUALS ? 1 : -1)); if (state == ST_LIST) browse(cwd); return; }
    switch (state) {
        case ST_LIST: key_list(code); break;
        case ST_NEWDIR: key_newdir(code); break;
        case ST_NEWFILE: key_newfile(code); break;
        case ST_EDIT: {
            edit_res_t r = edit_key(code, shift, ctrl, alt);
            if (r == EDIT_CLOSED_SLEEP) { edit_finished(); camera_note_place(true); quit_app = APP_SLEEP; }
            else if (r == EDIT_CLOSED || !edit_active()) edit_finished();
            break;
        }
        case ST_VPW: case ST_VNEW: case ST_VNEW2: key_vault(code); break;
        case ST_VERASE:
            if (a11_hid_to_char(code, false, false) == 'y') { vault_lock(); vault_begin(); state = ST_VNEW; vault_from_start = false; snprintf(vmsg, sizeof vmsg, "Everything in it will be erased."); }
            else state = ST_LIST;
            break;
        case ST_VRECV:
            if (code == HID_ESC || code == HID_ENTER) { if (receive_handler) receive_handler(false); state = ST_LIST; browse(cwd); }
            break;
        case ST_POPUP: {
            if (alt && code == HID_UP) code = HID_PGUP; else if (alt && code == HID_DOWN) code = HID_PGDN;
            int r = popup_key(&pop, code, a11_hid_to_char(code, false, false));
            if (r == POPUP_OPEN) break;
            state = ST_LIST;
            if (r == POP_BACK) quit_app = APP_BACK;
            else if (r >= 'a' && r <= 'z') key_list((uint16_t)(4 + (r - 'a')));   // the same as pressing the key
            break;
        }
        case ST_MSG: state = msg_back; msg_back = ST_LIST; break;
        case ST_NOCARD: {
            int nopt = sound_handler ? 4 : 3;
            if (code == HID_ESC) quit_app = APP_BACK;
            else if (code == HID_UP) nc_sel = nc_sel > 0 ? nc_sel - 1 : nopt - 1;
            else if (code == HID_DOWN) nc_sel = nc_sel + 1 < nopt ? nc_sel + 1 : 0;
            else if (code == HID_ENTER) {
                int pick = (!sound_handler && nc_sel == 2) ? 3 : nc_sel;   // without the Library the third row is the loader
                if (pick == 0) { ejected = false; sdcard_mount_async(); }     // look again now
                else if (pick == 1) quit_app = APP_BACK;
                else if (pick == 2) { if (!app_switch("mode1")) quit_app = APP_BACK; }
                else to_loader();
            }
            break;
        }
        case ST_THUMBS: {
            char tc = a11_hid_to_char(code, shift, false);
            // Alt or Ctrl with Up and Down is a page, Alt with Left and Right is the start and the end, as everywhere else
            if (ctrl && (code == HID_DOWN || code == HID_UP || code == HID_ENTER)) {   // the size of the thumbnails: two steps smaller, and back
                if (code == HID_DOWN && tlevel < 2) tlevel++;
                else if (code == HID_UP && tlevel > 0) tlevel--;
                else if (code == HID_ENTER) tlevel = (tlevel + 1) % 3;
                thumbs_scroll_to_sel();
                break;
            }
            if (alt && code == HID_UP) code = HID_PGUP;
            else if (alt && code == HID_DOWN) code = HID_PGDN;
            else if (alt && code == HID_LEFT) { tsel = 0; thumbs_scroll_to_sel(); break; }
            else if (alt && code == HID_RIGHT) { tsel = ntp ? ntp - 1 : 0; thumbs_scroll_to_sel(); break; }
            else if (shift && (code == HID_LEFT || code == HID_RIGHT)) {   // on to the next picture with a heart
                int dir = code == HID_RIGHT ? 1 : -1;
                for (int k = tsel + dir; k >= 0 && k < ntp; k += dir) if (ents[tpics[k]].heart) { tsel = k; break; }
                thumbs_scroll_to_sel();
                break;
            }
            if (ctrl && code == HID_BACKSPACE) { if (ntp) request_delete(tpics[tsel], true); break; }
            if (code == HID_SPACE) { if (ntp) hearts_toggle(tpics[tsel]); break; }   // hearts work here too
            if (tc == 'c') { camera_here(); break; }
            if (code == HID_LEFT) tsel = tsel > 0 ? tsel - 1 : ntp - 1;               // the ends loop round
            else if (code == HID_RIGHT) tsel = tsel + 1 < ntp ? tsel + 1 : 0;
            else if (code == HID_UP) {
                if (tsel >= TCOLS) tsel -= TCOLS;
                else { int last = ((ntp - 1) / TCOLS) * TCOLS + tsel; tsel = last < ntp ? last : ntp - 1; }   // from the top row to the bottom, same column when there is one
            }
            else if (code == HID_DOWN) {
                if (tsel + TCOLS < ntp) tsel += TCOLS;
                else if (tsel < ((ntp - 1) / TCOLS) * TCOLS) tsel = ntp - 1;   // a short last row
                else tsel %= TCOLS;                                              // from the bottom row to the top
            }
            else if (code == HID_PGUP) tsel = tsel >= 12 ? tsel - 12 : 0;
            else if (code == HID_PGDN) tsel = tsel + 12 < ntp ? tsel + 12 : ntp - 1;
            else if (code == HID_ENTER) {
                pic_idx = tpics[tsel]; from_thumbs = true; state = ST_PICTURE;
                if (!show_picture(pic_idx)) { from_thumbs = false; imgview_close(); thumbs_leave(); msg_show("%s", imgview_error()); }
            }
            else if (code == HID_ESC || code == HID_BACKSPACE || tc == 'v') { thumbs_leave(); break; }
            thumbs_scroll_to_sel();
            break;
        }
        case ST_PICTURE: {
            char dg = a11_hid_to_char(code, false, false);
            if (slide_typing) {   // their own time: digits, then s for seconds or m for minutes (Enter is seconds), Esc leaves
                if (dg >= '0' && dg <= '9') { if (slide_len < 5) { slide_buf[slide_len++] = dg; slide_buf[slide_len] = 0; } slide_prompt(); }
                else if (code == HID_BACKSPACE) { if (slide_len) slide_buf[--slide_len] = 0; slide_prompt(); }
                else if ((dg == 's' || dg == 'm' || code == HID_ENTER) && slide_len) {
                    long v = atol(slide_buf) * (dg == 'm' ? 60 : 1);
                    if (v < 1) v = 1;
                    if (v > 86400) v = 86400;
                    slide_typing = false;
                    settings_set("slidesecs", (int32_t)v);   // kept for next time
                    slide_start((int)v);
                }
                else if (code == HID_ESC) { slide_typing = false; imgview_redraw(); }
                break;
            }
            if (dg >= '0' && dg <= '9') {   // 1 to 9 start a slide show with that many seconds between pictures, Ctrl with 1 to 9 is that many tens of minutes, 0 stops it
                if (dg == '0') { slide.seconds = 0; slide.paused = false; imgview_note("||"); }
                else slide_start(ctrl ? (dg - '0') * 600 : dg - '0');
                break;
            }
            if (dg == 't' || dg == 's') {   // T asks for their own time and keeps it, S plays the slide show again with the kept time
                int saved = settings_get("slidesecs", 0);
                if (dg == 's' && saved > 0) { slide_start(saved); break; }
                slide_typing = true; slide_len = 0; slide_buf[0] = 0; slide_prompt();
                break;
            }
            if (in_vault() && code == HID_SPACE) {
                if (app_slideshow_pause(&slide, esp_timer_get_time())) {
                    imgview_note(slide.paused ? "||" : ">");
                }
                break;
            }
            if ((code == HID_LEFT || code == HID_RIGHT) && (alt || shift) && !ctrl) {   // Alt: the first or the last picture. Shift: the next picture with a heart.
                int dir = code == HID_RIGHT ? 1 : -1, n = -1;
                if (alt) { for (int i = dir > 0 ? nents - 1 : 0; i >= 0 && i < nents; i += dir > 0 ? -1 : 1) if (is_picture_ent(i)) { n = i; break; } }
                else {
                    for (int i = pic_idx + dir; i >= 0 && i < nents; i += dir) if (is_picture_ent(i) && ents[i].heart) { n = i; break; }
                    if (n < 0) { imgview_note("^ 0"); break; }   // none that way
                }
                if (n >= 0 && n != pic_idx) {
                    pic_idx = n; bsel = n;
                    if (!show_picture_dir(n, true, dir)) { leave_picture(); msg_show("%s", imgview_error()); }
                    if (slide.seconds) slide.next_us = esp_timer_get_time() + (int64_t)slide.seconds * 1000000;
                }
                break;
            }
            iv_action_t act = imgview_key2(code, ctrl, alt);
            if (act == IV_NEXT || act == IV_PREV) {
                int dir = act == IV_PREV ? -1 : 1;
                int n = next_picture_wrap(pic_idx, dir);
                for (int more = queued_flips(code); more > 0 && n != pic_idx; more--) { int m = next_picture_wrap(n, dir); if (m == n) break; n = m; }   // pressed again before this one showed: go past
                if (n != pic_idx) { pic_idx = n; bsel = n; if (!show_picture_dir(n, true, dir)) { leave_picture(); msg_show("%s", imgview_error()); } }
                if (slide.seconds) slide.next_us = esp_timer_get_time() + (int64_t)slide.seconds * 1000000;   // a flip by hand starts the wait again
            }
            else if (act == IV_HEART) { hearts_toggle(pic_idx); imgview_set_heart(ents[pic_idx].heart); }
            else if (act == IV_DELETE) request_delete(pic_idx, false);
            else if (act == IV_CLOSE) { leave_picture(); from_thumbs = from_thumbs && state == ST_THUMBS; }
            break;
        }
        case ST_PDEL: {
            char dc = a11_hid_to_char(code, false, false);
            if (dc == 'y' || dc == 'a') { if (dc == 'a') noask_add(); do_delete(pdel_idx, pdel_from_thumbs); }
            else {   // anything else keeps the photo
                if (pdel_from_thumbs) state = ST_THUMBS;
                else { state = ST_PICTURE; from_thumbs = pdel_was_thumbs; if (!show_picture_dir(pdel_idx, true, 1)) { leave_picture(); msg_show("%s", imgview_error()); } }
            }
            break;
        }
        case ST_CONFIRM:
            if (a11_hid_to_char(code, false, false) == 'y') {
                bool ok = rm_tree(del_path);
                state = ST_LIST;
                browse(cwd);
                if (!ok) msg_show("Some of %s could not be deleted.", del_name);
            } else state = ST_LIST;
            break;
    }
}
static void handle_touch(touch_event_t te) {
    static int start_y;
    int cw, ch;
    display_cell_size(&cw, &ch);
    if (state == ST_PICTURE) { if (imgview_touch2(te, ctrl) == IV_CLOSE) leave_picture(); return; }
    if (state == ST_EDIT) {
        edit_res_t r = edit_touch(te, cw, ch);
        if (r != EDIT_KEEP || !edit_active()) edit_finished();
        return;
    }
    if (state == ST_THUMBS) {   // drag to scroll under the finger, tap to open
        static int x0, y0, off0; static bool moved;
        if (te.type == TOUCH_DOWN) { x0 = te.x; y0 = te.y; off0 = toff; moved = false; }
        else if (te.type == TOUCH_MOVE) {
            if (abs(te.y - y0) > 10 || abs(te.x - x0) > 10) moved = true;
            if (moved) {
                int maxoff = ((ntp + TCOLS - 1) / TCOLS) * TCH - 320;
                toff = off0 - (te.y - y0);
                if (toff > maxoff) toff = maxoff;
                if (toff < 0) toff = 0;
            }
        } else if (te.type == TOUCH_UP && !moved) {
            int col = x0 / TCW, row = (y0 + toff) / TCH, i = row * TCOLS + col;
            if (col < TCOLS && i >= 0 && i < ntp) {
                tsel = i; pic_idx = tpics[i]; from_thumbs = true; state = ST_PICTURE;
                if (!show_picture(pic_idx)) { from_thumbs = false; imgview_close(); thumbs_leave(); msg_show("%s", imgview_error()); }
            }
        }
        return;
    }
    if (state == ST_POPUP) {   // touching a choice picks it, touching outside the box closes it
        if (te.type == TOUCH_UP) {
            int r = popup_tap(&pop, te.x / cw, te.y / ch);
            if (r == POPUP_OPEN) return;
            state = ST_LIST;
            if (r == POP_BACK) quit_app = APP_BACK;
            else if (r >= 'a' && r <= 'z') key_list((uint16_t)(4 + (r - 'a')));
        }
        return;
    }
    if (te.type == TOUCH_DOWN) { start_y = te.y; return; }
    if (te.type == TOUCH_UP && abs(te.y - start_y) < 8 && state == ST_LIST && te.y / ch >= rows - last_foot_n) { popup_open_list(); return; }   // the line of keys at the bottom is a button for the menu
    if (te.type == TOUCH_UP && abs(te.y - start_y) < 8 && state == ST_LIST) {
        int r = te.y / ch - 1;
        if (r >= 0 && btop + r < nents) {
            bsel = btop + r;
            if (ents[bsel].dir) { char p[400]; snprintf(p, sizeof p, "%.255s/%.100s", cwd, ents[bsel].name); browse(p); }
        }
    }
}

static bool ejected_hold(void) { return ejected; }   // after an eject nothing is mounted again until a key is pressed, so the card can be taken out safely
app_exit_t files_app(QueueHandle_t q, QueueHandle_t tq) {
    kq = q;
    quit_app = APP_NONE;
    slide = (app_slideshow_t){0}; slide_typing = false;
    shift = ctrl = alt = gui = gui_tap = false;
    state = ST_LIST;
    font_idx = settings_get("font", 0);
    theme_idx = settings_get("theme", 0);
    bright_idx = settings_get("bl", 5);
    if (bright_idx < 0 || bright_idx > 5) bright_idx = 5;
    display_set_theme(themes_get(theme_idx % themes_count()));
    display_set_backlight(BRIGHT[bright_idx]);
    display_set_font(font_idx, &cols, &rows);
    scr_alloc();
    sdcard_mount();
    browse(cwd[0] ? cwd : ROOT);
    if (start_dir[0]) {   // opened for a reason: this folder, as thumbnails when asked
        char d[300];
        snprintf(d, sizeof d, "%s", start_dir);
        start_dir[0] = 0;
        struct stat st;
        if (!sdcard_ok()) { /* no card: the screen for that comes by itself */ }
        else if (stat(d, &st) == 0 && S_ISDIR(st.st_mode)) {
            browse(d);
            if (start_thumbs) {
                int si = -1;
                if (start_pick[0]) for (int i = 0; i < nents; i++) if (!ents[i].dir && !strcmp(ents[i].name, start_pick)) si = i;
                thumbs_enter(si);
            }
        }
        else { browse(ROOT); msg_back = ST_LIST; msg_show("The Camera Folder %s is not on this card. Open the folder you want and press c.", d + strlen(ROOT)); }
    }
    vault_vfs_register();
    if (vault_start) { vault_start = false; vault_from_start = true; vault_begin(); }
    int64_t last_draw = 0;
    while (!quit_app) {
        a11_event_t ev;
        touch_event_t te;
        bool changed = false;
        while (xQueueReceive(tq, &te, 0) == pdTRUE) { handle_touch(te); changed = true; }
        if (xQueueReceive(q, &ev, pdMS_TO_TICKS(40)) == pdTRUE) { handle_key(ev); changed = true; }
        if (quit_app) break;
        int64_t now = esp_timer_get_time();
        static int64_t last_probe, last_try;
        if (now - last_probe > 1200000) {   // a card taken out, or a card put in
            last_probe = now;
            if (state != ST_NOCARD && state != ST_EDIT && !sdcard_present()) { if (state == ST_PICTURE) imgview_close(); sdcard_unmount(); ejected = false; nc_sel = 0; state = ST_NOCARD; cut_path[0] = 0; changed = true; }
            else if (state == ST_NOCARD && !ejected_hold() && (sdcard_problem() != 2 || now - last_try > 8000000) && sdcard_async_state() == 0) { last_try = now; sdcard_mount_async(); }
            if (sdcard_async_state() >= 2) { bool found = sdcard_async_state() == 2; sdcard_async_ack(); if (found && state == ST_NOCARD) { snprintf(cwd, sizeof cwd, "%s", ROOT); browse(cwd); state = ST_LIST; ejected = false; changed = true; } else if (found) { /* mounted while the list was showing: nothing to do */ } changed = true; }
        }
        if ((slide.seconds && !slide.paused) || imgview_animating()) app_activity();   // the screen is being watched, not idle
        if (state == ST_PICTURE) {
            if (imgview_tick()) last_draw = now;   // the next frame of an animation
            if (!slide_typing && app_slideshow_due(&slide, esp_timer_get_time())) {   // the slide show goes on to the next picture and round to the first at the end
                int n = next_picture(pic_idx, 1);
                if (n == pic_idx) { for (int i = 0; i < nents; i++) if (is_picture_ent(i)) { n = i; break; } }
                imgview_set_quiet(true);   // the slide show changes the picture by itself, no Loading note for that
                if (n != pic_idx) { pic_idx = n; bsel = n; if (!show_picture_dir(n, true, 1)) { leave_picture(); msg_show("%s", imgview_error()); } }
                imgview_set_quiet(false);
                slide.next_us = esp_timer_get_time() + (int64_t)slide.seconds * 1000000;
            }
        }
        if (state == ST_THUMBS) {
            if (changed) thumbs_draw();
            else if (thumbs_step()) thumbs_draw();   // one more thumbnail is ready, the screen fills in as they come
            last_draw = now;
        } else if (changed || now - last_draw > 1000000) { draw(); last_draw = now; }
    }
    if (edit_active()) edit_close();   // the editor never outlives the file manager
    if (state == ST_PICTURE) { from_thumbs = false; leave_picture(); }
    if (state == ST_THUMBS) thumbs_leave();
    if (quit_app != APP_SLEEP) camera_note_place(false);   // where the person was, for the next Ctrl and On
    if (state == ST_VRECV && receive_handler) receive_handler(false);
    imgview_cache_free();
    vault_lock();
    thumbs_free();
    free(ents); ents = NULL; nents = ents_cap = 0;
    if (scr) memset(scr, 0, (size_t)cols * rows * sizeof *scr);   // the last screen may have been text from a vault file
    if (back_buf) memset(back_buf, 0, (size_t)cols * rows * sizeof *scr);
    free(scr); free(back_buf);
    scr = back_buf = NULL;
    display_set_scrollbar(0, 0, 0);
    return quit_app;
}
