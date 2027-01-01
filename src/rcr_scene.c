/*
 * rcr_scene.c - the picture River City Ransom meant to show.
 *
 * What goes wrong on the console, and why (addresses are the USA cartridge):
 *
 *   - The PPU draws eight sprites on a line. Two players, two enemies and an
 *     object are up to ten or more, so body parts and whole characters drop
 *     out while they stand level with each other.
 *   - Game logic runs once every two pictures (the wait at $F2C9 compares
 *     $010B with 2) and slips to every three or more in a fight. The NMI
 *     ($F168) uploads the sprite page and the tile banks ($0521-$0524) at every
 *     picture regardless of how far the logic got. New tile banks, set when an
 *     enemy spawns ($B7A8), can therefore reach the screen one picture before
 *     the sprites drawn for them: characters made of the wrong tiles.
 *   - The sprite list is built from the previous step's positions while the
 *     scroll ($F6) already belongs to the new one, so characters jitter
 *     against the street while the camera moves.
 *
 * This compositor never feeds back into the machine. It copies each finished
 * sprite list as one unit with the tile banks and camera it was drawn for
 * (hook at $DFE2, right after the last actor), notes which sprites belong to
 * which actor (hook at $ED0E), and paints that. With "60 FPS motion" on, the
 * first of the two pictures of a logic step shows every actor and the camera
 * half way between the last two steps. The full step appears at the same time
 * as on the console, so nothing is delayed.
 *
 * Widescreen: the street around the 256 columns the console shows comes from
 * the cartridge's own street maps (room directory at $C599), or from the two
 * name tables for the places that fit in them, and every character is
 * assembled again from the graphics lists the game's own drawing routine
 * ($ED0E) reads, so nobody is cut off at the old screen edge. The view stops
 * at the ends of the street. The status bar and messages stay in the middle.
 *
 * Any screen that is not the street view (menus, shops, title) and any frame
 * the checks below do not recognise keeps the console's own background, with
 * the console's sprites drawn without the limit of eight.
 */
#include "rcr_scene.h"

#include "cyc_core.h"
#include "cyc_mod.h"
#include "cyc_render.h"
#include "cyc_video.h"
#include "rcr_game.h"
#include "rcr_hud.h"
#include "hd/rcr_hd.h"
#include "mod_function_hooks.h"
#include "mod_runtime.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

enum { W = 256, H = 240, WMAX = 864, FIELD_TOP = 32, FIELD_BOTTOM = 192, ACTORS = 9, CHR_SIZE = 0x20000,
       PIECES = 320, ROWS = 20, PAGES = 4 };

typedef struct {
    int16_t x, y;            /* world x, screen height: z + h */
    int16_t z, h;            /* depth in the street, height above the ground */
    uint8_t type, slot_state, drawn;
} Actor;
typedef struct { int16_t x, y; uint8_t tile, attr, owner; } Piece;   /* world x of its left edge, first line */
typedef struct {
    bool     valid, field;   /* field: built by the street loop */
    uint32_t serial;
    uint8_t  oam[256];       /* hidden entries normalised to y = $F8 */
    uint8_t  owner[64];      /* actor index, $FF none */
    uint8_t  bank[4];
    int      camera;         /* world x of picture column 0 */
    uint8_t  area;
    Actor    actor[ACTORS];
    uint8_t  held[ACTORS];   /* shown for the one step the game blanked it */
    uint8_t  listed[256];    /* the list as the game wrote it, to recognise it on screen */
    int      pieces;         /* every character whole, back to front (widescreen) */
    Piece    piece[PIECES];
} Scene;

static bool     s_clean, s_motion, s_wide, s_hud, s_hd;
static uint8_t  s_chr[CHR_SIZE];
static uint8_t  s_prg[0x20000];
static bool     s_chr_ok;
static Scene    s_build, s_now, s_before;
static bool     s_building, s_street_list;
static int      s_last_slot, s_last_actor;
static uint32_t s_serial;
static int      s_age;               /* pictures since s_now arrived, 0 = its first */
static bool     s_arrived;
static bool     s_paused, s_panel;   /* paused; a full pause panel over the street */
static bool     s_check;
static RcrSceneStats s_stats;
static int      s_width;             /* of the last wide street picture */
int rcr_scene_width(void) { return s_width; }

const RcrSceneStats *rcr_scene_stats(void) { return &s_stats; }

uint32_t rcr_scene_steps(void) { return s_serial; }
static FILE *s_log;
static FILE *s_trace;
void rcr_scene_trace(FILE *f) { s_trace = f; }
void rcr_scene_log(FILE *f) { s_log = f; }

/* ---- capture ---- */

static uint8_t ram(unsigned a) { return cyc_cpu_ram()[a & 0x7FF]; }

static void close_actor(void)
{
    /* the list grows from slot 63 down; $052D is the next free entry */
    int next = ram(0x052D) / 4;
    if (s_last_actor >= 0)
        for (int s = s_last_slot; s > next && s >= 0; --s) s_build.owner[s] = (uint8_t)s_last_actor;
    s_last_slot = next;
}

/* The game's graphics lists live in 16K bank 3, helper tables in the fixed bank. */
static uint8_t  gfx(unsigned a) { return s_prg[3 * 0x4000 + (a & 0x3FFF)]; }
static unsigned gfx16(unsigned a) { return gfx(a) | gfx(a + 1) << 8; }
static uint8_t  fixed(unsigned a) { return s_prg[7 * 0x4000 + (a & 0x3FFF)]; }
static unsigned fixed16(unsigned a) { return fixed(a) | fixed(a + 1) << 8; }

/* What $ED0E-$EF88 assembles for actor `a`, before it drops what lies outside
 * the old picture or does not fit in the 64 hardware sprites. */
