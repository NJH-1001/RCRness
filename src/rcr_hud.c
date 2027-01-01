/* rcr_hud.c - see rcr_hud.h. */
#include "rcr_hud.h"

#include "cyc_chat_font.inc"
#include "cyc_core.h"
#include "cyc_overlay.h"
#include "rcr_ach.h"
#include "rcr_game.h"
#include "rcr_rules.h"
#include "rcr_track.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool s_bars, s_names, s_numbers, s_combo;
void rcr_hud_set(bool bars, bool names, bool numbers, bool combo) { s_bars = bars; s_names = names; s_numbers = numbers; s_combo = combo; }

enum { WHITE = 0xFFFFFF, BLACK = 0x000000, YELLOW = 0xFFE05A, ORANGE = 0xFF9A2E, RED = 0xE8402E, GREEN = 0x58D854, GREY = 0xB8C0CC, GOLD = 0xFFC83A, CYAN = 0x7FE0FF };

static void dot(const RcrView *v, int x, int y, uint32_t c)
{
    if (x >= 0 && x < v->width && y >= 0 && y < 240) v->out[y * v->width + x] = 0xFF000000u | c;
}
static void box(const RcrView *v, int x, int y, int w, int h, uint32_t c)
{
    for (int j = 0; j < h; ++j) for (int i = 0; i < w; ++i) dot(v, x + i, y + j, c);
}

/* small capitals, 4 columns a letter, with a dark rim */
static int small_width(const char *s) { return (int)strlen(s) * 4 - 1; }
static void small(const RcrView *v, int x, int y, uint32_t c, const char *s)
{
    for (int pass = 0; pass < 2; ++pass) {
        int at = x;
        for (const char *p = s; *p; ++p, at += 4) {
            const uint8_t *g = cyc_overlay_glyph(*p);
            for (int r = 0; g && r < 5; ++r)
                for (int b = 0; b < 3; ++b) {
                    if (!(g[r] >> (2 - b) & 1)) continue;
                    if (pass) dot(v, at + b, y + r, c);
                    else for (int j = -1; j < 2; ++j) for (int i = -1; i < 2; ++i) dot(v, at + b + i, y + r + j, BLACK);
                }
        }
    }
}

/* the 8x8 font, each letter as wide as it is */
static int glyph_box(char c, int *first)
{
    if (c < 0x20 || c > 0x7E) c = '?';
    uint8_t any = 0;
    for (int r = 0; r < 8; ++r) any |= CHAT_FONT[c - 0x20][r];
    if (!any) { *first = 0; return 3; }
    int a = 0, b = 7;
    while (!(any >> a & 1)) ++a;
    while (!(any >> b & 1)) --b;
    *first = a;
    return b - a + 1;
}
static int text_width(const char *s) { int w = 0, f; for (; *s; ++s) w += glyph_box(*s, &f) + 1; return w ? w - 1 : 0; }
static void text(const RcrView *v, int x, int y, uint32_t c, const char *s, bool rim)
{
    for (int pass = rim ? 0 : 1; pass < 2; ++pass) {
        int at = x;
        for (const char *p = s; *p; ++p) {
            int f;
            const int w = glyph_box(*p, &f);
            const uint8_t *g = CHAT_FONT[(*p < 0x20 || *p > 0x7E ? '?' : *p) - 0x20];
            for (int r = 0; r < 8; ++r)
                for (int b = 0; b < w; ++b) {
                    if (!(g[r] >> (f + b) & 1)) continue;
                    if (pass) dot(v, at + b, y + r, c);
                    else for (int j = -1; j < 2; ++j) for (int i = -1; i < 2; ++i) dot(v, at + b + i, y + r + j, BLACK);
                }
            at += w + 1;
        }
    }
}

/* ---- over the enemies ---- */

