/* rcr_rules.c - see rcr_rules.h. */
#include "rcr_rules.h"

#include "cyc_core.h"
#include "cyc_mod.h"
#include "mod_function_hooks.h"
#include "mod_runtime.h"
#include "mod_savestate.h"
#include "rcr_game.h"

#include <stdio.h>
#include <string.h>

static unsigned s_cheats;
static int s_one_in, s_view = 256;

/* The part of it that is machine state: saved, loaded and rolled back. */
static struct {
    uint32_t dice;
    uint8_t  captain[2];       /* by enemy slot: 0, or 1 + gang */
    uint8_t  last_hit[2];      /* the player who hit that enemy last */
    uint8_t  rest;             /* gang members to pass before the next captain */
    uint8_t  forced;
    uint8_t  reward_to, reward;
    uint32_t reward_age;
} S;

static const uint8_t *R(void) { return cyc_cpu_ram(); }
static void poke(unsigned a, unsigned v) { cyc_mod_poke((uint16_t)a, (uint8_t)v); }

void rcr_rules_reset(void) { s_cheats = 0; s_one_in = 0; s_view = 256; }
void rcr_rules_cheat(unsigned bit) { s_cheats |= bit; }
unsigned rcr_rules_cheats(void) { return s_cheats; }
void rcr_rules_captains(int one_in) { s_one_in = one_in; }
void rcr_rules_view(int width) { s_view = width; }
void rcr_rules_power_on(void) { memset(&S, 0, sizeof S); S.dice = 0x52435249u; S.reward_age = 0xFFFF; }
void rcr_rules_force_captain(void) { S.forced = 1; }

static void result(uint8_t a, bool carry)                  /* A and the flags an SBC leaves */
{
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a = a;
    r.p = (uint8_t)((r.p & ~0x83) | (a & 0x80) | (a ? 0 : 2) | (carry ? 1 : 0));
    cyc_mod_set_regs(&r);
}

/* ---- the wider view ----
 * Seven places ask where something is on the 256-column screen. With a wider
 * picture the answer has to be about what is on the picture. */

/* $82E1: X is a fighter, its place relative to the camera goes to $000A,Y;
 * blows land only on the screen. Give both fighters of a pair a common origin
 * near the first one, wherever they are. */
static int hook_reach(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    const uint8_t *m = R();
    if (m[0x1A] > 7 || r.x > 7) return 0;
    int origin = rcr_world_x(m, m[0x1A]) - 64;
    if (origin < 0) origin = 0;
    const int at = rcr_world_x(m, r.x) - origin;
    poke(0x0Au + r.y, (unsigned)at & 255u);
    result((uint8_t)(at >> 8), at >= 0);
    return 0;
}

static bool in_view(int actor)
{
    const uint8_t *m = R();
    const int x = rcr_world_x(m, actor), left = rcr_view_left(m[0x42], (int)(m[0xDC] | m[0xDD] << 8), s_view);
    return x >= left + 16 && x < left + s_view - 16;
}

/* $B4B7: has a boss come into view? $BC21: would somebody appear out of thin
 * air? X is the enemy. */
static int hook_seen(uint16_t pc)
{
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (r.x > 3) return 0;
    const bool seen = in_view(r.x);
    poke(pc == 0xB4B7 ? 0x1A : 0x1C, 128);
    result(seen ? 0 : 2, true);
    return 0;
}

/* On the picture, or not yet `slack` beyond its edge? The ends of the street
 * count as an edge too: nobody gets further than that. */
static bool on_picture(int actor, int slack, int street_slack)
{
    const uint8_t *m = R();
    const int x = rcr_world_x(m, actor), left = rcr_view_left(m[0x42], (int)(m[0xDC] | m[0xDD] << 8), s_view);
    return x >= left - slack && x < left + s_view + slack && x >= -street_slack && x < rcr_room_width(m[0x42]) + street_slack;
}

/* $9688: somebody running away is taken out of the game once off the screen.
 * $93A5: passing traffic turns round and comes back as something else.
 * $B533: what somebody says is shown only if he is on the screen.
 * $9BFB: a boss waits until he is well inside it. X is the one. */
static int hook_gone(uint16_t pc)
{
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (r.x > 6) return 0;
    const bool here = pc == 0x9688 ? on_picture(r.x, 12, 0) : pc == 0x93A5 ? on_picture(r.x, 14, 10) : pc == 0x9BFB ? in_view(r.x) : on_picture(r.x, 0, 0);
    if (pc == 0x93A5 || pc == 0x9BFB) poke(0x1A, 128);
    result(here ? 0 : 1, true);
    return 0;
}

