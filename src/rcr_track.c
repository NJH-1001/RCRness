/* rcr_track.c - see rcr_track.h. */
#include "rcr_track.h"

#include "cyc_core.h"
#include "cyc_mod.h"
#include "mod_function_hooks.h"
#include "mod_runtime.h"
#include "mod_savestate.h"
#include "rcr_ach.h"
#include "rcr_game.h"
#include "rcr_rules.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static RcrTrack T;
static bool s_on, s_ach;
static uint32_t s_loads;

const RcrTrack *rcr_track(void) { return &T; }
uint32_t rcr_track_load_serial(void) { return s_loads; }
void rcr_track_loaded(void) { s_loads++; }

static const uint8_t *R(void) { return cyc_cpu_ram(); }

void rcr_track_power_on(const uint32_t saved[COUNTS])
{
    memset(&T, 0, sizeof T);
    if (saved) memcpy(T.count, saved, sizeof T.count);
    T.string_target = 0xFF;
}

void rcr_track_forget(void)
{
    memset(T.count, 0, sizeof T.count);
    T.got = 0; T.primed = 0; T.stone = T.dragon = T.string_hits = 0;
}

static bool counting(void) { return s_ach && !rcr_ach_blocked(); }
static void earn(int id)
{
    if (!counting() || (T.got >> (id - 1) & 1)) return;
    T.got |= 1ull << (id - 1);
    if (getenv("RCR_VERBOSE")) printf("[RCR] earned %d %s at %u, place %02X\n", id, rcr_ach_info(id)->title, (unsigned)T.clock, R()[0x42]);
}

/* ---- blows ---- */

static bool kick_like(uint8_t how) { return how == DO_KICK || how == DO_KICK_LOW || how == DO_DRAGON_FEET || (how >= DO_JUMP_ATTACK && how <= DO_JUMP_ATTACK + 2); }
static bool punch_like(uint8_t how) { return how == DO_PUNCH || how == DO_PUNCH_LOW || how == DO_STONE_HANDS; }

/* $8CFE: $04 has just lost $07 stamina to $05. */
static int hook_hurt(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    const uint8_t *m = R();
    const unsigned target = m[4], src = m[5], damage = m[7];
    if (target > 3 || src > 7) return 0;
    /* whose doing is it, and with what: 0 bare hands, 1 + a thing, 1 + HOLD_PERSON */
    unsigned by = src, with = 0;
    uint8_t how = m[0x4F + src] & 0x7F;
    if (src >= 4) {
        by = m[0x3B7 + src];
        const uint8_t type = m[0xCB + src];
        with = type >= 8 && type <= 0x0F ? type - 7u : 1;
        how = DO_THROWN;
    } else if (how == DO_THROWN) {                        /* a body flying through the air */
        by = m[0x3B7 + src];
        with = 1 + HOLD_PERSON;
    } else if ((m[0x56 + src] & 0x40) && !punch_like(how) && !kick_like(how)) {
        with = 1u + m[0x3B0 + src];
    }
    if (by > 3) by = 0xFF;
    const bool player = by < 2;

    if (damage) {
        RcrPop *p = &T.pop[T.pops++ % POPS];
        const int x = rcr_world_x(m, (int)target);
        const int up = (int16_t)((m[0x9E + target] | m[0xA7 + target] << 8) + (m[0xB9 + target] | m[0xC2 + target] << 8));
        *p = (RcrPop){ T.clock, (int16_t)x, (int16_t)up, (uint8_t)damage, (uint8_t)target, (uint8_t)by };
    }
    T.last_by[target] = (uint8_t)by; T.last_how[target] = how; T.last_with[target] = (uint8_t)with;
    if (target < 2) {
        T.untouched = 0;
        T.combo[target].hits = 0;
        T.string_target = 0xFF; T.string_hits = 0;
        return 0;
    }
    if (!player) return 0;
    T.untouched = 0;
    RcrCombo *c = &T.combo[by];
    if (T.clock - c->last > 100 || !c->hits) { c->hits = 0; c->damage = 0; }
    c->hits++;
    c->damage = (uint16_t)(c->damage + damage);
    c->last = T.clock;
    if (T.string_target != target) { T.string_target = (uint8_t)target; T.string_hits = 0; }
    if (T.string_hits < 255) T.string_hits++;
    if (T.string_hits > T.count[COUNT_BEST_STRING]) T.count[COUNT_BEST_STRING] = T.string_hits;
    if (T.string_hits >= 20) earn(ACH_BANGED_UP);
    if (how == DO_THROWN && with == 1 + HOLD_PERSON && (m[AT_TECHNIQUES + by] & TECH_JAVELIN)) earn(ACH_JUJUTSU);
    /* a wrong kind of blow ends the run of enemies */
    if (with || kick_like(how)) T.stone = 0;
    if (with || punch_like(how)) T.dragon = 0;
    return 0;
}

