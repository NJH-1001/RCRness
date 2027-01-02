/* hd_place.c - the street as geometry.
 *
 * Every dot of the street picture gets a place in depth: first from the boxes
 * the cartridge itself tests people against (tools/street_boxes.py), then from
 * the place's description file, which says what the backdrop is made of. Dots
 * that lie on one surface become one quad; where neighbours differ in depth, the
 * step between them gets a side.
 *
 * A dot's depth may be moved freely: it always moves along the line of sight
 * (z + h stays the same), so from the front the picture is the original one. */
#include "rcr_hd.h"

#include "mod_runtime.h"
#include "../rcr_game.h"

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { LINES = HD_LINES, COLS = HD_CANVAS_W, BEHIND = 40 /* how far a layer goes on behind a nearer one */ };
enum { SKY, FRONT, FLOOR };                  /* FRONT stands at depth base; FLOOR lies at height base */

typedef struct { uint8_t kind, layer, material; int8_t lift; int16_t base; } Dot;      /* lift: quarter units, towards the viewer */
static Dot     s_dot[LINES][COLS];
static uint8_t s_thick[256];                 /* per layer, units */

static float depth_at(const Dot *d, int line2)       /* line2: twice the line, so edges and middles are whole */
{
    return (d->kind == FLOOR ? 237.0f - d->base - (float)line2 / 2 : d->base) - d->lift / 4.0f;
}

/* ---- the cartridge's boxes ---- */

typedef struct { int top, near_z, far_z; bool ground, open; float x0, lean0, x1, lean1; } Box;
static int read_boxes(int area, Box *out, int room)
{
    const uint8_t *prg = rcr_prg();
    if (!prg || area < 0 || area >= AREAS) return 0;
#define B(a) prg[0x10000 + ((a) & 0x3FFF)]
#define W16(a) (B(a) | B((a) + 1) << 8)
#define LEAN(v) (!(v) ? 0.0f : ((v) & 0x80 ? -1.0f : 1.0f) * ((v) & 1 ? 0.5f : 1.0f))
    unsigned at = (unsigned)W16(0xA822 + area * 2);
    int n = 0;
    for (; n < room && (B(at) & B(at + 1)) != 0xFF; at += 10) {
        const int low = B(at), high = B(at + 1);
        if (high == 0x10) continue;                                    /* the ends of the place */
        Box *b = &out[n++];
        b->open = high == 0x7F;                                        /* a building: nobody gets over it */
        b->top = b->open ? 9999 : (high & 0xF0) == 0x80 ? low : low | high << 8;
        b->ground = !b->open && b->top == 0;
        b->near_z = B(at + 2); b->far_z = B(at + 3);
        b->x0 = (int16_t)W16(at + 4); b->lean0 = LEAN(B(at + 6));
        b->x1 = (int16_t)W16(at + 7); b->lean1 = LEAN(B(at + 9));
    }
    return n;
#undef B
#undef W16
#undef LEAN
}
static bool inside(const Box *b, float x, float z)
{
    return x >= b->x0 + b->lean0 * (z - (float)b->near_z) && x <= b->x1 + b->lean1 * (z - (float)b->near_z);
}

float hd_place_floor(int area, float x, float z, float h)
{
    static Box box[32];
    static int count, have = -1;
    if (have != area) { have = area; count = read_boxes(area, box, 32); }
    float best = 0;
    for (int i = 0; i < count; ++i)
        if (!box[i].open && !box[i].ground && (float)box[i].top <= h + 4 && (float)box[i].top > best && z >= (float)box[i].near_z - 1 &&
            z <= (float)box[i].far_z + 1 && inside(&box[i], x, z)) best = (float)box[i].top;
    return best;
}

