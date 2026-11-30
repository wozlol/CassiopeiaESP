// Mammal Moshing, a silent ASCII town game for the cyberdeck. Net, fishing rod and shovel, a made-up town for every save.
// Everything here is plain C so the same code runs on the Mac for testing. mm_esp.c and mm_host.c are the two hardware sides.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- screen cells, the same bytes as terminal_cell_t in components/display ----------
typedef struct { uint16_t cp, fg, bg; uint8_t at; } Cell;
#define AT_BOLD 1
#define AT_REV 4

#define RGB(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define HEX(h) RGB(((h) >> 16) & 255, ((h) >> 8) & 255, (h) & 255)
static inline int c_r(uint16_t c) { int v = (c >> 11) & 31; return (v << 3) | (v >> 2); }
static inline int c_g(uint16_t c) { int v = (c >> 5) & 63; return (v << 2) | (v >> 4); }
static inline int c_b(uint16_t c) { int v = c & 31; return (v << 3) | (v >> 2); }

// ---------- platform, supplied by mm_esp.c or mm_host.c ----------
extern int plat_cols, plat_rows;
extern int plat_font;                      // 0 is the smallest text
void plat_present(const Cell *cells);       // copies a finished frame to the screen
bool plat_down(uint16_t hid);               // is that key held right now
uint32_t plat_seed(void);                   // something different on every start
const char *plat_save_dir(void);            // folder for the saves, NULL when there is no card
void plat_set_font(int idx);                // changes plat_cols and plat_rows
int plat_font_count(void);
void plat_quit(void);                       // back to Mode 1
bool plat_launch(const char *project);      // restarts into another program by its project name, false if it is not installed
void plat_power_off(void);                  // sleep
void plat_bright(int step);                 // brightness up (1) or down (-1)
void plat_log(const char *s);
void *plat_alloc(size_t n);                 // big arrays, from the 8 MB of extra RAM on the board

// ---------- keys ----------
#define K_RIGHT 79
#define K_LEFT 80
#define K_DOWN 81
#define K_UP 82
#define K_ENTER 40
#define K_ESC 41
#define K_BKSP 42
#define K_TAB 43
#define K_CAPS 57
#define K_SPACE 44
#define K_MINUS 45
#define K_EQUALS 46
#define K_LSHIFT 225
#define K_LCTRL 224
#define K_A 4
#define K_D 7
#define K_S 22
#define K_W 26
#define K_1 30

// ---------- world ----------
#define MAP_W 128
#define MAP_H 64
#define ASPECT 0.5f     // a cell is half as wide as it is tall

enum { T_GRASS, T_FOREST, T_SAND, T_DIRT, T_STONE, T_SEA_SHALLOW, T_SEA, T_RIVER, T_POND, T_BRIDGE, T_NTYPES };
enum { O_NONE, O_OAK, O_PINE, O_BIRCH, O_BUSH, O_FLOWER, O_ROCK, O_BOULDER, O_STUMP, O_REED, O_LILY, O_LAMP, O_SIGN, O_BLD, O_DOOR, O_SHOPDOOR, O_HOLE, O_MUSH, O_BOAT, O_NOBJ };

static inline bool is_water(int t) { return t == T_SEA_SHALLOW || t == T_SEA || t == T_RIVER || t == T_POND; }

#define NVIL 9              // villagers, the mole and the shopkeeper are two of them
#define NFACTS_MAX 140
#define MAXBLD 14
typedef struct { int x, y, w, h; int kind; int col; int vil; int dx, dy; } Building;   // kind 0 house, 1 shop, 2 the Asciiroids house, 3 the Scrabtris house. dx, dy the cell in front of the door
#define MAXHOLES 48
typedef struct { int16_t x, y; uint16_t day; } Hole;

typedef struct {
    uint32_t seed;
    char town[24];
    uint8_t g[MAP_H][MAP_W];    // ground
    uint8_t o[MAP_H][MAP_W];    // objects on it
    uint8_t v[MAP_H][MAP_W];    // a random number per cell, for variety
    Building bld[MAXBLD];
    int nbld;
    int sea_side;               // 0 north, 1 east, 2 south, 3 west
    int plaza_x, plaza_y;
    int pit_x, pit_y;           // the clearing where small mammals mosh
    uint8_t sky[160];           // skyline heights, 0 to 6 (eighths of a row)
    int nbridge;
    int boat_x, boat_y;         // the magic boat, a water cell next to the shore, -1 if there is none
    int dock_x, dock_y;         // the shore cell you stand on to use it
} World;
extern World W;

