// State the screen drawing reads. Owned by mm_game.c.
#pragma once
#include "mm.h"

enum { FS_NONE, FS_CAST, FS_WAIT, FS_BITE, FS_FIGHT };
typedef struct {
    int st;
    int bx, by;             // where the bobber floats
    float t, wait, bite_t;
    int fish;               // which critter is coming
    float tension, progress;    // 0 to 100
    int phase;              // 0 calm, 1 warning, 2 pulling
    float phase_t;
    bool holding;
    int nibbles;
} Fishing;
extern Fishing FS;

typedef struct { int kind; float t; float dur; int x, y; } Swing;   // kind 0 none, 1 net, 2 dig, 3 fill
extern Swing SWG;

#define DLG_PAGES 7
typedef struct {
    char who[28];
    char text[DLG_PAGES][240];
    int n, i;
    float reveal;           // characters shown so far
    int after;              // 0 nothing, 1 give the shovel, 2 open the shop
    uint16_t col;
} Dialog;
extern Dialog DLG;

extern char MSG[100];
extern float MSG_T;
extern int bag_sel, shop_sel, guide_tab, guide_sel, elem_z, title_sel, menu_sel;
extern int view_cols, view_rows;
extern float tsim;
extern bool sneaking;

typedef struct { char key[4]; char label[40]; int id; } PopItem;
typedef struct { char title[32]; PopItem it[12]; int n, sel; bool open; } Popup;
extern Popup POP;

extern int confirm_slot;
extern bool hud_pin;                // Esc showed the top and bottom, they stay until the next move
extern float tool_flash;            // seconds left of showing the tools after a tool change
extern int isle_theme;              // -1 at home, otherwise which magic island
extern char isle_name[32];
extern float sail_t;
extern int sail_home;               // 1 when the boat is going home
extern int sail_theme;
bool isle_tint(int *r, int *g, int *b, int *amt);   // the colour an island washes over the ground, false at home
const char *isle_kind(int theme);
extern int new_item_flash;

void net_rect(int face, int *x0, int *y0, int *x1, int *y1);

// drawing side, mm_view.c
void view_init(void);
void view_title(Cell *c, float t);
int sky_rows(int rows);
void glint_at_cells(void);
bool glint_here(int x, int y);
int dig_target_ok(int x, int y);
int el_cat(int z);
void el_pos(int z, int *row, int *col);

// bits of the game the drawing wants
int vil_count(void);
bool house_lit(int b);
bool vil_visible(int i);
int fish_size(int species);