/* What is seen first on the way into the picture along each line. */
static void surfaces_from_boxes(int area, int room_width)
{
    Box box[32];
    const int n = read_boxes(area, box, 32);
    for (int l = 0; l < LINES; ++l) for (int c = 0; c < COLS; ++c) {
        const int s = 237 - l;
        int x = c - HD_MARGIN;
        x = x < 0 ? 0 : x >= room_width ? room_width - 1 : x;
        int z = 9999;
        Dot d = { FRONT, 0, 0, 0, 255 };
        for (int i = 0; i < n; ++i) {
            const Box *b = &box[i];
            if (b->ground) {
                if (s < z && s <= b->far_z && inside(b, (float)x, (float)(s < b->near_z ? b->near_z : s))) { z = s; d = (Dot){ FLOOR, 1, 0, 0, 0 }; }
                continue;
            }
            if (b->near_z < z && s >= b->near_z && s - b->near_z <= b->top && inside(b, (float)x, (float)b->near_z)) {
                z = b->near_z; d = (Dot){ FRONT, (uint8_t)(3 + i), 0, 0, (int16_t)b->near_z };
            }
            const int t = s - b->top;
            if (!b->open && t < z && t >= b->near_z && t <= b->far_z && inside(b, (float)x, (float)t)) {
                z = t; d = (Dot){ FLOOR, (uint8_t)(3 + i), 0, 0, (int16_t)b->top };
            }
        }
        if (z == 9999) d = s < 113 ? (Dot){ FLOOR, 1, 0, 0, 0 } : (Dot){ FRONT, 2, 0, 0, 113 };
        s_dot[l][c] = d;
    }
}

/* ---- description files ---- */

char *hd_read_text(const char *package, const char *path)
{
    uint8_t *data = NULL;
    uint32_t size = 0;
    if (!nes_mod_read_package_file(package, path, &data, &size)) return NULL;
    char *text = malloc((size_t)size + 1);
    if (text) { memcpy(text, data, size); text[size] = 0; }
    nes_mod_runtime_free_blob_c(data);
    return text;
}

static char *next_line(char **at, int *number)
{
    while (*at && **at) {
        char *line = *at, *end = strpbrk(line, "\r\n"), *note;
        ++*number;
        if (end) { *at = end + (end[0] == '\r' && end[1] == '\n' ? 2 : 1); *end = 0; } else *at = line + strlen(line);
        if ((note = strchr(line, '#'))) *note = 0;
        while (isspace((unsigned char)*line)) ++line;
        if (*line) return line;
    }
    return NULL;
}
static bool word(char **at, char *out, size_t room)
{
    while (isspace((unsigned char)**at)) ++*at;
    size_t n = 0;
    while (**at && !isspace((unsigned char)**at)) { if (n + 1 < room) out[n++] = **at; ++*at; }
    out[n] = 0;
    return n > 0;
}

static void read_materials(HdPlace *p, const char *package)
{
    p->materials = 1;
    memset(p->material, 0, sizeof p->material);
    strcpy(p->material[0].name, "plain");
    char *text = hd_read_text(package, "materials.txt");
    int number = 0;
    for (char *at = text, *line; (line = next_line(&at, &number));) {
        char name[16], pair[48];
        word(&line, name, sizeof name);
        HdMaterial *m = NULL;
        for (int i = 0; i < p->materials; ++i) if (!strcmp(p->material[i].name, name)) m = &p->material[i];
        if (!m) {
            if (p->materials >= HD_MATERIALS) { fprintf(stderr, "[HD] materials.txt:%d: more than %d materials\n", number, HD_MATERIALS); continue; }
            m = &p->material[p->materials++];
            snprintf(m->name, sizeof m->name, "%s", name);
        }
        while (word(&line, pair, sizeof pair)) {
            static const struct { const char *key; size_t at; } KEY[] = {
                { "grain", offsetof(HdMaterial, grain) }, { "size", offsetof(HdMaterial, grain_size) }, { "bevel", offsetof(HdMaterial, bevel) },
                { "gloss", offsetof(HdMaterial, gloss) }, { "pattern", offsetof(HdMaterial, pattern) }, { "glow", offsetof(HdMaterial, glow) },
                { "sway", offsetof(HdMaterial, sway) }, { "soft", offsetof(HdMaterial, soft) },
            };
            char *eq = strchr(pair, '=');
            bool known = false;
            if (eq) {
                *eq = 0;
                for (size_t i = 0; i < sizeof KEY / sizeof KEY[0]; ++i)
                    if (!strcmp(KEY[i].key, pair)) { *(float *)((char *)m + KEY[i].at) = (float)atof(eq + 1); known = true; }
            }
            if (!known) fprintf(stderr, "[HD] materials.txt:%d: what is \"%s\"?\n", number, pair);
        }
    }
    free(text);
}