/* $A8D0: X lands after being thrown and loses $1A more. */
static int hook_landed(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    const uint8_t *m = R();
    if (r.x > 3) return 0;
    const int up = (int16_t)((m[0x9E + r.x] | m[0xA7 + r.x] << 8) + (m[0xB9 + r.x] | m[0xC2 + r.x] << 8));
    const uint8_t by = m[0x3B7 + r.x] < 4 ? m[0x3B7 + r.x] : 0xFF;
    T.pop[T.pops++ % POPS] = (RcrPop){ T.clock, (int16_t)rcr_world_x(m, r.x), (int16_t)up, m[0x1A], r.x, by };
    T.last_by[r.x] = by; T.last_how[r.x] = DO_THROW_BIG; T.last_with[r.x] = 0;
    if (r.x < 2) { T.untouched = 0; T.combo[r.x].hits = 0; }
    else if (by < 2) {
        RcrCombo *c = &T.combo[by];
        if (T.clock - c->last > 100 || !c->hits) { c->hits = 0; c->damage = 0; }
        c->hits++; c->damage = (uint16_t)(c->damage + m[0x1A]); c->last = T.clock;
        T.untouched = 0; T.stone = T.dragon = 0;
    }
    return 0;
}

/* $B497: enemy X walks in. */
static int hook_arrival(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    if (r.x < 2 || r.x > 3) return 0;
    T.hp_full[r.x] = 0;                                    /* taken when the frame ends: rules may still change it */
    T.hp_shown[r.x] = 0;
    T.last_by[r.x] = 0xFF;
    T.down_at[r.x] = 0;
    if (T.string_target == r.x) { T.string_target = 0xFF; T.string_hits = 0; }
    return 0;
}

static bool any_technique(const uint8_t *m)
{
    for (int p = 0; p < 2; ++p) if ((m[0x48 + p] & 0x80) && (m[AT_TECHNIQUES + p] & TECH_ALL)) return true;
    return false;
}

/* Left My Books at Home: Otis, Tex, Randy, Andy, Simon. */
static void school_boss(const uint8_t *m, int who)
{
    const int n = who == BOSS_OTIS ? 0 : who == BOSS_TEX ? 1 : who == BOSS_RANDY ? 2 : who == BOSS_ANDY ? 3 : who == BOSS_SIMON ? 4 : -1;
    if (n < 0) return;
    if (any_technique(m)) T.no_books &= (uint8_t)~(1 << n);
    else T.no_books |= (uint8_t)(1 << n);
    if (T.no_books == 31) earn(ACH_NO_BOOKS);
}

/* $A4EB: X has no stamina left and stays down. The one place in the game that
 * decides it, for everybody, on every level, whether or not he drops money. */