static void nameplates(const RcrView *v, const uint8_t *m)
{
    const RcrTrack *t = rcr_track();
    int before_x = -1000, before_y = 0, before_w = 0;
    for (int a = 2; a < 4; ++a) {
        if (!rcr_enemy_present(m, a) || !v->actor[a].drawn || m[0xCB + a] >= 8) continue;
        /* The picture is a step behind the game. A coin just picked up, or
         * somebody who left, can still be in it when his place already belongs
         * to the next enemy: his bar waits until he is there himself. */
        if (v->actor[a].type >= 8 || abs(v->actor[a].world - rcr_world_x(m, a)) > 24) continue;
        if ((m[0x4F + a] & 0x7F) == 0x19) continue;        /* turning into his coin */
        const int full = t->hp_full[a], hp = m[AT_STAMINA + a];
        if (!full) continue;
        if (!hp && t->down_at[a] && t->clock - t->down_at[a] > 40) continue;
        const int captain = rcr_rules_captain(a), who = m[0x4F5 + a];
        const bool boss = who >= GANGS;
        char name[16], tag[40];
        rcr_enemy_name(m, a, name);
        snprintf(tag, sizeof tag, "%s%s", rcr_gang_name(who), captain ? " CAPTAIN" : "");
        const char *title = captain ? rcr_captain_name(captain) : name;
        const int bar = boss || captain ? 40 : 28;
        int w = bar + 2;
        if (s_names) { if (small_width(tag) > w) w = small_width(tag); if (small_width(title) > w) w = small_width(title); }
        int x = v->actor[a].x;
        if (x > 0 && x < v->width) x = x < w / 2 + 2 ? w / 2 + 2 : x > v->width - w / 2 - 2 ? v->width - w / 2 - 2 : x;
        int y = v->actor[a].y - 45;                        /* under it the head */
        const int tall = (s_bars ? 5 : 0) + (s_names ? 13 : 0);
        if (y - tall < 33) y = 33 + tall;
        if (before_x > -1000 && x - w / 2 < before_x + before_w / 2 + 2 && x + w / 2 > before_x - before_w / 2 - 2 &&
            y > before_y - tall - 1 && y < before_y + tall + 1) {
            y = before_y - tall - 2;                       /* one plate above the other */
            if (y - tall < 33) y = before_y + tall + 2;
        }
        before_x = x; before_y = y; before_w = w;
        int at = y;
        if (s_bars) {
            at -= 5;
            const int n = (hp * bar + full - 1) / full, trail = (t->hp_shown[a] * bar + full - 1) / full;
            box(v, x - bar / 2 - 1, at, bar + 2, 5, BLACK);
            if (boss || captain) { box(v, x - bar / 2 - 1, at, bar + 2, 1, GOLD); box(v, x - bar / 2 - 1, at + 4, bar + 2, 1, GOLD); }
            box(v, x - bar / 2, at + 1, bar, 3, 0x40282C);
            if (trail > n) box(v, x - bar / 2, at + 1, trail, 3, 0xF4F0E0);
            if (!hp && (t->clock >> 3 & 1)) box(v, x - bar / 2, at + 1, bar, 3, 0x9A2018);   /* one more fall and he stays down */
            const uint32_t c = hp * 4 <= full ? RED : hp * 2 <= full ? ORANGE : GREEN;
            box(v, x - bar / 2, at + 1, n, 3, c);
            box(v, x - bar / 2, at + 1, n, 1, c == GREEN ? 0xB4F8A0 : c == ORANGE ? 0xFFD090 : 0xFFA090);
        }
        if (s_names) {
            at -= 7;
            small(v, x - small_width(title) / 2, at, boss || captain ? GOLD : WHITE, title);
            at -= 6;
            small(v, x - small_width(tag) / 2, at, captain ? ORANGE : boss ? RED : CYAN, tag);
        }
    }
}

static void damage_numbers(const RcrView *v)
{
    const RcrTrack *t = rcr_track();
    for (int i = 0; i < POPS; ++i) {
        const RcrPop *p = &t->pop[i];
        const uint32_t age = t->clock - p->born;
        if (!p->damage || age >= 50) continue;
        char s[8];
        if (p->damage == 255) strcpy(s, "KO!"); else snprintf(s, sizeof s, "%u", p->damage);
        const int rise = age < 10 ? (int)age : 10 + (int)(age - 10) / 5;
        const int side = (i & 1) ? 5 : -5;                 /* two at once stay apart */
        const uint32_t c = p->target < 2 ? 0xFF6A5A : p->damage >= 24 ? ORANGE : YELLOW;
        if (age > 40 && (age & 1)) continue;               /* goes with a flicker of its own */
        text(v, p->x - v->left - text_width(s) / 2 + side, 237 - p->y - 34 - rise, c, s, true);
    }
}