static void assemble(Scene *s, unsigned a)
{
    const uint8_t anim = ram(0xD3 + a), type = ram(0xCB + a);
    if ((anim & 0x7F) == 0x7F || type >= 0x40) return;
    const int wx = (int16_t)(ram(0x83 + a) | ram(0x8C + a) << 8);
    const int up = (int16_t)((ram(0x9E + a) | ram(0xA7 + a) << 8) + (ram(0xB9 + a) | ram(0xC2 + a) << 8));
    const bool flip = (anim & 0x80) != 0;
    const uint8_t variant = ram(0x48 + a) & 0x7F;
    unsigned list = gfx16(gfx16(0x8000 + type * 2u) + (anim & 0x7Fu) * 2u), y = 0;
    unsigned back = 0, back_y = 0, attrs = 0;           /* a colour list stays in force, as in the game */
    for (int guard = 0; guard < 200 && list >= 0x8000 && list < 0xC000 && y < 256; ++guard) {
        uint8_t n = gfx(list + y), attr = 0;
        if (!n) return;
        if (n == 0xFF) {                                /* a shared part, then come back */
            const unsigned part = gfx16(list + y + 1);
            back = list; back_y = y + 3;
            list = part; y = 0;
            continue;
        }
        if (n == 0xFC) {                                /* depends on what is being held */
            list += y + 1; y = 0;
            const uint8_t holder = ram(0x3B7 + a);
            if ((ram(0x56 + a) & 0x40) && (holder >= 4 || (ram(0x4F + holder) & 0x7F) == 0x15)) {
                unsigned kind = ram(0x3B0 + a);
                if (kind >= 5) kind -= 5;
                back = gfx16(list); back_y = 0;
                list = gfx16(list + 2 + kind * 2);
            } else {
                list = gfx16(list);
            }
            continue;
        }
        if (n == 0xFD) {                                /* same parts, own colours for each character */
            n = gfx(list + y + 1);
            const unsigned at = list + y + 2;
            attrs = gfx16(at + 2 + (variant < 3 ? variant : 2) * 2u);
            list = gfx16(at); y = 0;
        } else if (n == 0xFE) {
            n = gfx(list + y + 1);
            attrs = gfx16(list + y + 2);
            y += 4;
        } else {
            attr = gfx(list + y + 1);
            y += 2;
        }
        const unsigned tiles = gfx16(list + y), places = gfx16(list + y + 2);
        y += 4;
        for (unsigned i = 0; i < n; ++i) {
            uint8_t tile = gfx(tiles + i), at = attr;
            if (tile >= 0x60 && tile < 0x68 && type < 8) tile = fixed(0xEF99 + (tile - 0x60u) * 5u + variant);
            if (at & 0x80) at = fixed(0xEF89 + type);
            if (attrs >> 8) at = gfx(attrs + i);
            const int dx = (int8_t)gfx(places + i * 2), dy = (int8_t)gfx(places + i * 2 + 1);
            const int high = up + dy;
            if (high < 0x33 || high > 255 || s->pieces >= PIECES) continue;
            s->piece[s->pieces++] = (Piece){ (int16_t)(wx + (flip ? ~dx : dx) - 4), (int16_t)(237 - high), tile,
                                             (uint8_t)(at ^ (flip ? 0x40 : 0)), (uint8_t)a };
        }
        if (back) { list = back; y = back_y; back = 0; }
    }
}

static int hook_actor(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated()) return 0;
    /* A new list? In the street everybody up to the next "done" is one list. An
     * empty one so far only says that those before were beside the console's
     * picture. The menus also draw people, and have no such end. */
    CycModRegs regs;
    cyc_mod_regs(&regs);
    const bool street = ram(0x100u + (uint8_t)(regs.s + 1)) == 0x4D && ram(0x100u + (uint8_t)(regs.s + 2)) == 0xF0;   /* from $F04B */
    if (!s_building || !street || !s_street_list) {
        if (!s_building || ram(0x052D) == 0xFC || street) s_building = false;
        s_street_list = street;
    }
    if (!s_building) {
        memset(&s_build, 0, offsetof(Scene, piece));
        memset(s_build.owner, 0xFF, sizeof s_build.owner);
        s_building = true;
        s_last_actor = -1;
        s_last_slot = ram(0x052D) / 4;
    }
    close_actor();
    s_last_actor = -1;
    const unsigned a = ram(0x47);
    if (a < ACTORS) {
        Actor *p = &s_build.actor[a];
        p->x = (int16_t)(ram(0x83 + a) | ram(0x8C + a) << 8);
        p->z = (int16_t)(ram(0x9E + a) | ram(0xA7 + a) << 8);
        p->h = (int16_t)(ram(0xB9 + a) | ram(0xC2 + a) << 8);
        p->y = (int16_t)(p->z + p->h);
        p->type = ram(0xCB + a);
        p->slot_state = ram(0x48 + a);
        p->drawn = 1;
        s_last_actor = (int)a;
        if ((s_wide || s_hd) && s_chr_ok) assemble(&s_build, a);
    }
    return 0;
}

/* When an enemy changes state on the ground (knocked out, turned into coins)
 * the game gives it the empty frame $7F for one step: it blinks. Keep the
 * sprites it had for that single step. An actor that is really gone goes one
 * thirtieth of a second later. */
static void keep_blinked(void)
{
    if (!s_build.field || !s_now.valid || !s_now.field || s_build.area != s_now.area) return;
    for (int a = 0; a < ACTORS; ++a) {
        s_build.held[a] = 0;
        if (s_now.held[a] || !s_now.actor[a].drawn || (ram(0xD3 + a) & 0x7F) != 0x7F || !(ram(0x48 + a) & 0x80)) continue;
        bool any = false;
        for (int s = 0; s < 64 && !any; ++s) any = s_build.owner[s] == a;
        if (any) continue;
        int free_slot = 0;
        for (int s = 0; s < 64; ++s) {
            if (s_now.owner[s] != a || s_now.oam[s * 4] >= 0xEF) continue;
            const int x = s_now.oam[s * 4 + 3] - (s_build.camera - s_now.camera);
            if (x < 0 || x > 255) continue;
            while (free_slot < 64 && s_build.oam[free_slot * 4] < 0xEF) free_slot++;
            if (free_slot >= 64) break;
            memcpy(s_build.oam + free_slot * 4, s_now.oam + s * 4, 4);
            s_build.oam[free_slot * 4 + 3] = (uint8_t)x;
            s_build.owner[free_slot] = 0xFF;
            s_build.held[a] = 1;
        }
        if (s_wide || s_hd)
            for (int i = 0; i < s_now.pieces && s_build.pieces < PIECES; ++i)
                if (s_now.piece[i].owner == a) {
                    s_build.piece[s_build.pieces++] = s_now.piece[i];
                    s_build.held[a] = 1;
                }
        if (s_build.held[a]) s_stats.held_blinks++;
    }
}