void world_generate(uint32_t seed);
// A magic island, a small made-up place that is never saved. The numbers are per thousand cells.
typedef struct { uint8_t ground, alt, tree; uint16_t trees, bush, flower, rock, boulder, mush, stump; } IsleGen;
void island_generate(uint32_t seed, const IsleGen *g);
bool walkable(int x, int y);
bool near_type(int x, int y, int r, int type);
bool near_obj(int x, int y, int r, int obj);
bool near_water(int x, int y, int r);
int bridge_dir(int x, int y);       // 1 walkers go east and west, 2 north and south, 3 both, 0 not a bridge
const char *town_name_for(uint32_t seed, char *out, size_t cap);
uint32_t rnd(void);                 // game random numbers
float frnd(void);
int irnd(int a, int b);             // a to b included
void rnd_seed(uint32_t s);
uint32_t hash32(uint32_t a, uint32_t b);

// ---------- creatures, elements, facts (mm_data.c) ----------
enum { C_BUG, C_REPT, C_AMPH, C_MAM, C_BIRD, C_FISH, C_NCAT };
enum { H_GRASS = 1, H_FLOWER = 2, H_TREE = 4, H_SHORE = 8, H_ROCK = 16, H_SAND = 32, H_FOREST = 64, H_ANY = 128, H_LIGHT = 256, H_RIVER = 512, H_POND = 1024, H_SEA = 2048, H_DIRT = 4096 };
enum { DP_DAWN = 1, DP_DAY = 2, DP_DUSK = 4, DP_NIGHT = 8, DP_ALL = 15, DP_LIGHT = 3, DP_DARK = 12, DP_DAYDUSK = 6 };
enum { S_SPRING = 1, S_SUMMER = 2, S_AUTUMN = 4, S_WINTER = 8, S_ALL = 15, S_WARM = 3, S_NOWINTER = 7, S_COOL = 13 };
enum { X_ANY, X_RAIN, X_DRY };
enum { M_FLUTTER, M_HOP, M_SCURRY, M_SLITHER, M_STILL, M_BIRD, M_SWIM, M_FLY, M_WALK };
typedef struct {
    const char *name;
    uint8_t cat;
    uint16_t glyph;
    uint16_t col;
    uint16_t hab;
    uint8_t when, seas, wx, rar;
    uint16_t price;
    uint8_t spd;        // tenths of a tile a second
    uint8_t skit;       // how close it lets you come, in tiles
    uint8_t mv;
    uint8_t power;      // how hard it fights on the line, 1 to 9
    const char *fact;
} Species;
extern const Species SP[];
extern const int NSP;

typedef struct { const char *sym, *name, *fact; } Element;
extern const Element EL[118];
#define NITEMS (NSP_MAX + 118)
#define NSP_MAX 120
extern const char *const ELCAT[];
extern const uint16_t ELCOL[];
int el_cat(int z);                  // 0 to 10, index into ELCAT and ELCOL
void el_pos(int z, int *row, int *col);   // row 1 to 7, then 9 and 10 for the two long rows, column 1 to 18
int el_tier_of(int z);              // 1 common to 5 very rare
int item_price(int item);
const char *item_name(int item, char *buf, size_t cap);
const char *item_fact(int item);
int item_cat(int item);           // C_ category, or 6 for an element

typedef struct { const char *topic; const char *text; } Fact;
extern const Fact FACTS[];
extern const int NFACTS;
extern const char *const TOPICS[];
extern const int NTOPICS;

typedef struct { const char *name; uint16_t glyph; uint16_t col; const char *says; } VSpecies;   // says: a word they end a sentence with
extern const VSpecies VSP[];
extern const int NVSP;
extern const char *const VNAMES[];
extern const int NVNAMES;
extern const char *const PERS_NAME[];
const char *greeting(int pers, int daypart, int wx, bool first, char *buf, size_t cap);