static void hit_counter(const RcrView *v)
{
    const RcrTrack *t = rcr_track();
    for (int p = 0; p < 2; ++p) {
        const RcrCombo *c = &t->combo[p];
        const uint32_t age = t->clock - c->last;
        if (c->hits < 2 || age > 100) continue;
        char n[12], d[24];
        snprintf(n, sizeof n, "%u", c->hits);
        snprintf(d, sizeof d, "%u DAMAGE", c->damage);
        const int wide = text_width(n), all = wide + 3 + small_width("HITS");
        const int jump = age < 4 ? 2 : age < 8 ? 1 : 0;
        const int x = p ? v->width - 8 - all : 8, y = 38 - jump;
        const uint32_t col = c->hits >= 20 ? RED : c->hits >= 10 ? ORANGE : c->hits >= 5 ? YELLOW : WHITE;
        text(v, x, y, col, n, true);
        small(v, x + wide + 3, y + 2, col, "HITS");
        small(v, p ? v->width - 8 - small_width(d) : 8, 49, GREY, d);
        const int left = 40 * (int)(100 - age) / 100;      /* time to land the next one */
        box(v, p ? v->width - 8 - 40 : 8, 57, 40, 2, BLACK);
        box(v, p ? v->width - 8 - left : 8, 57, left, 2, col);
    }
}

static void captain_news(const RcrView *v)
{
    static uint32_t since;
    static int shown;
    const RcrTrack *t = rcr_track();
    const int c = rcr_rules_captain(2) ? rcr_rules_captain(2) : rcr_rules_captain(3);
    if (c != shown) { shown = c; since = t->clock; }
    char s[64];
    int player, dollars;
    uint32_t age;
    const int mid = v->width / 2;
    if (c && t->clock - since < 150) {
        const char *who = rcr_captain_name(c), *gang = rcr_gang_name(c - 1);
        snprintf(s, sizeof s, "CAPTAIN OF THE %s", gang + (strncmp(gang, "THE ", 4) ? 0 : 4));
        text(v, mid - text_width(who) / 2, 36, GOLD, who, true);
        small(v, mid - small_width(s) / 2, 47, WHITE, s);
    } else if (rcr_rules_reward(&player, &dollars, &age) && age < 180) {
        text(v, mid - text_width("CAPTAIN DOWN!") / 2, 36, GREEN, "CAPTAIN DOWN!", true);
        snprintf(s, sizeof s, "%s GETS %d DOLLARS, ALL BACK TO FULL STAMINA", player ? "RYAN" : "ALEX", dollars);
        small(v, mid - small_width(s) / 2, 47, WHITE, s);
    }
}

/* ---- an achievement ---- */

static void achievement(const RcrView *v)
{
    uint32_t age;
    const int id = rcr_ach_popup(&age);
    const RcrAchievement *a = rcr_ach_info(id);
    if (!a) return;
    char points[24];
    snprintf(points, sizeof points, "%u POINT%s", a->points, a->points == 1 ? "" : "S");
    int w = text_width(a->title);
    if (w < 92) w = 92;
    w += 42;
    const int h = 38;
    int slide = age < 12 ? (int)(12 - age) * 4 : age > 285 ? (int)(age - 285) * 4 : 0;
    const int x = v->width / 2 - w / 2, y = 240 - 6 - h + slide;
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            const bool edge = !i || !j || i == w - 1 || j == h - 1;
            if ((!i || i == w - 1) && (!j || j == h - 1)) continue;
            dot(v, x + i, y + j, edge ? GOLD : j < h / 2 ? 0x1C2036 : 0x151828);
        }
    uint32_t badge[256];
    rcr_ach_badge(id, true, badge);
    for (int j = 0; j < 32; ++j)
        for (int i = 0; i < 32; ++i)
            if (badge[j / 2 * 16 + i / 2]) dot(v, x + 3 + i, y + 3 + j, badge[j / 2 * 16 + i / 2] & 0xFFFFFF);
    small(v, x + 39, y + 6, GOLD, "ACHIEVEMENT UNLOCKED");
    text(v, x + 39, y + 14, WHITE, a->title, false);
    small(v, x + 39, y + 27, GREY, points);
}

void rcr_hud_draw(const RcrView *v)
{
    const uint8_t *m = cyc_cpu_ram();
    if (v->street) {
        if (s_numbers) damage_numbers(v);
        if (s_bars || s_names) nameplates(v, m);
        if (s_combo) hit_counter(v);
        captain_news(v);
    }
    achievement(v);
}
void rcr_hud_note(const RcrView *v, int x, int y, const char *s) { text(v, x, y, WHITE, s, true); }
