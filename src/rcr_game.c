/* rcr_game.c - see rcr_game.h. */
#include "rcr_game.h"
#include "cyc_mod.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint8_t s_prg[0x20000];
static bool s_ok;
const uint8_t *rcr_prg(void) { return s_ok ? s_prg : NULL; }

void rcr_game_power_on(void)
{
    const size_t need = cyc_mod_copy_cart_payload(NULL, 0);
    uint8_t *all = need >= sizeof s_prg ? malloc(need) : NULL;
    s_ok = all && cyc_mod_copy_cart_payload(all, need) == need;
    if (s_ok) memcpy(s_prg, all, sizeof s_prg);
    free(all);
}

bool rcr_in_street(const uint8_t *r) { return r[0x100] == 0xC0 && r[0x40] && !r[0x41] && r[0x42] < AREAS && (r[0x48] | r[0x49]) & 0x80; }
bool rcr_paused(const uint8_t *r) { return (r[0x3F] & 0x20) != 0; }
int  rcr_world_x(const uint8_t *r, int a) { return (int16_t)(r[0x83 + a] | r[0x8C + a] << 8); }
int  rcr_camera(const uint8_t *r) { return (int)(r[0xDC] | r[0xDD] << 8) - r[0x3B]; }
static unsigned fixed16(unsigned a) { return s_prg[0x1C000 + (a & 0x3FFF)] | s_prg[0x1C001 + (a & 0x3FFF)] << 8; }

/* Three bytes a room at $C599. Rooms that stream have seven bytes for every
 * screen; the others name one whole screen, or the first of two. */
int rcr_room_width(int area)
{
    if (!s_ok || area < 0 || area >= AREAS) return 256;
    const unsigned dir = 0xC599u + (unsigned)area * 3u;
    const uint8_t kind = s_prg[0x1C000 + ((dir + 2) & 0x3FFF)];
    if (kind & 0x80) {
        const unsigned first = fixed16(dir);
        unsigned end = 0xC705;
        for (unsigned r = 0; r < AREAS; ++r) {
            const unsigned other = fixed16(0xC599 + r * 3u);
            if (other > first && other < end) end = other;
        }
        const int pages = (int)(end - first) / 7;
        return 256 * (pages < 1 ? 1 : pages > 4 ? 4 : pages);
    }
    for (unsigned r = 0; r < AREAS; ++r)
        if (s_prg[0x1C000 + ((0xC59B + r * 3u) & 0x3FFF)] == kind + 1) return 256;
    return 512;
}

int rcr_view_left(int area, int camera, int width)
{
    const int world = rcr_room_width(area);
    if (world <= width) return -(width - world) / 2;
    const int left = camera - (width - 256) / 2;
    return left < 0 ? 0 : left > world - width ? world - width : left;
}

unsigned rcr_dollars(const uint8_t *r, int p)
{
    const uint8_t *m = r + AT_MONEY + p * 3;
    return (m[2] & 15u) * 100u + (m[1] >> 4) * 10u + (m[1] & 15u);
}

/* The names stay in the cartridge: pointers at PRG $3D24, nine for each gang
 * in the order of the gang numbers, then the people with a name of their own.
 * Letters: $C0-$D9 capitals, $DA-$F3 small, $05 ends. */
void rcr_enemy_name(const uint8_t *r, int a, char out[16])
{
    out[0] = 0;
    const int who = r[0x4F5 + a], member = r[0x4F9 + a];
    if (!s_ok || who >= PERSON_ROXY || (who < GANGS && member > 8)) return;
    const unsigned at = 0x3D24u + (unsigned)(who < GANGS ? who * 9 + member : 81 + who - GANGS) * 2u;
    unsigned p = (unsigned)(s_prg[at] | s_prg[at + 1] << 8) - 0x8000u;
    int n = 0;
    for (; p < 0x4000 && n < 15 && s_prg[p] != 0x05; ++p) {
        const uint8_t c = s_prg[p];
        out[n++] = c >= 0xC0 && c <= 0xD9 ? (char)('A' + c - 0xC0) : c >= 0xDA && c <= 0xF3 ? (char)('A' + c - 0xDA) : ' ';
    }
    out[n] = 0;
}

const char *rcr_gang_name(int who)
{
    static const char *const NAME[GANGS] = { "COWBOYS", "SQUIDS", "GENERIC DUDES", "THE PLAGUE", "JOCKS", "HOME BOYS",
                                             "THE MOB", "INTERNATIONALS", "FRAT GUYS" };
    if (who < 0 || who >= PERSON_ROXY) return "";
    if (who < GANGS) return NAME[who];
    if (who == BOSS_BLADE || who == BOSS_TURK || who == BOSS_MOJO || who == BOSS_THOR) return "ZOMBIES BOSS";
    return "BOSS";
}

bool rcr_enemy_present(const uint8_t *r, int a)
{
    return a >= RCR_ENEMY && a < RCR_OBJECT && (r[0x48 + a] & 0x80) && (r[0x4F1 + a] & 0x80) && r[0x4F5 + a] < PERSON_ROXY;
}