static int hook_done(uint16_t addr)
{
    (void)addr;
    if (cyc_mod_isolated()) return 0;
    if (!s_building) {                    /* nobody on screen */
        memset(&s_build, 0, offsetof(Scene, piece));
        memset(s_build.owner, 0xFF, sizeof s_build.owner);
    } else {
        close_actor();
    }
    s_building = false;
    const uint8_t *r = cyc_cpu_ram();
    const int next = r[0x052D];
    memcpy(s_build.oam, r + 0x200, 256);
    for (int s = 0; s < 64; ++s)
        if (s * 4 <= next || s_build.oam[s * 4] >= 0xEF) {
            memset(s_build.oam + s * 4, 0, 4);
            s_build.oam[s * 4] = 0xF8;
        }
    memcpy(s_build.listed, s_build.oam, 256);
    memcpy(s_build.bank, r + 0x0521, 4);
    s_build.camera = (int)(r[0xDC] | r[0xDD] << 8) - r[0x3B];
    s_build.area = r[0x42];
    CycModRegs regs;
    cyc_mod_regs(&regs);
    /* called from the street loop ($F296)? */
    s_build.field = r[0x100 + (uint8_t)(regs.s + 1)] == 0x98 && r[0x100 + (uint8_t)(regs.s + 2)] == 0xF2;
    s_build.valid = true;
    s_build.serial = ++s_serial;
    if (s_check && s_wide) {                /* QA: my characters against the game's own list */
        int slot = 63;
        for (int i = 0; i < s_build.pieces; ++i) {
            const Piece *p = &s_build.piece[i];
            const int x = p->x - s_build.camera;
            if (x < 0 || x > 251 || slot * 4 <= next) continue;
            const uint8_t *o = r + 0x200 + slot * 4;
            s_stats.pieces++;
            if (p->y > 0 && (o[3] != x || o[0] + 1 != p->y || o[1] != p->tile || (o[2] & 0xE3) != (p->attr & 0xE3))) {
                if (s_stats.piece_diffs++ < 5)
                    printf("[RCR] piece differs: actor %d type %02X anim %02X slot %d: %d,%d %02X/%02X drawn %d,%d %02X/%02X\n", p->owner,
                           ram(0xCB + p->owner), ram(0xD3 + p->owner), slot, x, p->y, p->tile, p->attr, o[3], o[0] + 1, o[1], o[2]);
            }
            slot--;
        }
    }
    keep_blinked();
    s_before = s_now;
    s_now = s_build;
    s_arrived = true;
    s_stats.scenes++;
    if (s_log && s_build.field) {
        fwrite(&s_serial, 4, 1, s_log);
        fwrite(r, 1, 0x800, s_log);
    }
    return 0;
}

/* ---- painting ---- */

static uint8_t s_opaque[W * H];
static uint32_t s_bg[W * H];


/* One background line at `scroll` (0-511) from the name tables as they are. */
static void bg_span(int y, int scroll, int n, uint32_t *out, uint8_t *opaque, bool edge)
{
    static uint32_t color[16];
    static uint64_t color_gen;
    if (color_gen != s_stats.frames + 1) {
        color_gen = s_stats.frames + 1;
        for (int i = 0; i < 16; ++i) color[i] = cyc_render_color((i & 3) ? i : 0);
    }
    const uint16_t table = cyc_render_line_bg_table(y);
    const int vy = cyc_render_line_scroll_y(y) % 480;
    const uint8_t mask = cyc_render_line_mask(y);
    const int row = (vy % 240) / 8, fine = vy & 7, nty = vy >= 240 ? 0x800 : 0;
    int last = -1;
    uint8_t lo = 0, hi = 0, pal = 0;
    for (int x = 0; x < n; ++x) {
        const int wx = (scroll + x) & 511, col = wx >> 3;
        if (col != last) {
            last = col;
            const uint16_t nt = (uint16_t)(0x2000 | nty | (col >= 32 ? 0x400 : 0));
            const int c = col & 31;
            const uint8_t tile = cyc_render_nametable((uint16_t)(nt + row * 32 + c));
            const uint8_t attr = cyc_render_nametable((uint16_t)(nt + 0x3C0 + (row >> 2) * 8 + (c >> 2)));
            pal = (uint8_t)((attr >> (((row & 2) << 1) | (c & 2))) & 3);
            lo = cyc_render_chr((uint16_t)(table + tile * 16 + fine));
            hi = cyc_render_chr((uint16_t)(table + tile * 16 + fine + 8));
        }
        const int bit = 7 - (wx & 7);
        const int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
        const bool shown = (mask & 0x08) && (x >= 8 || !edge || (mask & 0x02));
        out[x] = color[shown && v ? pal * 4 + v : 0];
        opaque[x] = shown && v;
    }
}

static void bg_line(int y, int scroll, uint32_t *out, uint8_t *opaque, bool edge) { bg_span(y, scroll, W, out, opaque, edge); }

/* ---- the street around the picture ---- */

static struct {
    int     area;                    /* -1: nothing known */
    int     pages;                   /* 256-pixel screens side by side */
    bool    streamed;                /* from the street maps; else from the two name tables */
    uint8_t tile[ROWS][PAGES * 32], pal[ROWS][PAGES * 32];
    uint8_t bank[2];                 /* 2K tile banks, in 1K units */
} s_room = { .area = -1 };

/* Rooms that scroll across several screens have a map: seven bytes a screen
 * (rows, colours, palette, tile bank, map bank), 20 rows of 32 tiles. The
 * others are one or two whole screens the loader ($C705) unpacks into the
 * name tables. */