static unsigned scatter(unsigned x, unsigned y) { unsigned h = x * 374761393u + y * 668265263u; h = (h ^ h >> 13) * 1274126177u; return h ^ h >> 16; }

static void describe(HdPlace *p, const char *package, int room_width)
{
    char path[40];
    snprintf(path, sizeof path, "places/%02X.txt", p->area);
    char *text = hd_read_text(package, path);
    p->described = text != NULL;
    p->lamps = 0; p->road = 0; p->skies = 0;
    p->light[0] = 0;
    memset(s_thick, 4, sizeof s_thick);
    char names[256][16] = { { 0 } };
    int layers = 64, number = 0;
    for (char *at = text, *line; (line = next_line(&at, &number));) {
#define COMPLAIN(...) do { fprintf(stderr, "[HD] %s:%d: ", path, number); fprintf(stderr, __VA_ARGS__); fputc('\n', stderr); } while (0)
        char what[16], item[96];
        word(&line, what, sizeof what);
        if (!strcmp(what, "light")) { word(&line, p->light, sizeof p->light); continue; }
        if (!strcmp(what, "road")) { if (sscanf(line, "%f", &p->road) != 1) COMPLAIN("road Z"); continue; }
        if (!strcmp(what, "lamp")) {
            float v[7];
            if (sscanf(line, "%f %f %f %f %f %f %f", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6]) != 7) { COMPLAIN("lamp X H Z R G B REACH"); continue; }
            if (p->lamps < HD_LAMPS) p->lamp[p->lamps++] = (HdLamp){ v[0], v[1], v[2], v[3], v[4], v[5], v[6] };
            else COMPLAIN("more than %d lamps", HD_LAMPS);
            continue;
        }
        if (!strcmp(what, "copy")) {                       /* dots from elsewhere in the street picture */
            int v[8] = { 0, 0, 0, 0, 0, 0, 1, 1 };
            if (sscanf(line, "%d %d %d %d %d %d %d %d", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]) < 6) { COMPLAIN("copy X0 L0 X1 L1 TO_X TO_L [TIMES_ACROSS TIMES_DOWN]"); continue; }
            const int w = v[2] - v[0] + 1, h = v[3] - v[1] + 1;
            for (int j = 0; j < h * v[7]; ++j) for (int i = 0; i < w * v[6]; ++i) {
                const int sx = v[0] + i % w + HD_MARGIN, sl = v[1] + j % h, dx = v[4] + i + HD_MARGIN, dl = v[5] + j;
                if (sx >= 0 && sx < COLS && sl >= 0 && sl < LINES && dx >= 0 && dx < COLS && dl >= 0 && dl < LINES) p->canvas[dl][dx][0] = p->canvas[sl][sx][0];
            }
            continue;
        }
        Dot d = { 0 };
        float base = 0;
        if (!strcmp(what, "front") || !strcmp(what, "floor")) {
            d.kind = what[1] == 'r' ? FRONT : FLOOR;
            if (sscanf(line, "%f", &base) != 1) { COMPLAIN("%s needs a %s", what, d.kind == FRONT ? "depth" : "height"); continue; }
            word(&line, item, sizeof item);
            d.base = (int16_t)base;
        } else if (strcmp(what, "sky") && strcmp(what, "paint")) {
            COMPLAIN("what is \"%s\"?", what);
            continue;
        }
        int r[4];
        bool ok = true;
        for (int i = 0; i < 4 && ok; ++i) ok = word(&line, item, sizeof item) && sscanf(item, "%d", &r[i]) == 1;
        if (!ok) { COMPLAIN("needs X0 LINE0 X1 LINE1"); continue; }
        if (r[0] <= 0) r[0] = -HD_MARGIN;                  /* the ends of the street go on beside it */
        if (r[2] >= room_width - 1) r[2] = room_width + HD_MARGIN - 1;
        unsigned only = 0xFFFF;
        int lift[16] = { 0 }, rough = 0, thick = -1, color = -1;
        bool lifted = false, painted = false;
        char name[16] = "";
        while (word(&line, item, sizeof item)) {
            char *v = strchr(item, '=');
            if (!v) { COMPLAIN("what is \"%s\"?", item); continue; }
            *v++ = 0;
            if (!strcmp(item, "only") || !strcmp(item, "not")) {
                unsigned set = 0;
                for (char *q = v; q && *q; q = strchr(q, ',') ? strchr(q, ',') + 1 : NULL) set |= 1u << (atoi(q) & 15);
                only = item[0] == 'o' ? set : ~set & 0xFFFF;
            } else if (!strcmp(item, "lift")) {            /* colour:units,... towards the viewer */
                lifted = true;
                for (char *q = v; q && *q; q = strchr(q, ',') ? strchr(q, ',') + 1 : NULL) {
                    int k; float u;
                    if (sscanf(q, "%d:%f", &k, &u) == 2) lift[k & 15] = (int)lroundf(u * 4);
                }
            } else if (!strcmp(item, "rough")) { rough = (int)lroundf((float)atof(v) * 4); lifted = true;
            } else if (!strcmp(item, "thick")) thick = atoi(v);
            else if (!strcmp(item, "name")) snprintf(name, sizeof name, "%.15s", v);
            else if (!strcmp(item, "color")) color = atoi(v) & 15;
            else if (!strcmp(item, "mat")) {
                int m = 0;
                while (m < p->materials && strcmp(p->material[m].name, v)) ++m;
                if (m == p->materials) COMPLAIN("no material \"%s\"", v); else { d.material = (uint8_t)m; painted = true; }
            } else COMPLAIN("what is \"%s\"?", item);
        }
        if (d.kind) {                                      /* rows of one name are one layer */
            int k = 64;
            if (name[0]) while (k < layers && strcmp(names[k], name)) ++k; else k = layers;
            if (k == layers) { if (layers < 255) layers++; snprintf(names[k], sizeof names[k], "%.15s", name); }
            d.layer = (uint8_t)k;
            if (thick >= 0) s_thick[k] = (uint8_t)thick;
        }
        for (int l = r[1] < 0 ? 0 : r[1]; l <= r[3] && l < LINES; ++l)
            for (int x = r[0]; x <= r[2]; ++x) {
                const int c = x + HD_MARGIN;
                if (c < 0 || c >= COLS) continue;
                const int k = p->canvas[l][c][0] & 15;
                if (!(only >> k & 1)) continue;
                Dot *t = &s_dot[l][c];
                if (!strcmp(what, "sky")) { *t = (Dot){ SKY, 0, 0, 0, 0 }; continue; }
                if (color >= 0) p->canvas[l][c][0] = (uint8_t)color;
                if (d.kind) { const uint8_t keep = t->material; *t = d; if (!painted) t->material = keep; } else if (painted) t->material = d.material;
                if (lifted) t->lift = (int8_t)(lift[k] + (rough ? (int)(scatter((unsigned)c, (unsigned)l) % (unsigned)(rough + 1)) : 0));
            }
    }
    for (int l = HD_ROOM_TOP; l < HD_ROOM_TOP + HD_SKY; ++l) {             /* the sky as the game paints it: one colour a line */
        int count[16] = { 0 }, best = -1;
        for (int c = HD_MARGIN; c < HD_MARGIN + room_width; ++c)
            if (s_dot[l][c].kind == SKY) { const int k = p->canvas[l][c][0] & 15; if (++count[k] > (best < 0 ? 0 : count[best])) best = k; }
        if (best < 0) break;
        p->sky[p->skies++] = (uint8_t)best;
    }
    free(text);
}