// ---------- sky ----------
#define DAY_SECONDS 600.0f      // one game day in real seconds
#define SEASON_DAYS 12
#define YEAR_DAYS (SEASON_DAYS * 4)
#define MOON_DAYS 8
enum { WX_CLEAR, WX_CLOUDY, WX_RAIN, WX_STORM, WX_FOG, WX_SNOW, WX_N };
typedef struct {
    int day;                    // days since the town began, 0 is the first
    float hour;                 // 0 to 24
    int season, dom;            // dom is the day of the season, 0 to 11
    float sunrise, sunset, sun_el, moon_el, moon_phase;
    int wx, wx_next;
    float wx_left;              // hours until the weather changes
    float cover;                // cloud cover 0 to 1 now, eased
    float wetness;              // 0 to 1, how much it rains or snows right now
    float flash;                // lightning
    float rainbow;
    float wind;
    int lr, lg, lb;             // light on the ground, 256 is full
    float night;                // 0 day to 1 dark
} Sky;
extern Sky SKY;
void sky_init(int day, float hour);
void sky_update(float dt);
void sky_draw(Cell *cells, int cols, int rows, int r0, int nrows, float t);
int daypart(void);              // DP_DAWN and so on, now
uint16_t lit(uint16_t c);       // a colour as the light now makes it
uint16_t lit_glow(uint16_t c);  // lit windows and lamps, bright at night
extern const char *const SEASON_NAME[];
extern const char *const WX_NAME[];
const char *moon_name(void);

// ---------- game ----------
typedef struct { float x, y, tx, ty, timer, anim, t2; uint8_t kind, state, face, flag, dir; bool air, alive; } Crit;
#define NCRIT 72
typedef struct { char name[16]; uint8_t species, pers, topic, house, state, face, night, stuck; float x, y, tx, ty, timer, step_t, wake, sleep; uint8_t order[NFACTS_MAX]; bool shop, mole; } Vil;

enum { TOOL_NET, TOOL_ROD, TOOL_SHOVEL, NTOOLS };
enum { ST_TITLE, ST_PLAY, ST_DIALOG, ST_BAG, ST_SHOP, ST_GUIDE, ST_ELEM, ST_MENU, ST_NEWS, ST_CONFIRM, ST_HELP, ST_SAIL };

typedef struct {
    uint32_t seed;
    int day, hour_x100;
    int money;
    int bag_lvl;
    uint16_t bag[NITEMS];       // how many of each
    uint8_t seen[NITEMS];       // 1 caught at least once
    uint16_t caught_total;
    float px, py;
    int face;                   // 0 right 1 left 2 down 3 up
    int tool;
    bool has_shovel;
    uint16_t told[NVIL];
    uint8_t met[NVIL];
    Hole holes[MAXHOLES];
    int nholes;
    uint16_t glint_day;         // the day the glint list was made for
    uint8_t glint_done[24];
    uint32_t play_seconds;
    int max_money;
    uint8_t magic;              // owns the Magic Bag
    uint8_t stretch;            // 0 normal size, 1 double, 2 four times
} Save;
extern Save SV;
extern Vil VIL[NVIL];
extern Crit CR[NCRIT];
extern int state;
extern int cam_x, cam_y;

void new_game(int slot);
void load_game(int slot);
int shop_item(int i);
int shop_count(void);
int bag_item(int i);
int bag_count(void);
void mm_init(void);
void mm_key(uint16_t hid, bool down);
void mm_chord(void);                // another key was used with Ctrl held, so letting go of Ctrl does not change the tool
void mm_update(float dt);
void mm_render(Cell *out);
void mm_flush(void);                // saves now
bool mm_playing(void);

// save files
#define NSLOTS_SAVE 4
typedef struct { bool used; char town[24]; int day, season; int money; int seen; uint32_t seed; } SlotInfo;
void save_scan(SlotInfo *out);
bool save_write(int slot);
bool save_read(int slot);
void save_delete(int slot);
extern int cur_slot;
extern bool save_dirty;
extern const char *save_problem;

// shared by the pieces
int bag_cap(void);
int bag_total(void);
int bag_cap_for(int lvl);
int bag_upgrade_cost(void);
bool bag_add(int item);
int bag_magic_cost(void);
void bag_stretch_next(void);
void say(const char *s);
void sayf(const char *fmt, ...);
int glint_count(void);
void glint_pos(int i, int *x, int *y);
int el_item(int z);                 // an element number 1 to 118 to its item number
int sp_count(void);
const Species *item_species(int item);

// drawing helpers
void put(Cell *c, int cols, int rows, int r, int col, uint16_t cp, uint16_t fg, uint16_t bg, uint8_t at);
int puts_at(Cell *c, int cols, int rows, int r, int col, const char *s, uint16_t fg, uint16_t bg, uint8_t at);
int wrap_text(const char *s, int width, char lines[][96], int maxlines);