static void read_street_map(int area)
{
    const unsigned dir = 0xC599 + (unsigned)area * 3u, first = fixed16(dir);
    const int pages = rcr_room_width(area) / 256;
    for (int p = 0; p < pages; ++p) {
        const unsigned d = first + (unsigned)p * 7u;
        const uint8_t *map = s_prg + (fixed(d + 6) & 3) * 0x4000u;
#define MAP(a) map[(a) & 0x3FFF]
        const unsigned rows = fixed16(d), attrs = fixed16(d + 2);
        for (unsigned r = 0; r < ROWS; ++r) {
            const unsigned row = MAP(rows + 8 + r * 2) | MAP(rows + 9 + r * 2) << 8;
            for (unsigned c = 0; c < 32; ++c) {
                s_room.tile[r][p * 32 + (int)c] = MAP(row + c);
                const uint8_t at = MAP(attrs + ((r + 4) >> 2) * 8 + (c >> 2));
                s_room.pal[r][p * 32 + (int)c] = (uint8_t)((at >> ((((r + 4) & 2) << 1) | (c & 2))) & 3);
            }
        }
#undef MAP
    }
    s_room.pages = pages;
    s_room.bank[0] = fixed(first + 5) & 0xFE;
    s_room.bank[1] = (uint8_t)(s_room.bank[0] + 2);
}

static void read_tile(int r, int c, int column)            /* street column c from one of the 64 in the name tables */
{
    const uint16_t nt = column >= 32 ? 0x2400 : 0x2000;
    s_room.tile[r][c] = cyc_render_nametable((uint16_t)(nt + (r + 4) * 32 + (column & 31)));
    const uint8_t at = cyc_render_nametable((uint16_t)(nt + 0x3C0 + ((r + 4) >> 2) * 8 + ((column & 31) >> 2)));
    s_room.pal[r][c] = (uint8_t)((at >> ((((r + 4) & 2) << 1) | (column & 2))) & 3);
}
static void read_name_tables(void)
{
    for (int r = 0; r < ROWS; ++r)
        for (int c = 0; c < s_room.pages * 32; ++c) read_tile(r, c, c);
}

static void follow_room(bool live)
{
    const int area = ram(0x42);
    if (area >= 35 || !s_chr_ok) { s_room.area = -1; return; }
    if (area != s_room.area) {
        const uint8_t kind = fixed(0xC59B + (unsigned)area * 3u);
        s_room.streamed = (kind & 0x80) != 0;
        if (s_room.streamed) {
            read_street_map(area);
        } else {
            if (!live) return;
            s_room.pages = rcr_room_width(area) / 256;
            s_room.bank[0] = fixed(0xC959 + kind * 6u + 4) & 0xFE;
            s_room.bank[1] = fixed(0xC959 + kind * 6u + 5) & 0xFE;
        }
        s_room.area = area;
    }
    if (!s_room.streamed && live) read_name_tables();
}

/* Street lines from the map: picture columns [from, to) show world x + left. */
static void map_line(int y, int left, int from, int to, const uint32_t *color, uint32_t *out, uint8_t *opaque)
{
    const int r = y / 8 - FIELD_TOP / 8, fine = y & 7, world = s_room.pages * 256;
    for (int x = from; x < to; ++x) {
        const int wx = left + x;
        if (wx < 0 || wx >= world) { out[x] = 0xFF000000u; opaque[x] = 2; continue; }
        const uint8_t tile = s_room.tile[r][wx >> 3];
        const uint32_t at = (s_room.bank[tile >> 7] * 1024u + (tile & 127u) * 16u + (uint32_t)fine) % CHR_SIZE;
        const int bit = 7 - (wx & 7);
        const int v = ((s_chr[at] >> bit) & 1) | (((s_chr[at + 8] >> bit) & 1) << 1);
        out[x] = color[v ? s_room.pal[r][wx >> 3] * 4 + v : 0];
        opaque[x] = v != 0;
    }
}

static int half(int a, int b) { return (a + b) >> 1; }     /* same floor for every coordinate */

static void draw_sprites(uint32_t *out, const uint8_t *opaque, const uint8_t *oam, const Scene *scene,
                         const int *dx, const int *dy)
{
    static uint8_t claim[W * H];
    uint8_t count[H] = { 0 };
    memset(claim, 0, sizeof claim);
    uint32_t color[16];
    for (int i = 0; i < 16; ++i) color[i] = cyc_render_color(16 + i);
    for (int s = 0; s < 64; ++s) {
        const uint8_t *o = oam + s * 4;
        if (o[0] >= 0xEF) continue;
        int x = o[3], y = o[0] + 1;
        if (scene && scene->owner[s] < ACTORS) {
            x += dx[scene->owner[s]];
            y += dy[scene->owner[s]];
        }
        const uint8_t attr = o[2];
        for (int r = 0; r < 8; ++r) {
            const int py = y + r;
            if (py < 0 || py >= H) continue;
            count[py]++;
            const uint8_t mask = cyc_render_line_mask(py);
            if (!(mask & 0x10)) continue;
            const int row = (attr & 0x80) ? 7 - r : r;
            uint8_t lo, hi;
            if (scene) {
                const uint32_t at = ((uint32_t)scene->bank[o[1] >> 6] * 1024u + (o[1] & 63u) * 16u + (uint32_t)row) % CHR_SIZE;
                lo = s_chr[at];
                hi = s_chr[(at + 8) % CHR_SIZE];
            } else {
                const uint16_t at = (uint16_t)(cyc_render_line_sprite_table(py) + o[1] * 16 + row);
                lo = cyc_render_chr(at);
                hi = cyc_render_chr((uint16_t)(at + 8));
            }
            for (int c = 0; c < 8; ++c) {
                const int px = x + c;
                if (px < 0 || px >= W || (px < 8 && !(mask & 0x04))) continue;
                const int bit = (attr & 0x40) ? c : 7 - c;
                const int v = ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
                const int at = py * W + px;
                if (!v || claim[at]) continue;
                claim[at] = 1;                             /* the front sprite owns the pixel even behind the background */
                if ((attr & 0x20) && opaque[at]) continue;
                out[at] = color[(attr & 3) * 4 + v];
            }
        }
    }
    for (int y = 0; y < H; ++y) if (count[y] > 8) s_stats.overflow_lines++;
}

static bool same_visible(const uint8_t *a, const uint8_t *b)
{
    for (int s = 0; s < 64; ++s) {
        const bool ha = a[s * 4] >= 0xEF, hb = b[s * 4] >= 0xEF;
        if (ha != hb) return false;
        if (!ha && memcmp(a + s * 4, b + s * 4, 4)) return false;
    }
    return true;
}

