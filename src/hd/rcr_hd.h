/* rcr_hd.h - the HD-2D picture: the street as a lit, three-dimensional stage.
 *
 * Presentation only. rcr_scene.c copies each picture's state into an RcrHdScene;
 * nothing here reads or writes the machine, so the game cannot notice it.
 * docs/HD2D.md explains the coordinates and the description files. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    HD_ACTORS = 9, HD_CELL_W = 128, HD_CELL_H = 96, HD_FOOT_X = 64, HD_FOOT_Y = 80,     /* where the feet are in a cell */
    HD_ROOM_W = 1024, HD_ROOM_TOP = 32, HD_ROOM_H = 160, HD_LINES = 240, HD_WIDE = 864,
};

/* World units are the console's dots. x along the street, z away from the
 * viewer, h above the ground; a point is on picture line 237 - z - h. */
typedef struct { uint8_t type; float x, z, h; uint32_t pixel[HD_CELL_H][HD_CELL_W]; } RcrHdActor;     /* ARGB, alpha 0 or 255 */

typedef struct {
    bool     street;                         /* false: a menu or shop, which keeps the ordinary picture */
    int      area, width, room_width;
    float    left;                           /* world x of the picture's left edge */
    uint32_t color[16];                      /* the background palette now; [0], [4].. are the ground colour */
    unsigned room_revision;                  /* changes with room[] */
    uint8_t  room[HD_ROOM_H][HD_ROOM_W];     /* palette * 4 + value, 0 for the ground colour */
    int      actors;                         /* back to front, as the game orders them */
    RcrHdActor actor[HD_ACTORS];
    uint32_t over[HD_LINES * HD_WIDE];       /* status bar, messages, bars, numbers; 0 where nothing is */
    bool     message;                        /* something is written below the street */
} RcrHdScene;

typedef enum { HD_LOW, HD_MEDIUM, HD_HIGH, HD_ULTRA, HD_AUTO } RcrHdQuality;
typedef struct {
    RcrHdQuality quality;
    char  light[24];                         /* a section of lights.txt ("plain": as in the game), or "" for the place's own */
    float depth;                             /* 0 flat as on the console .. 1 as designed .. 2 */
    bool  bloom, blur, air, live;            /* live: read the description files again when they change */
    bool  fill;                              /* scenery where the console has its black bars */
} RcrHdSettings;

void        rcr_hd_set(const char *package, const RcrHdSettings *settings);     /* NULL package: off */
bool        rcr_hd_wanted(void);             /* on, and not switched to the original picture for a look */
RcrHdScene *rcr_hd_scene(void);              /* to be filled for every picture while wanted */
float       rcr_hd_picture_x(const RcrHdScene *s, float x, float z);            /* column a world point is drawn at */
bool        rcr_hd_draw(void *window, void *renderer, int width, int height);   /* false: show the ordinary picture */
void        rcr_hd_lost(bool context_gone);
void        rcr_hd_look_back(void);          /* original / HD-2D, at once */
void        rcr_hd_next_view(void);          /* picture, depth, normals, .., wireframe */
const char *rcr_hd_note(void);               /* for authors: a line of figures to show on the picture, or NULL */
int         rcr_hd_view(void);
float       rcr_hd_gpu_ms(void);             /* how long the graphics card takes for a picture, smoothed */
unsigned    rcr_hd_faults(void);             /* errors from OpenGL so far */
bool        rcr_hd_option(const char *name, const char *value);

/* ---- hd_place.c: geometry from the cartridge and the description files ---- */
enum { HD_MARGIN = 64, HD_CANVAS_W = HD_ROOM_W + 2 * HD_MARGIN, HD_MATERIALS = 16, HD_SKY = 48, HD_LAMPS = 8 };
typedef struct { float x, h, z, u, v; int8_t normal[3]; uint8_t material; } HdVertex;
typedef struct { float x, h, z, r, g, b, reach; } HdLamp;
typedef struct { char name[16]; float grain, grain_size, bevel, gloss, pattern, glow, sway, soft; } HdMaterial;
typedef struct {
    int      area, canvas_width;             /* canvas column 0 is world x -HD_MARGIN */
    uint8_t  canvas[HD_LINES][HD_CANVAS_W][2];       /* colour index, layer */
    HdVertex *vertex;
    uint32_t *index;
    int      vertices, indices, vertex_room, index_room;
    HdLamp   lamp[HD_LAMPS];
    int      lamps;
    char     light[24];
    int      skies;                          /* lines of the game's own sky from HD_ROOM_TOP on, as colour indices */
    uint8_t  sky[HD_SKY];
    float    road;                           /* a kerb at this depth and a road before it; 0: none */
    HdMaterial material[HD_MATERIALS];
    int      materials;
    bool     described;                      /* has a file of its own */
} HdPlace;
bool  hd_place_build(HdPlace *p, const RcrHdScene *s, const char *package);
float hd_place_floor(int area, float x, float z, float h);                      /* what somebody at height h stands over */
char *hd_read_text(const char *package, const char *path);                      /* free() it */