/* ---- cheats ---- */

static bool players(const uint8_t *m, int p) { return (m[0x48 + p] & 0x80) != 0; }

void rcr_rules_frame_begin(void)
{
    const uint8_t *m = R();
    if (S.reward_age < 0xFFFF && !rcr_paused(m)) S.reward_age++;
    if (!(s_cheats & (CHEAT_HEALTH | CHEAT_WILL | CHEAT_MONEY | CHEAT_STATS | CHEAT_TECHNIQUES))) return;
    if (m[0x100] != 0xC0 || m[0x41] || !m[0x40]) return;   /* only while walking about, never into a menu's work space */
    for (int p = 0; p < 2; ++p) {
        if (!players(m, p)) continue;
        if (s_cheats & CHEAT_STATS) {
            static const uint16_t STAT[] = { AT_PUNCH, AT_KICK, AT_WEAPON, AT_THROW, AT_AGILITY, AT_DEFENSE, AT_STRENGTH, AT_WILL };
            for (unsigned i = 0; i < sizeof STAT / sizeof STAT[0]; ++i) if (m[STAT[i] + p] != STAT_MAX) poke(STAT[i] + (unsigned)p, STAT_MAX);
            if (m[AT_MAX_POWER + p] != POWER_MAX) poke(AT_MAX_POWER + (unsigned)p, POWER_MAX);
        }
        if (s_cheats & CHEAT_HEALTH) {
            const uint8_t full = m[AT_MAX_POWER + p] ? m[AT_MAX_POWER + p] : 63;
            if (m[AT_STAMINA + p] < full) poke(AT_STAMINA + (unsigned)p, full);
        }
        if ((s_cheats & CHEAT_WILL) && m[AT_WILL + p] < STAT_MAX) poke(AT_WILL + (unsigned)p, STAT_MAX);
        if ((s_cheats & CHEAT_TECHNIQUES) && (m[AT_TECHNIQUES + p] & TECH_ALL) != TECH_ALL)
            poke(AT_TECHNIQUES + (unsigned)p, m[AT_TECHNIQUES + p] | TECH_ALL);
        if (s_cheats & CHEAT_MONEY) {
            const unsigned at = AT_MONEY + (unsigned)p * 3u;
            poke(at, 0x99); poke(at + 1, 0x99); poke(at + 2, 0x09);
        }
    }
}

/* $8CEF: $04 was hit by $05, the damage is in $07. */
static int hook_blow(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    const uint8_t *m = R();
    const unsigned target = m[4], by = m[5];
    if (target < 2 || target > 3) return 0;
    unsigned who = by;
    if (who > 1 && who < 7 && (who >= 4 || (m[0x4F + who] & 0x7F) == DO_THROWN)) who = m[0x3B7 + who];   /* thrown by */
    if (who > 1) return 0;
    S.last_hit[target - 2] = (uint8_t)who;
    if (s_cheats & CHEAT_ONE_HIT) {                        /* all his stamina, off his feet, and no will to get up */
        poke(7, 255);
        if (m[6] < 0x21) poke(6, 0x21);
        poke(AT_WILL + target, 0);
    }
    return 0;
}

/* $805D: A is the mode; bit 1 is the two-player game where friends cannot hurt each other. */
static int hook_friends(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated() || !(s_cheats & CHEAT_NO_FRIENDLY_FIRE)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    r.a |= 2;
    cyc_mod_set_regs(&r);
    return 0;
}

/* $A31B: A is the runner's agility on its way to becoming a speed. */
static int hook_speed(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated() || !(s_cheats & CHEAT_SPEED)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (r.x < 2) { r.a = 0x7F; cyc_mod_set_regs(&r); }
    return 0;
}

/* $EC58 halves the money of a player who was knocked out. */
static int hook_purse(uint16_t pc) { (void)pc; return !cyc_mod_isolated() && (s_cheats & CHEAT_KEEP_MONEY); }

/* $AFA7 counts a coin's bounces; at seven it is gone. */
static int hook_coin(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated() || !(s_cheats & CHEAT_COINS_STAY)) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (r.x < 7 && R()[0x68 + r.x] >= 4) poke(0x68u + r.x, 3);
    return 0;
}

/* ---- captains ----
 * Now and then the next gang member is the gang's captain: as strong as a
 * boss, with a face of his own, and he carries a prize. For the game he stays
 * an ordinary member, so no boss counts as beaten and no gate opens. */