static int hook_down(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    const uint8_t *m = R();
    if (r.x < 2) {
        earn(ACH_GET_BACK_UP);
        T.untouched = 0;
        return 0;
    }
    if (r.x > 3) return 0;
    T.down_at[r.x] = T.clock;
    const int who = m[0x4F5 + r.x], area = m[0x42];
    const uint8_t by = T.last_by[r.x], how = T.last_how[r.x], with = T.last_with[r.x];
    if (who >= PERSON_ROXY || !counting()) return 0;
    if (by < 2) {
        T.count[COUNT_DEFEATED]++;
        if (with == 1 + HOLD_TRASH_CAN) T.count[COUNT_TRASH_CAN]++;
        if (with == 1 + HOLD_PERSON) T.count[COUNT_BY_ENEMY]++;
        if (with == 1 + HOLD_CHAIN && who == GANG_PLAGUE) T.count[COUNT_CHAIN_PLAGUE]++;
        if (!with && punch_like(how) && (m[AT_TECHNIQUES + by] & TECH_STONE_HANDS)) { if (T.stone < 255) T.stone++; } else T.stone = 0;
        if (!with && kick_like(how) && (m[AT_TECHNIQUES + by] & TECH_DRAGON_FEET)) { if (T.dragon < 255) T.dragon++; } else T.dragon = 0;
        if (T.stone > T.count[COUNT_BEST_STONE]) T.count[COUNT_BEST_STONE] = T.stone;
        if (T.dragon > T.count[COUNT_BEST_DRAGON]) T.count[COUNT_BEST_DRAGON] = T.dragon;
        if (T.count[COUNT_DEFEATED] > 100) earn(ACH_GRUDGE_MATCH);
        if (T.count[COUNT_TRASH_CAN] >= 10) earn(ACH_GARBAGE_DAY);
        if (T.count[COUNT_BY_ENEMY] >= 5) earn(ACH_MERCY_RULE);
        if (T.count[COUNT_CHAIN_PLAGUE] >= 25) earn(ACH_CITYVANIA);
        if (T.stone >= 25) earn(ACH_FISTFUL);
        if (T.dragon >= 25) earn(ACH_DRAGON_YOUR_FEET);
    } else {
        T.stone = T.dragon = 0;
    }
    if (who < GANGS) return 0;

    /* A boss: told by his own number, not by flags that a password, an earlier
     * fight or a captain's borrowed face could have set. */
    const bool second = (who == BOSS_BENNY || who == BOSS_CLYDE) && area != AREA_BRIDGE;
    if (second) T.again |= who == BOSS_BENNY ? 1 : 2;
    else T.beaten |= 1u << who;
#define BEATEN(b) ((T.beaten >> (b)) & 1u)
    switch (who) {
    case BOSS_MOOSE: earn(ACH_MOOSE); break;
    case BOSS_ROCKO: earn(ACH_ROCKO); break;
    case BOSS_BLADE: earn(ACH_BLADE); break;
    case BOSS_TURK: earn(ACH_TURK); break;
    case BOSS_MOJO: earn(ACH_MOJO); break;
    case BOSS_THOR: earn(ACH_THOR); break;
    case BOSS_OTIS: earn(ACH_OTIS); break;
    case BOSS_TEX: earn(ACH_TEX); break;
    default: break;
    }
    if (BEATEN(BOSS_BENNY) && BEATEN(BOSS_CLYDE)) earn(ACH_DUO);
    if (T.again == 3) earn(ACH_DUO_AGAIN);
    if (BEATEN(BOSS_RANDY) && BEATEN(BOSS_ANDY)) earn(ACH_TWINS);
    if (who != BOSS_SIMON) school_boss(m, who);
    return 0;
}

/* $9DBB: Simon has said his last words, and the game turns to the ending. He
 * never comes to the end the others come to: his fight is over here. */