/* ---- the mesh ---- */

static uint32_t vertex(HdPlace *p, float x, float line, float z, float u, float v, const int8_t n[3], uint8_t material)
{
    if (p->vertices == p->vertex_room) {
        const int room = p->vertex_room ? p->vertex_room * 2 : 1 << 16;
        HdVertex *more = realloc(p->vertex, (size_t)room * sizeof *more);
        if (!more) return 0;
        p->vertex = more;
        p->vertex_room = room;
    }
    p->vertex[p->vertices] = (HdVertex){ x - HD_MARGIN, 237.0f - line - z, z, u, v, { n[0], n[1], n[2] }, material };
    return (uint32_t)p->vertices++;
}
static void quad(HdPlace *p, const uint32_t k[4])
{
    if (p->indices + 6 > p->index_room) {
        const int room = p->index_room ? p->index_room * 2 : 1 << 17;
        uint32_t *more = realloc(p->index, (size_t)room * sizeof *more);
        if (!more) return;
        p->index = more;
        p->index_room = room;
    }
    static const int ORDER[6] = { 0, 1, 2, 2, 1, 3 };
    for (int i = 0; i < 6; ++i) p->index[p->indices++] = k[ORDER[i]];
}
/* columns [c0, c1), lines [l0, l1) of one surface; u runs from u0 to u1 */
static void face(HdPlace *p, const Dot *d, int c0, int c1, int l0, int l1, float u0, float u1)
{
    static const int8_t UP[3] = { 0, 127, 0 }, FORWARD[3] = { 0, 0, -127 };
    const int8_t *n = d->kind == FLOOR ? UP : FORWARD;
    const float z0 = depth_at(d, l0 * 2), z1 = depth_at(d, l1 * 2);
    const float e = 0.03f, x0 = (float)c0 - e, x1 = (float)c1 + e, t = (float)l0 - e, b = (float)l1 + e;      /* a hair over, so no pinholes between neighbours */
    const uint32_t k[4] = { vertex(p, x0, t, z0, u0, (float)l0, n, d->material), vertex(p, x0, b, z1, u0, (float)l1, n, d->material),
                            vertex(p, x1, t, z0, u1, (float)l0, n, d->material), vertex(p, x1, b, z1, u1, (float)l1, n, d->material) };
    quad(p, k);
}

