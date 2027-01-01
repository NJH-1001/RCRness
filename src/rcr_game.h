/* rcr_game.h - what this project knows about River City Ransom (USA):
 * memory addresses, names and small helpers. Reading only. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Actors: 0, 1 the players; 2, 3 the enemies; 4-6 what lies in the street. */
enum { RCR_ALEX = 0, RCR_RYAN = 1, RCR_ENEMY = 2, RCR_OBJECT = 4 };

/* Who an enemy is ($04F5,X): a gang 0-8 (then $04F9,X picks one of its nine
 * members) or one of the people below. */
enum {
    GANG_COWBOYS, GANG_SQUIDS, GANG_GENERIC, GANG_PLAGUE, GANG_JOCKS, GANG_HOMEBOYS, GANG_MOB, GANG_INTERNATIONALS,
    GANG_FRAT, GANGS,
    BOSS_MOOSE = GANGS, BOSS_MOJO, BOSS_TURK, BOSS_ROCKO, BOSS_BENNY, BOSS_CLYDE, BOSS_BLADE, BOSS_THOR, BOSS_OTIS,
    BOSS_IVAN, BOSS_TEX, BOSS_RANDY, BOSS_ANDY, BOSS_SIMON, PERSON_ROXY, PERSON_CYNDI,
};

/* Places ($42). */
enum {
    AREA_FIRST = 0x00, AREA_BRIDGE = 0x08, AREA_BENNY_AGAIN = 0x1A, AREA_SCHOOL_GATE = 0x1C, AREA_SCHOOL_FIRST = 0x1D,
    AREA_SCHOOL_LAST = 0x22, AREAS = 35,
};
enum { SHOP_HEALTH_CLUB = 22, SHOP_MERLIN = 23 };

/* Statistics: arrays of four, one byte per person. */
enum {
    AT_PUNCH = 0x49F, AT_KICK = 0x4A3, AT_WEAPON = 0x4A7, AT_THROW = 0x4AB, AT_AGILITY = 0x4AF, AT_DEFENSE = 0x4B3,
    AT_STRENGTH = 0x4B7, AT_WILL = 0x4BB, AT_STAMINA = 0x4BF, AT_MAX_POWER = 0x4C3, AT_MONEY = 0x4C7 /* 3 a player */,
    AT_TECHNIQUES = 0x4DF, AT_BELONGINGS = 0x64D /* 8 a player */, AT_LEVEL = 0x64C /* 1 novice, 2 advanced */,
};
enum { STAT_MAX = 63, POWER_MAX = 127 };
enum { TECH_STONE_HANDS = 1, TECH_DRAGON_FEET = 2, TECH_GRAND_SLAM = 4, TECH_ACRO_CIRCUS = 8, TECH_JAVELIN = 16, TECH_FATAL_STEPS = 32, TECH_ALL = 63 };
enum { ITEM_KARMA_JOLT = 0x17, ITEM_TEXAS_BOOTS = 0x25 };

/* What somebody is doing ($4F,X, low seven bits). */
enum {
    DO_JUMP_ATTACK = 0x04, DO_THROWN = 0x16, DO_PUNCH = 0x1A, DO_PUNCH_LOW = 0x1B, DO_KICK = 0x1C, DO_KICK_LOW = 0x1D,
    DO_STOMP = 0x1F, DO_THROW = 0x20, DO_THROW_BIG = 0x21, DO_SWING = 0x22, DO_SWING_LOW = 0x23, DO_STONE_HANDS = 0x27,
    DO_DRAGON_FEET = 0x28, DO_GRAND_SLAM = 0x29, DO_GRAND_SLAM_LOW = 0x2A,
};
/* What is held ($3B0,X); lying in the street it is object type 8 + this. */
enum { HOLD_ROCK, HOLD_KNUCKLES, HOLD_STICK, HOLD_PIPE, HOLD_CHAIN, HOLD_CRATE, HOLD_TIRE, HOLD_TRASH_CAN, HOLD_PERSON };

const uint8_t *rcr_prg(void);            /* the cartridge's 128K of program, or NULL */
void     rcr_game_power_on(void);
static inline uint8_t rcr_lo(const uint8_t *ram, unsigned a) { return ram[a & 0x7FF]; }
bool     rcr_in_street(const uint8_t *ram);   /* walking about: not a menu, shop or title */
bool     rcr_paused(const uint8_t *ram);
int      rcr_world_x(const uint8_t *ram, int actor);
int      rcr_camera(const uint8_t *ram);
int      rcr_room_width(int area);        /* 256, 512, 768 or 1024 */
/* World x of the left edge of a picture `width` wide when the console's
 * camera is at `camera`: centred on it, stopped at the ends of the street. */
int      rcr_view_left(int area, int camera, int width);
unsigned rcr_dollars(const uint8_t *ram, int player);
/* The enemy in slot `actor` as the game names it, in capitals. "" for passers-by. */
void     rcr_enemy_name(const uint8_t *ram, int actor, char out[16]);
const char *rcr_gang_name(int who);      /* "THE JOCKS", or "BOSS" */
bool     rcr_enemy_present(const uint8_t *ram, int actor);   /* somebody to fight, in the street */