static int hook_won(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated() || !counting()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    const uint8_t *m = R();
    if (r.x < 2 || r.x > 3 || m[0x4F5 + r.x] != BOSS_SIMON || m[AT_STAMINA + r.x]) return 0;
    T.beaten |= 1u << BOSS_SIMON;
    earn(ACH_HONOR);
    if (m[AT_LEVEL] >= 2) earn(ACH_ADVANCED_HONOR);
    school_boss(m, BOSS_SIMON);
    return 0;
}
/* $BF64: player Y has read a book; A is what he can do now. */
static int hook_learned(uint16_t pc)
{
    (void)pc;
    if (cyc_mod_isolated()) return 0;
    CycModRegs r;
    cyc_mod_regs(&r);
    static const uint8_t ID[6] = { ACH_STONE_HANDS, ACH_DRAGON_FEET, ACH_GRAND_SLAM, ACH_ACRO_CIRCUS, ACH_JAVELIN, ACH_FATAL_STEPS };
    if (r.y < 2)
        for (int i = 0; i < 6; ++i) if ((r.a >> i & 1) && !(R()[AT_TECHNIQUES + r.y] >> i & 1)) earn(ID[i]);
    return 0;
}

/* $B02F: a password is being turned into a player. What it brings was not
 * earned now: every condition has to be seen unmet first again. */
static int hook_password(uint16_t pc) { (void)pc; if (!cyc_mod_isolated()) T.primed = 0; return 0; }

static void condition(int id, bool met)
{
    const uint64_t bit = 1ull << (id - 1);
    if (!met) T.primed |= bit;
    else if (T.primed & bit) earn(id);
}

static bool in_shop(const uint8_t *m) { return m[0x100] != 0xC0 && (m[0x36] & 0x40); }

static void watch_street(const uint8_t *m)
{
    const int area = m[0x42];
    if (area == AREA_FIRST) T.untouched = 1;               /* a fight there clears it at once */
    if (area >= AREA_SCHOOL_FIRST && area <= AREA_SCHOOL_LAST) {
        if (T.untouched) earn(ACH_LATE);
        if (T.beaten >> BOSS_IVAN & 1) earn(ACH_GATE_KEEPER);
    }
    for (int x = 2; x < 4; ++x)
        if ((m[0x48 + x] & 0x80) && m[0x4F5 + x] == PERSON_CYNDI && (m[0x4F1 + x] & 0x80)) {
            const int at = rcr_world_x(m, x) - rcr_camera(m);
            if (at >= 0 && at < 256) earn(ACH_CYNDI);
        }
}

static void watch_progress(const uint8_t *m)
{
    if (rcr_ach_blocked()) { T.primed = 0; T.untouched = 0; T.shop = 0; return; }
    /* shops */
    const uint8_t shop = in_shop(m) ? (uint8_t)(1 + m[0x686]) : 0;
    if (shop) {
        T.untouched = 0;
        if (shop == 1 + SHOP_MERLIN) earn(ACH_MERLIN);
        for (int p = 0; p < 2; ++p) {
            const uint8_t *now = m + AT_MONEY + p * 3, *was = T.shop_money + p * 3;
            const int spent = memcmp((uint8_t[3]){ was[2], was[1], was[0] }, (uint8_t[3]){ now[2], now[1], now[0] }, 3);
            if (shop == T.shop && shop == 1 + SHOP_HEALTH_CLUB && spent > 0 && (m[0x48 + p] & 0x80)) earn(ACH_SHOWER);
        }
        memcpy(T.shop_money, m + AT_MONEY, 6);
    }
    T.shop = shop;
    if (rcr_in_street(m)) watch_street(m);
    if (!m[0x40] || m[0x42] >= AREAS || !((m[0x48] | m[0x49]) & 0x80)) return;   /* belongings, shops: the game goes on there too */

    unsigned most = 0;
    bool full[9] = { false }, jolts = false, boots = false;
    static const uint16_t STAT[8] = { AT_THROW, AT_PUNCH, AT_KICK, AT_WEAPON, AT_AGILITY, AT_DEFENSE, AT_STRENGTH, AT_WILL };
    static const uint8_t ID[8] = { ACH_MAX_THROW, ACH_MAX_PUNCH, ACH_MAX_KICK, ACH_MAX_WEAPON, ACH_MAX_AGILITY, ACH_MAX_DEFENSE, ACH_MAX_STRENGTH, ACH_MAX_WILL };
    for (int p = 0; p < 2; ++p) {
        if (!(m[0x48 + p] & 0x80)) continue;
        if (rcr_dollars(m, p) > most) most = rcr_dollars(m, p);
        for (int i = 0; i < 8; ++i) full[i] |= m[STAT[i] + p] >= STAT_MAX;
        full[8] |= m[AT_MAX_POWER + p] >= POWER_MAX;
        const uint8_t *item = m + AT_BELONGINGS + p * 8;
        bool five = true;
        for (int i = 3; i < 8; ++i) five &= (item[i] & 0x7F) == ITEM_KARMA_JOLT;
        jolts |= five;
        for (int i = 0; i < 8; ++i) boots |= item[i] == (0x80 | ITEM_TEXAS_BOOTS);
    }
    condition(ACH_25, most >= 25);
    condition(ACH_60, most >= 60);
    condition(ACH_90, most >= 90);
    for (int i = 0; i < 8; ++i) condition(ID[i], full[i]);
    condition(ACH_MAX_POWER, full[8]);
    condition(ACH_KARMA, jolts);
    condition(ACH_BOOTS, boots);
}