/* Where everybody is drawn: the finished step, or half way to it. */
static bool between(int *camera, int *dx, int *dy)
{
    *camera = s_now.camera;
    const bool pair = s_motion && s_age == 0 && s_before.valid && s_before.field && s_before.area == s_now.area &&
                      abs(s_before.camera - s_now.camera) <= 16;
    if (!pair) return false;
    *camera = half(s_before.camera, s_now.camera);
    for (int a = 0; a < ACTORS; ++a) {
        const Actor *p = &s_before.actor[a], *q = &s_now.actor[a];
        int wx = q->x;
        if (p->drawn && q->drawn && p->type == q->type && abs(p->x - q->x) <= 24 && abs(p->y - q->y) <= 24) {
            wx = half(p->x, q->x);
            dy[a] = -(half(p->y, q->y) - q->y);            /* height counts up */
        }
        dx[a] = (wx - *camera) - (q->x - s_now.camera);
    }
    s_stats.between++;
    return true;
}

/* Is the street on screen? Its sprites are one of the last two finished lists.
 * A list caught half built matches neither, but then the street loop is
 * running (s_now is a street scene and recent). While paused no step comes. */
static bool street_showing(void)
{
    if (!s_chr_ok || !s_now.valid || !s_now.field || ram(0x0100) != 0xC0 || s_now.area != ram(0x42)) return false;
    return s_age < 12 || (s_paused && !s_panel);
}

/* Bars, numbers and messages, in picture columns. */
static void overlay(uint32_t *out, int width, int x0, bool street, int camera, const int *dx, const int *dy)
{
    if (!s_hud) return;
    RcrView v = { .out = out, .width = width, .x0 = x0, .street = street, .paused = s_paused, .left = camera - x0 };
    if (street)
        for (int a = 0; a < ACTORS; ++a) {
            const Actor *q = &s_now.actor[a];
            v.actor[a].drawn = q->drawn;
            v.actor[a].type = q->type;
            v.actor[a].world = q->x;
            v.actor[a].x = q->x - s_now.camera + dx[a] + x0;
            v.actor[a].y = 237 - q->y + dy[a];
        }
    rcr_hud_draw(&v);
}

/* ---- HD-2D: the same picture as a scene (hd/rcr_hd.h) ---- */

static void publish_room(RcrHdScene *o)
{
    static uint8_t tile[ROWS][PAGES * 32], pal[ROWS][PAGES * 32], bank[2];
    static int area = -1;
    if (area == s_room.area && o->room_revision && !memcmp(tile, s_room.tile, sizeof tile) && !memcmp(pal, s_room.pal, sizeof pal) &&
        !memcmp(bank, s_room.bank, sizeof bank)) return;
    area = s_room.area;
    memcpy(tile, s_room.tile, sizeof tile);
    memcpy(pal, s_room.pal, sizeof pal);
    memcpy(bank, s_room.bank, sizeof bank);
    for (int r = 0; r < ROWS; ++r) for (int c = 0; c < s_room.pages * 32; ++c) for (int y = 0; y < 8; ++y) {
        const uint32_t at = (bank[tile[r][c] >> 7] * 1024u + (tile[r][c] & 127u) * 16u + (uint32_t)y) % CHR_SIZE;
        for (int x = 0; x < 8; ++x) {
            const int v = ((s_chr[at] >> (7 - x)) & 1) | (((s_chr[at + 8] >> (7 - x)) & 1) << 1);
            o->room[r * 8 + y][c * 8 + x] = (uint8_t)(v ? pal[r][c] * 4 + v : 0);
        }
    }
    o->room_revision++;
}

static void publish_actors(RcrHdScene *o, bool pair)
{
    static uint8_t claim[HD_CELL_H][HD_CELL_W];
    uint32_t color[16];
    for (int i = 0; i < 16; ++i) color[i] = 0xFF000000u | cyc_render_color(16 + i);
    bool listed[ACTORS] = { false };
    o->actors = 0;
    for (int i = 0; i < s_now.pieces; ++i) {               /* whoever starts first is furthest back */
        const int a = s_now.piece[i].owner;
        if (a >= ACTORS || listed[a]) continue;
        listed[a] = true;
        const Actor *p = &s_before.actor[a], *q = &s_now.actor[a];
        RcrHdActor *to = &o->actor[o->actors++];
        const bool same = pair && p->drawn && q->drawn && p->type == q->type && abs(p->x - q->x) <= 24 && abs(p->y - q->y) <= 24;
        to->type = q->type;
        to->x = same ? (float)(p->x + q->x) / 2 : q->x;
        to->z = same ? (float)(p->z + q->z) / 2 : q->z;
        to->h = same ? (float)(p->h + q->h) / 2 : q->h;
        memset(to->pixel, 0, sizeof to->pixel);
        memset(claim, 0, sizeof claim);
        for (int k = s_now.pieces - 1; k >= 0; --k) {      /* front to back */
            const Piece *t = &s_now.piece[k];
            if (t->owner != a || t->y <= 0) continue;
            const int cx = t->x - q->x + HD_FOOT_X, cy = t->y - (237 - q->y) + HD_FOOT_Y;
            for (int r = 0; r < 8; ++r) {
                if (cy + r < 0 || cy + r >= HD_CELL_H) continue;
                const int row = (t->attr & 0x80) ? 7 - r : r, line = t->y + r - FIELD_TOP;
                const uint32_t at = ((uint32_t)s_now.bank[t->tile >> 6] * 1024u + (t->tile & 63u) * 16u + (uint32_t)row) % CHR_SIZE;
                for (int c = 0; c < 8; ++c) {
                    if (cx + c < 0 || cx + c >= HD_CELL_W) continue;
                    const int bit = (t->attr & 0x40) ? c : 7 - c, v = ((s_chr[at] >> bit) & 1) | (((s_chr[at + 8] >> bit) & 1) << 1);
                    if (!v || claim[cy + r][cx + c]) continue;
                    claim[cy + r][cx + c] = 1;
                    const int wx = t->x + c;               /* some parts go behind the scenery, as on the console */
                    if ((t->attr & 0x20) && line >= 0 && line < HD_ROOM_H && wx >= 0 && wx < o->room_width && o->room[line][wx]) continue;
                    to->pixel[cy + r][cx + c] = color[(t->attr & 3) * 4 + v];
                }
            }
        }
    }
}