static bool alike(const Dot *a, const Dot *b) { return !memcmp(a, b, sizeof *a); }

static void build_mesh(HdPlace *p)
{
    static uint8_t done[LINES][COLS];
    const int w = p->canvas_width;
    p->vertices = p->indices = 0;
    memset(done, 0, sizeof done);
    for (int l = 0; l < LINES; ++l) for (int c = 0; c < w; ++c) {
        const Dot *d = &s_dot[l][c];
        if (d->kind == SKY || done[l][c]) continue;
        int c1 = c + 1, l1 = l + 1;
        while (c1 < w && !done[l][c1] && alike(d, &s_dot[l][c1])) ++c1;
        for (bool whole = true; l1 < LINES; ++l1) {
            for (int i = c; i < c1 && whole; ++i) whole = !done[l1][i] && alike(d, &s_dot[l1][i]);
            /* lying surfaces in strips: the way into the picture is not straight on the screen, least of all at depth 113 */
            if (!whole || (d->kind == FLOOR && (l1 % 8 == 0 || depth_at(d, l1 * 2) == 113))) break;
        }
        for (int j = l; j < l1; ++j) memset(&done[j][c], 1, (size_t)(c1 - c));
        face(p, d, c, c1, l, l1, (float)c, (float)c1);
    }
    /* the steps between neighbours, and the thickness at the edge of a layer */
    for (int l = 0; l < LINES; ++l) for (int c = 0; c <= w; ++c) {
        const Dot *a = c ? &s_dot[l][c - 1] : NULL, *b = c < w ? &s_dot[l][c] : NULL;
        for (int side = 0; side < 2; ++side) {             /* the right side of a, the left side of b */
            const Dot *d = side ? b : a, *o = side ? a : b;
            if (!d || d->kind == SKY) continue;
            const float z = depth_at(d, l * 2 + 1);
            float to = z + s_thick[d->layer];
            if (o && o->kind && o->layer == d->layer && depth_at(o, l * 2 + 1) < to) to = depth_at(o, l * 2 + 1);
            else if (!o || (d->kind == FLOOR && o->kind == FLOOR)) continue;
            if (to <= z) continue;
            const int8_t n[3] = { side ? -127 : 127, 0, 0 };
            const float u = (float)c + (side ? 0.5f : -0.5f), v = (float)l + 0.5f, tilt = d->kind == FLOOR ? 0.5f : 0;
            const uint32_t k[4] = { vertex(p, (float)c, (float)l, z + tilt, u, v, n, d->material), vertex(p, (float)c, (float)l + 1, z - tilt, u, v, n, d->material),
                                    vertex(p, (float)c, (float)l, to + tilt, u, v, n, d->material), vertex(p, (float)c, (float)l + 1, to - tilt, u, v, n, d->material) };
            quad(p, k);
        }
    }
    for (int l = 1; l < LINES; ++l) for (int c = 0; c < w; ++c)
        for (int side = 0; side < 2; ++side) {             /* never seen from the front; they throw shadows and show to a moved eye */
            const Dot *d = &s_dot[side ? l : l - 1][c], *o = &s_dot[side ? l - 1 : l][c];
            if (d->kind != FRONT || o->kind == SKY || o->layer != d->layer) continue;
            const float z = depth_at(d, l * 2), to = depth_at(o, l * 2);
            if (to <= z) continue;
            const int8_t n[3] = { 0, side ? 127 : -127, 0 };
            const float u = (float)c + 0.5f, v = (float)l + (side ? 0.5f : -0.5f);
            const uint32_t k[4] = { vertex(p, (float)c, (float)l, z, u, v, n, d->material), vertex(p, (float)c, (float)l, to, u, v, n, d->material),
                                    vertex(p, (float)c + 1, (float)l, z, u, v, n, d->material), vertex(p, (float)c + 1, (float)l, to, u, v, n, d->material) };
            quad(p, k);
        }
    /* Behind something nearer a layer goes on, as its own mirror image: what an eye beside the middle looks at there. */
    for (int l = 0; l < LINES; ++l) for (int c = 1; c < w; ++c)
        for (int side = 0; side < 2; ++side) {             /* side 0: a surface ends at c and goes on to the right */
            const Dot *d = side ? &s_dot[l][c] : &s_dot[l][c - 1], *o = side ? &s_dot[l][c - 1] : &s_dot[l][c];
            if (d->kind == SKY || o->kind == SKY || o->layer == d->layer || depth_at(o, l * 2 + 1) >= depth_at(d, l * 2 + 1)) continue;
            int n = 1, own = 1;
            while (n < BEHIND && c + (side ? -n - 1 : n) >= 0 && c + (side ? -n - 1 : n) < w) {
                const Dot *q = &s_dot[l][side ? c - n - 1 : c + n];
                if (q->kind == SKY || q->layer == d->layer || depth_at(q, l * 2 + 1) >= depth_at(d, l * 2 + 1)) break;
                ++n;
            }
            while (own < n && c + (side ? own : -own - 1) >= 0 && c + (side ? own : -own - 1) < w && s_dot[l][side ? c + own : c - own - 1].layer == d->layer) ++own;
            Dot back = *d;
            back.lift = (int8_t)(back.lift > -126 ? back.lift - 1 : back.lift);
            if (side) face(p, &back, c - n, c, l, l + 1, (float)(c + own), (float)c);
            else face(p, &back, c, c + n, l, l + 1, (float)c, (float)(c - own));
        }
}