void rcr_track_frame_end(void)
{
    if (!s_on) return;
    const uint8_t *m = R();
    const bool street = rcr_in_street(m);
    if (!(street && rcr_paused(m))) T.clock++;
    for (int x = 0; x < 4; ++x) {
        if (!(m[0x48 + x] & 0x80)) { T.hp_shown[x] = 0; if (x >= 2) T.hp_full[x] = 0; continue; }
        const uint8_t hp = m[AT_STAMINA + x];
        if (hp > T.hp_full[x]) T.hp_full[x] = hp;
        if (T.hp_shown[x] < hp) T.hp_shown[x] = hp;
        else if (T.hp_shown[x] > hp && (T.clock & 1)) T.hp_shown[x]--;
    }
    if (s_ach) watch_progress(m);
}

void rcr_track_enable(bool on, bool ach)
{
    s_on = on || ach;
    s_ach = ach;
    nes_mod_set_function_hook_enabled("rcr.hurt", s_on);
    nes_mod_set_function_hook_enabled("rcr.landed", s_on);
    nes_mod_set_function_hook_enabled("rcr.arrived", s_on);
    nes_mod_set_function_hook_enabled("rcr.down", s_on);
    nes_mod_set_function_hook_enabled("rcr.won", ach);
    nes_mod_set_function_hook_enabled("rcr.learned", ach);
    nes_mod_set_function_hook_enabled("rcr.password", ach);
}

static int save_track(uint8_t *buf, int cap) { if (cap < (int)sizeof T) return -1; memcpy(buf, &T, sizeof T); return (int)sizeof T; }
static int load_track(const uint8_t *buf, int len) { if (len != (int)sizeof T) return 0; memcpy(&T, buf, sizeof T); return 1; }
static int check_track(const uint8_t *buf, int len) { return !buf || len == 0 || len == (int)sizeof T; }

NES_MOD_CONSTRUCTOR(register_rcr_track)
{
    if (!nes_mod_register_function_entry_plugin("rcr.hurt", 0x8CFE, hook_hurt) ||
        !nes_mod_register_function_entry_plugin("rcr.landed", 0xA8D0, hook_landed) ||
        !nes_mod_register_function_entry_plugin("rcr.arrived", 0xB497, hook_arrival) ||
        !nes_mod_register_function_entry_plugin("rcr.down", 0xA4EB, hook_down) ||
        !nes_mod_register_function_entry_plugin("rcr.won", 0x9DBB, hook_won) ||
        !nes_mod_register_function_entry_plugin("rcr.learned", 0xBF64, hook_learned) ||
        !nes_mod_register_function_entry_plugin("rcr.password", 0xB02F, hook_password) ||
        !nes_mod_register_presentation_savestate_hook("rcr.track", save_track, load_track) ||
        !nes_mod_register_savestate_validator("rcr.track", check_track))
        fprintf(stderr, "[RCR] could not register the fight tracker\n");
}