/* `bars`: the console's 256 columns with the status bar and messages, shown from picture column x0. */
static void publish(int left, int width, bool pair, const uint32_t *bars, int x0)
{
    RcrHdScene *o = rcr_hd_scene();
    o->street = true;
    o->area = s_room.area;
    o->width = width;
    o->room_width = s_room.pages * 256;
    o->left = pair ? (float)(rcr_view_left(s_room.area, s_before.camera, width) + rcr_view_left(s_room.area, s_now.camera, width)) / 2 : (float)left;
    for (int i = 0; i < 16; ++i) o->color[i] = cyc_render_color((i & 3) ? i : 0);
    publish_room(o);
    publish_actors(o, pair);
    memset(o->over, 0, (size_t)width * H * sizeof *o->over);
    o->message = false;
    for (int y = 0; y < H; ++y) {
        if (y == FIELD_TOP) y = FIELD_BOTTOM;
        for (int x = 0; x < W; ++x)
            if (bars[y * W + x] != o->color[0] && x + x0 >= 0 && x + x0 < width) {
                o->over[y * width + x + x0] = 0xFF000000u | bars[y * W + x];
                if (y >= FIELD_BOTTOM + 8) o->message = true;
            }
    }
    RcrView v = { .out = o->over, .width = width, .x0 = x0, .street = true, .paused = s_paused, .left = left };
    if (rcr_hd_note()) rcr_hud_note(&v, 4, 226, rcr_hd_note());
    if (!s_hud) return;
    for (int a = 0; a < ACTORS; ++a) v.actor[a].drawn = false;
    for (int i = 0, n = 0; i < s_now.pieces && n < o->actors; ++i) {
        const int a = s_now.piece[i].owner;
        if (a >= ACTORS || v.actor[a].drawn) continue;
        const RcrHdActor *t = &o->actor[n++];              /* listed in the same order */
        v.actor[a].drawn = true;
        v.actor[a].type = t->type;
        v.actor[a].world = s_now.actor[a].x;
        v.actor[a].x = (int)(rcr_hd_picture_x(o, t->x, t->z) + 0.5f);
        v.actor[a].y = (int)(237 - t->z - t->h);
    }
    rcr_hud_draw(&v);
}

/* The console's own 256 columns: the same scene, with what its name tables hold now. */
static void publish_stock(bool pair, int camera)
{
    follow_room(!s_paused);
    if (s_room.area != ram(0x42)) return;
    const int at = cyc_render_line_scroll_x(FIELD_TOP);
    int off = ((camera - at) & 511);
    if (off >= 256) off -= 512;
    if (s_room.streamed && off > -16 && off < 16)
        for (int c = camera / 8 + 2; c * 8 + 24 <= camera + W && c < s_room.pages * 32; ++c)
            for (int r = 0; r < ROWS; ++r) read_tile(r, c, c & 63);
    static uint32_t bars[W * H];
    memcpy(bars, s_bg, sizeof bars);
    uint8_t oam[256];
    memcpy(oam, cyc_render_oam(), sizeof oam);
    for (int i = 0; i < 64; ++i) if (oam[i * 4] >= FIELD_TOP - 8 && oam[i * 4] < FIELD_BOTTOM) oam[i * 4] = 0xF8;
    draw_sprites(bars, cyc_frame_bg_opaque(), oam, NULL, NULL, NULL);
    publish(rcr_view_left(s_room.area, camera, W), W, pair, bars, 0);
}

static int compose_stock(uint32_t *out)
{
    if (!cyc_render_background(s_bg)) { s_stats.native_frames++; return 0; }
    memcpy(s_opaque, cyc_frame_bg_opaque(), sizeof s_opaque);
    memcpy(out, s_bg, sizeof s_bg);
    int dx[ACTORS] = { 0 }, dy[ACTORS] = { 0 }, camera = 0;

    if (!street_showing()) {
        s_stats.fallback_frames++;
        draw_sprites(out, s_opaque, cyc_render_oam(), NULL, NULL, NULL);
        overlay(out, W, 0, false, 0, dx, dy);
        return 1;
    }
    if (!same_visible(cyc_render_oam(), s_now.listed) && !(s_before.valid && same_visible(cyc_render_oam(), s_before.listed)))
        s_stats.torn_uploads++;
    /* tile banks on screen that the sprites on screen were not drawn for */
    for (int s = 0; s < 64; ++s) {
        const uint8_t *o = cyc_render_oam() + s * 4;
        const Scene *shown = same_visible(cyc_render_oam(), s_now.listed) ? &s_now : &s_before;
        if (o[0] >= 0xEF) continue;
        const uint16_t at = (uint16_t)(cyc_render_line_sprite_table(o[0] + 1) + o[1] * 16);
        bool same = true;
        for (int i = 0; i < 16 && same; ++i)
            same = cyc_render_chr((uint16_t)(at + i)) == s_chr[((uint32_t)shown->bank[o[1] >> 6] * 1024u + (o[1] & 63u) * 16u + (uint32_t)i) % CHR_SIZE];
        if (!same) { s_stats.early_banks++; break; }
    }
    s_stats.scene_frames++;
    const bool pair = between(&camera, dx, dy);
    if (rcr_hd_wanted()) publish_stock(pair, camera);

    /* The street behind them, at the camera these sprites were drawn for. Only
     * when the same routine reproduces the console's own background exactly. */
    bool rebuild = true;
    const int at = cyc_render_line_scroll_x(FIELD_TOP);
    for (int y = FIELD_TOP; y < FIELD_BOTTOM && rebuild; ++y)
        rebuild = cyc_render_line_scroll_x(y) == at;
    static uint32_t line[W];
    static uint8_t  solid[W];
    for (int y = FIELD_TOP; y < FIELD_BOTTOM && rebuild; ++y) {
        bg_line(y, at, line, solid, true);
        rebuild = !memcmp(line, s_bg + y * W, sizeof line);
    }
    /* the scroll on screen is this camera, give or take the step in progress */
    int off = ((camera - at) & 511);
    if (off >= 256) off -= 512;
    if (rebuild && off > -16 && off < 16) {
        s_stats.bg_rebuilt++;
        if (off)
            for (int y = FIELD_TOP; y < FIELD_BOTTOM; ++y) bg_line(y, camera & 511, out + y * W, s_opaque + y * W, true);
    } else {
        s_stats.bg_mismatch++;
        /* keep the console's background; move the actors to its scroll */
        if (off > -16 && off < 16) for (int a = 0; a < ACTORS; ++a) dx[a] += off;
    }
    draw_sprites(out, s_opaque, s_now.oam, &s_now, dx, dy);
    overlay(out, W, 0, true, camera, dx, dy);
    return 1;
}