bool hd_place_build(HdPlace *p, const RcrHdScene *s, const char *package)
{
    p->area = s->area;
    p->canvas_width = s->room_width + 2 * HD_MARGIN;
    for (int l = 0; l < LINES; ++l) for (int c = 0; c < p->canvas_width; ++c) {
        int x = c - HD_MARGIN, r = l - HD_ROOM_TOP;
        if (x < 0) x = -1 - x;                             /* beyond the ends: mirrored */
        if (x >= s->room_width) x = 2 * s->room_width - 1 - x;
        if (r < 0) r = -1 - r;
        if (r >= HD_ROOM_H) r = HD_ROOM_H - 1 - (r - HD_ROOM_H) % 16;
        p->canvas[l][c][0] = s->room[r][x];
    }
    surfaces_from_boxes(s->area, s->room_width);
    read_materials(p, package);
    describe(p, package, s->room_width);
    /* below the street the ground goes on towards the viewer */
    for (int l = HD_ROOM_TOP + HD_ROOM_H; l < LINES; ++l) memcpy(s_dot[l], s_dot[HD_ROOM_TOP + HD_ROOM_H - 1], sizeof s_dot[l]);
    for (int l = 0; l < LINES; ++l) for (int c = 0; c < p->canvas_width; ++c) p->canvas[l][c][1] = s_dot[l][c].layer;
    build_mesh(p);
    return p->indices > 0;
}
