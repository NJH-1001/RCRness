/* rcr_track.h - watches the fight and the game's progress: what the bars,
 * numbers and achievements need to know. Never changes the machine. Its
 * notes travel with the machine's saved states, so loading a state, or a
 * rollback, puts them back as well. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { ACHIEVEMENTS = 48, POPS = 12 };
typedef struct { uint32_t born; int16_t x, y; uint8_t damage, target, by; } RcrPop;
typedef struct { uint16_t hits, damage; uint32_t last; } RcrCombo;

/* counters that belong to achievements */
enum { COUNT_DEFEATED, COUNT_TRASH_CAN, COUNT_BY_ENEMY, COUNT_CHAIN_PLAGUE, COUNT_BEST_STRING, COUNT_BEST_STONE, COUNT_BEST_DRAGON, COUNTS };

typedef struct {
    uint32_t clock;                       /* frames, standing still while paused */
    uint8_t  hp_full[4];                  /* stamina each person came with */
    uint8_t  hp_shown[4];                 /* trails the real one */
    uint32_t down_at[4];
    RcrPop   pop[POPS];
    uint32_t pops;
    RcrCombo combo[2];
    /* achievements */
    uint64_t got;                         /* in this run of the game */
    uint64_t primed;                      /* conditions seen false first */
    uint32_t count[COUNTS];
    uint8_t  string_target, string_hits;  /* one enemy, hit after hit */
    uint8_t  stone, dragon;               /* enemies in a row */
    uint8_t  last_by[4], last_how[4], last_with[4];
    uint32_t beaten;                      /* people beaten in this run, by number */
    uint8_t  again;                       /* Benny 1, Clyde 2, the second time */
    uint8_t  no_books;                    /* school bosses beaten without a technique */
    uint8_t  untouched;                   /* no shop, blow or bruise since the first street */
    uint8_t  shop;                        /* 1 + the shop we are in */
    uint8_t  shop_money[6];
    uint8_t  cyndi_seen;
    uint8_t  pad[2];
} RcrTrack;

const RcrTrack *rcr_track(void);
void rcr_track_power_on(const uint32_t saved_counts[COUNTS]);
void rcr_track_frame_end(void);
void rcr_track_enable(bool on, bool achievements);
void rcr_track_loaded(void);
void rcr_track_forget(void);              /* the player wiped the achievements */
uint32_t rcr_track_load_serial(void);     /* counts state loads */