/* ---- widescreen ---- */

static uint8_t s_solid[WMAX * H];          /* 0 clear, 1 background, 2 outside the street */

static void draw_pieces(uint32_t *out, int width, int left, const int *dx, const int *dy)
{
    static uint8_t claim[WMAX * H];
    memset(claim, 0, (size_t)width * H);
    uint32_t color[16];
    for (int i = 0; i < 16; ++i) color[i] = cyc_render_color(16 + i);
    for (int i = s_now.pieces - 1; i >= 0; --i) {          /* front to back */
        const Piece *p = &s_now.piece[i];
        const int x = p->x - left + dx[p->owner], y = p->y + dy[p->owner];
        for (int r = 0; r < 8 && p->y > 0; ++r) {          /* higher than that the console cannot place a sprite */
            const int py = y + r;
            if (py < 0 || py >= FIELD_BOTTOM + 8) continue;
            const int row = (p->attr & 0x80) ? 7 - r : r;
            const uint32_t at = ((uint32_t)s_now.bank[p->tile >> 6] * 1024u + (p->tile & 63u) * 16u + (uint32_t)row) % CHR_SIZE;
            for (int c = 0; c < 8; ++c) {
                const int px = x + c;
                if (px < 0 || px >= width) continue;
                const int bit = (p->attr & 0x40) ? c : 7 - c;
                const int v = ((s_chr[at] >> bit) & 1) | (((s_chr[at + 8] >> bit) & 1) << 1);
                const int o = py * width + px;
                if (!v || claim[o] || s_solid[o] == 2) continue;
                claim[o] = 1;
                if ((p->attr & 0x20) && s_solid[o]) continue;
                out[o] = color[(p->attr & 3) * 4 + v];
            }
        }
    }
}

/* A screen that is only 256 wide: in the middle, on its own ground colour
 * when its edges have it. */
static int compose_narrow(uint32_t *out, int width, int x0)
{
    if (!cyc_render_background(s_bg)) { s_stats.native_frames++; return 0; }
    static uint32_t mid[W * H];
    memcpy(mid, s_bg, sizeof mid);
    draw_sprites(mid, cyc_frame_bg_opaque(), cyc_render_oam(), NULL, NULL, NULL);
    const uint32_t ground = cyc_render_color(0);
    int plain = 0;
    for (int y = 8; y < H - 8; ++y) plain += s_bg[y * W + 9] == ground && s_bg[y * W + W - 1] == ground;
    const uint32_t margin = plain > (H - 16) * 9 / 10 ? ground : 0xFF000000u;
    for (int y = 0; y < H; ++y) {
        uint32_t *o = out + y * width;
        for (int x = 0; x < width; ++x) o[x] = margin;
        memcpy(o + x0, mid + y * W, W * sizeof *o);
    }
    s_stats.fallback_frames++;
    const int none[ACTORS] = { 0 };
    overlay(out, width, x0, false, 0, none, none);
    return 1;
}