static uint32_t roll(void)
{
    S.dice ^= S.dice << 13; S.dice ^= S.dice >> 17; S.dice ^= S.dice << 5;
    return S.dice;
}

const char *rcr_captain_name(int captain)
{
    static const char *const NAME[GANGS] = { "TUMBLEWEED", "INKY", "BRAND X", "TYPHOID", "VARSITY", "STOOP KID", "THE DON",
                                             "PASSPORT", "KEGGERS" };
    return captain >= 1 && captain <= GANGS ? NAME[captain - 1] : "";
}
int rcr_rules_captain(int a) { return a == 2 || a == 3 ? S.captain[a - 2] : 0; }

/* $B47A: enemy X is ready, about to be let into the street. */
static int hook_arrival(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    const uint8_t *m = R();
    const unsigned x = r.x;
    if (x < 2 || x > 3) return 0;
    S.captain[x - 2] = 0;
    S.last_hit[x - 2] = 0;
    const unsigned gang = m[0x4F5 + x];
    if ((!s_one_in && !S.forced) || gang >= GANGS || S.captain[3 - x]) return 0;
    S.dice += m[0x52B] * 0x9E3779B1u + m[0x83];            /* the players' timing stirs it */
    if (!S.dice) S.dice = 1;
    const uint32_t dice = roll();
    if (!S.forced) {
        if (S.rest) { S.rest--; return 0; }
        if (dice % (unsigned)s_one_in) return 0;
    }
    S.forced = 0;
    S.rest = 3;
    S.captain[x - 2] = (uint8_t)(1 + gang);
    static const uint16_t STAT[] = { AT_PUNCH, AT_KICK, AT_WEAPON, AT_THROW, AT_AGILITY, AT_DEFENSE, AT_STRENGTH, AT_WILL };
    for (unsigned i = 0; i < sizeof STAT / sizeof STAT[0]; ++i) {
        const unsigned v = m[STAT[i] + x] * 3u / 2u + 8u;
        poke(STAT[i] + x, v > STAT_MAX ? STAT_MAX : v);
    }
    unsigned hp = m[AT_STAMINA + x] * 2u + 36u;
    if (m[AT_LEVEL] >= 2) hp += 12;
    poke(AT_STAMINA + x, hp > 120 ? 120 : hp);
    /* one of the eight boss heads; same build as every gang member */
    static const uint8_t FACE[GANGS] = { 0x5B, 0x58, 0x54, 0x5A, 0x59, 0x57, 0x55, 0x56, 0x54 };
    poke(0x522u + (x & 1u), FACE[gang]);
    return 0;
}

/* $A4E9: X will not get up again. */
static int hook_down(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (r.x < 2 || r.x > 3 || !S.captain[r.x - 2]) return 0;
    const uint8_t *m = R();
    const unsigned p = S.last_hit[r.x - 2] & 1u;
    const unsigned at = AT_MONEY + p * 3u, prize = 10 + S.captain[r.x - 2] % 3u * 5u;   /* 10, 15 or 20 dollars */
    unsigned money = rcr_dollars(m, (int)p) + prize;
    if (money > 999) { money = 999; poke(at, 0x99); }
    poke(at + 1, (money / 10 % 10) << 4 | money % 10);
    poke(at + 2, money / 100);
    for (unsigned i = 0; i < 2; ++i)                       /* and both players catch their breath */
        if (players(m, (int)i) && m[AT_STAMINA + i] && m[AT_STAMINA + i] < m[AT_MAX_POWER + i]) poke(AT_STAMINA + i, m[AT_MAX_POWER + i]);
    S.reward_to = (uint8_t)p;
    S.reward = (uint8_t)prize;
    S.reward_age = 0;
    S.captain[r.x - 2] = 0;
    return 0;
}
bool rcr_rules_reward(int *player, int *dollars, uint32_t *age)
{
    *player = S.reward_to; *dollars = S.reward; *age = S.reward_age;
    return S.reward_age < 0xFFFF && S.reward;
}

/* ---- wiring ---- */