static int compose_wide(uint32_t *out, int width, int x0)
{
    if (!street_showing()) return compose_narrow(out, width, x0);
    follow_room(!s_paused);
    if (s_room.area != ram(0x42) || !cyc_render_background(s_bg)) return compose_narrow(out, width, x0);

    int dx[ACTORS] = { 0 }, dy[ACTORS] = { 0 }, camera;
    const bool pair = between(&camera, dx, dy);
    const int left = rcr_view_left(s_room.area, camera, width), native = camera - left;
    uint32_t color[16];
    for (int i = 0; i < 16; ++i) color[i] = cyc_render_color((i & 3) ? i : 0);

    /* The 256 columns the console has in its name tables come from there (open
     * doors, signs); everything beside them from the map. */
    const int at = cyc_render_line_scroll_x(FIELD_TOP);
    int off = ((camera - at) & 511);
    if (off >= 256) off -= 512;
    bool live = off > -16 && off < 16 && native >= 0 && native + W <= width;
    for (int y = FIELD_TOP; y < FIELD_BOTTOM && live; ++y) live = cyc_render_line_scroll_x(y) == at;
    int from = native, to = native + W;
    if (live && !s_room.streamed) {
        from = left < 0 ? -left : 0;
        to = s_room.pages * 256 - left < width ? s_room.pages * 256 - left : width;
    } else if (live) {
        /* the loader keeps some 90 columns either side as well ($058A, $058C); leave its last strokes alone */
        const int a = (int16_t)(ram(0x58A) | ram(0x58B) << 8) + 48 - left, b = (int16_t)(ram(0x58C) | ram(0x58D) << 8) - 48 - left;
        if (a < from) from = a < 0 ? 0 : a;
        if (b > to) to = b > width ? width : b;
        /* the first column of the street can hold old tiles: the console covers its left eight dots */
        if (from < 8 - left) from = 8 - left;
        if (to > s_room.pages * 256 - left) to = s_room.pages * 256 - left;
        if (to - from > 512) { from = native; to = native + W; }
    }
    for (int y = FIELD_TOP; y < FIELD_BOTTOM; ++y) {
        uint32_t *o = out + y * width;
        uint8_t *solid = s_solid + y * width;
        if (!live) { map_line(y, left, 0, width, color, o, solid); continue; }
        map_line(y, left, 0, from, color, o, solid);
        bg_span(y, (left + from) & 511, to - from, o + from, solid + from, false);
        map_line(y, left, to, width, color, o, solid);
    }
    if (s_check && live) {                                 /* QA: the map against what the console drew */
        static uint32_t line[WMAX];
        static uint8_t solid[WMAX];
        for (int y = FIELD_TOP; y < FIELD_BOTTOM; ++y) {
            map_line(y, left, from, to, color, line, solid);
            int n = 0;
            int fx = -1, lx = 0;
            for (int x = from; x < to; ++x) if (line[x] != out[y * width + x]) { if (fx < 0) fx = x; lx = x; n++; }
            if (n && (s_stats.map_diffs == 0 || ram(0x42) != 0x15)) printf("[RCR] map differs: place %02X line %d camera %d, %d dots at %d-%d of %d-%d, picture %llu\n", ram(0x42), y, camera, n, fx, lx, from, to, (unsigned long long)s_stats.frames);
            s_stats.map_diffs += (unsigned)n;
            s_stats.map_pixels += (unsigned)(to - from);
        }
    }
    /* A gate that opened stays open in the map when it scrolls out to the side. */
    if (live && s_room.streamed)
        for (int c = (left + from + 15) / 8; c * 8 + 16 <= left + to && c < s_room.pages * 32; ++c)
            for (int r = 0; r < ROWS; ++r) read_tile(r, c, c & 63);
    s_stats.wide_frames++;
    s_width = width;
    if (!live) s_stats.wide_mapped++;

    /* status bar above, messages below: in the middle, on their own ground */
    static uint32_t bars[W * H];
    memcpy(bars, s_bg, sizeof bars);
    uint8_t oam[256];
    memcpy(oam, cyc_render_oam(), sizeof oam);
    for (int i = 0; i < 64; ++i) if (oam[i * 4] >= FIELD_TOP - 8 && oam[i * 4] < FIELD_BOTTOM) oam[i * 4] = 0xF8;
    draw_sprites(bars, cyc_frame_bg_opaque(), oam, NULL, NULL, NULL);
    for (int y = 0; y < H; ++y) {
        if (y == FIELD_TOP) y = FIELD_BOTTOM;
        uint32_t *o = out + y * width;
        for (int x = 0; x < width; ++x) o[x] = color[0];
        memcpy(o + x0, bars + y * W, W * sizeof *o);
        memset(s_solid + y * width, 1, (size_t)width);
    }
    /* dx is how far to move from the place under this step's camera; the wide
     * picture counts from its own left edge, which went half way already */
    int mx[ACTORS];
    for (int a = 0; a < ACTORS; ++a) mx[a] = dx[a] + camera - s_now.camera;
    draw_pieces(out, width, left, mx, dy);
    if (s_trace) {                                         /* QA: where everybody is on this picture */
        fprintf(s_trace, "%llu %u %d %02X %d %d %d %d", (unsigned long long)s_stats.frames, s_serial, s_age, ram(0x42), camera, left, at, live);
        for (int a = 0; a < ACTORS; ++a) {
            int n = 0, lx = 9999;
            for (int i = 0; i < s_now.pieces; ++i) if (s_now.piece[i].owner == a) { n++; if (s_now.piece[i].x < lx) lx = s_now.piece[i].x; }
            fprintf(s_trace, " | %d %d %d %d %02X %02X:%02X:%02X:%02X:%02X:%02X", s_now.actor[a].drawn, s_now.actor[a].x - left + mx[a], 237 - s_now.actor[a].y + dy[a], n, ram(0xCB + (unsigned)a), ram(0x48 + (unsigned)a), ram(0x4F + (unsigned)a), ram(0xD3 + (unsigned)a),
                    a == 2 || a == 3 ? ram(0x4F1 + (unsigned)a) : a > 3 ? ram(0x50B + (unsigned)a) : 0, ram(0x74 + (unsigned)a), ram(0x56 + (unsigned)a));
        }
        fputc('\n', s_trace);
    }
    cyc_render_set_native_origin(native);
    if (rcr_hd_wanted()) publish(left, width, pair, bars, x0);
    overlay(out, width, native, true, camera, dx, dy);
    return 1;
}

static int compose(uint32_t *out, int width, int height, int x0, const uint32_t *native, void *user)
{
    (void)native; (void)user;
    s_paused = (ram(0x3F) & 0x20) != 0;
    s_panel = s_paused && ram(0x0110) == 0x0C;
    if (rcr_hd_wanted()) rcr_hd_scene()->street = false;     /* until the street says so */
    if (height != H || width > WMAX || cyc_render_line_sprite16(120)) { s_stats.native_frames++; return 0; }
    if (width == W) return compose_stock(out);
    return compose_wide(out, width, x0);
}

/* ---- host ---- */

void rcr_scene_frame_end(void)
{
    s_stats.frames++;
    if (s_arrived) {
        s_arrived = false;
        s_stats.scene_gap[s_age + 1 < 7 ? s_age + 1 : 7]++;
        if (s_log && s_age == 2) printf("[RCR] three pictures for step %u area %02X at picture %llu\n", s_serial, ram(0x42), (unsigned long long)s_stats.frames);
        s_age = 0;
    } else if (s_age < 1000) {
        s_age++;
    }
}

void rcr_scene_state_loaded(void)
{
    s_now.valid = s_before.valid = false;
    s_building = s_arrived = false;
    s_age = 1000;
    s_room.area = -1;
}

void rcr_scene_power_on(void)
{
    rcr_scene_state_loaded();
    memset(&s_stats, 0, sizeof s_stats);
    const size_t need = cyc_mod_copy_cart_payload(NULL, 0);
    uint8_t *all = need >= CHR_SIZE * 2u ? malloc(need) : NULL;
    s_chr_ok = false;
    if (all && cyc_mod_copy_cart_payload(all, need) == need) {
        memcpy(s_chr, all + need - CHR_SIZE, CHR_SIZE);
        memcpy(s_prg, all, sizeof s_prg);
        s_chr_ok = true;
    }
    free(all);
}

void rcr_scene_check(bool on) { s_check = on; }

void rcr_scene_set(bool clean, bool motion, bool wide, bool hud, bool hd)
{
    clean = clean || wide || hud || hd;                    /* all of them need the finished scene */
    s_hd = hd;
    s_clean = clean;
    s_motion = motion;
    s_wide = wide;
    s_hud = hud;
    nes_mod_set_function_hook_enabled("rcr.actor", clean);
    nes_mod_set_function_hook_enabled("rcr.actors-done", clean);
    cyc_render_capture_background(clean);
    cyc_render_set_compositor(clean ? compose : NULL, NULL);
    cyc_render_set_stock_compositing(clean);
}

NES_MOD_CONSTRUCTOR(register_rcr_scene_hooks)
{
    if (!nes_mod_register_function_entry_plugin("rcr.actor", 0xED0E, hook_actor) ||
        !nes_mod_register_function_entry_plugin("rcr.actors-done", 0xDFE2, hook_done))
        fprintf(stderr, "[RCR] could not register the sprite hooks\n");
}