void rcr_rules_apply(void)
{
    const bool wide = s_view > 256, captains = s_one_in > 0 || S.forced;
    nes_mod_set_function_hook_enabled("rcr.reach", wide);
    nes_mod_set_function_hook_enabled("rcr.boss-seen", wide);
    nes_mod_set_function_hook_enabled("rcr.spawn-seen", wide);
    nes_mod_set_function_hook_enabled("rcr.fled", wide);
    nes_mod_set_function_hook_enabled("rcr.traffic", wide);
    nes_mod_set_function_hook_enabled("rcr.speech", wide);
    nes_mod_set_function_hook_enabled("rcr.boss-acts", wide);
    nes_mod_set_function_hook_enabled("rcr.blow", captains || (s_cheats & CHEAT_ONE_HIT));
    nes_mod_set_function_hook_enabled("rcr.friends", (s_cheats & CHEAT_NO_FRIENDLY_FIRE) != 0);
    nes_mod_set_function_hook_enabled("rcr.speed", (s_cheats & CHEAT_SPEED) != 0);
    nes_mod_set_function_hook_enabled("rcr.purse", (s_cheats & CHEAT_KEEP_MONEY) != 0);
    nes_mod_set_function_hook_enabled("rcr.coin", (s_cheats & CHEAT_COINS_STAY) != 0);
    nes_mod_set_function_hook_enabled("rcr.arrival", captains);
    nes_mod_set_function_hook_enabled("rcr.captain-down", captains);
    if (!captains) memset(S.captain, 0, sizeof S.captain);
    /* numbers the game's code carries in itself: {place in the cartridge, original, instead} */
    static const struct { unsigned cheat; uint32_t at; uint8_t was, now; } NUMBER[] = {
        { CHEAT_MOON_JUMP, 0x1AA1B, 0x80, 0x40 },          /* gravity */
        { CHEAT_KEEP_WEAPON, 0x1A6E5, 0x40, 0x00 },        /* "is it holding something?" when hit */
        { CHEAT_EASY_PICKUP, 0x1D227, 0x06, 0x0E }, { CHEAT_EASY_PICKUP, 0x1D235, 0x10, 0x1A },   /* weapons */
        { CHEAT_EASY_PICKUP, 0x1D418, 0x08, 0x14 }, { CHEAT_EASY_PICKUP, 0x1D426, 0x08, 0x11 },   /* coins */
    };
    for (unsigned i = 0; i < sizeof NUMBER / sizeof NUMBER[0]; ++i) {
        cyc_mod_remove_prg_read_override(NUMBER[i].at);
        if ((s_cheats & NUMBER[i].cheat) && !cyc_mod_set_prg_read_override(NUMBER[i].at, NUMBER[i].was, NUMBER[i].now))
            fprintf(stderr, "[RCR] cheat: the cartridge has another byte at %05X\n", (unsigned)NUMBER[i].at);
    }
}

static int save_rules(uint8_t *buf, int cap) { if (cap < (int)sizeof S) return -1; memcpy(buf, &S, sizeof S); return (int)sizeof S; }
static int load_rules(const uint8_t *buf, int len) { if (len != (int)sizeof S) return 0; memcpy(&S, buf, sizeof S); return 1; }
static int check_rules(const uint8_t *buf, int len) { return !buf || len == 0 || len == (int)sizeof S; }

NES_MOD_CONSTRUCTOR(register_rcr_rules)
{
    if (!nes_mod_register_function_entry_plugin("rcr.reach", 0x82E1, hook_reach) ||
        !nes_mod_register_function_entry_plugin("rcr.boss-seen", 0xB4B7, hook_seen) ||
        !nes_mod_register_function_entry_plugin("rcr.spawn-seen", 0xBC21, hook_seen) ||
        !nes_mod_register_function_entry_plugin("rcr.fled", 0x9688, hook_gone) ||
        !nes_mod_register_function_entry_plugin("rcr.traffic", 0x93A5, hook_gone) ||
        !nes_mod_register_function_entry_plugin("rcr.speech", 0xB533, hook_gone) ||
        !nes_mod_register_function_entry_plugin("rcr.boss-acts", 0x9BFB, hook_gone) ||
        !nes_mod_register_function_entry_plugin("rcr.blow", 0x8CEF, hook_blow) ||
        !nes_mod_register_function_entry_plugin("rcr.friends", 0x805D, hook_friends) ||
        !nes_mod_register_function_entry_plugin("rcr.speed", 0xA31B, hook_speed) ||
        !nes_mod_register_function_entry_plugin("rcr.purse", 0xEC58, hook_purse) ||
        !nes_mod_register_function_entry_plugin("rcr.coin", 0xAFA7, hook_coin) ||
        !nes_mod_register_function_entry_plugin("rcr.arrival", 0xB47A, hook_arrival) ||
        !nes_mod_register_function_entry_plugin("rcr.captain-down", 0xA4E9, hook_down) ||
        !nes_mod_register_savestate_hook("rcr.rules", save_rules, load_rules) ||
        !nes_mod_register_savestate_validator("rcr.rules", check_rules))
        fprintf(stderr, "[RCR] could not register the rules\n");
}
