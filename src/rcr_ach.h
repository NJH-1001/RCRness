/* rcr_ach.h - 48 achievements, kept on this computer. Nothing is sent or
 * fetched. Names, points and tasks follow the set the RetroAchievements
 * community made for the game; what earns them is written from scratch
 * (rcr_track.c), and so are the badges. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
enum {
    ACH_25 = 1, ACH_60, ACH_90, ACH_KARMA, ACH_GET_BACK_UP, ACH_JUJUTSU, ACH_MAX_THROW, ACH_MAX_PUNCH, ACH_MAX_KICK,
    ACH_MAX_WEAPON, ACH_MAX_AGILITY, ACH_MAX_DEFENSE, ACH_MAX_STRENGTH, ACH_MAX_WILL, ACH_MAX_POWER, ACH_MOOSE, ACH_DUO,
    ACH_ROCKO, ACH_BLADE, ACH_TURK, ACH_MOJO, ACH_BANGED_UP, ACH_THOR, ACH_DUO_AGAIN, ACH_GATE_KEEPER, ACH_OTIS, ACH_TWINS,
    ACH_HONOR, ACH_BOOTS, ACH_JAVELIN, ACH_DRAGON_FEET, ACH_GRAND_SLAM, ACH_STONE_HANDS, ACH_ACRO_CIRCUS, ACH_FATAL_STEPS,
    ACH_MERLIN, ACH_CYNDI, ACH_SHOWER, ACH_GARBAGE_DAY, ACH_GRUDGE_MATCH, ACH_MERCY_RULE, ACH_NO_BOOKS, ACH_ADVANCED_HONOR,
    ACH_CITYVANIA, ACH_FISTFUL, ACH_LATE, ACH_TEX, ACH_DRAGON_YOUR_FEET,
};
typedef struct { const char *title, *task; uint8_t points, icon, color; int8_t counter; uint16_t goal; } RcrAchievement;
const RcrAchievement *rcr_ach_info(int id);          /* 1..48 */
bool     rcr_ach_have(int id);
const char *rcr_ach_date(int id);                    /* "2026-12-31", or "" */
uint32_t rcr_ach_progress(int id);                   /* towards goal, when it counts */
int      rcr_ach_total(int *points);                 /* how many are unlocked */
void     rcr_ach_reset_all(void);

void     rcr_ach_load(void);                         /* the file beside the program */
void     rcr_ach_save(void);
const uint32_t *rcr_ach_saved_counts(void);
void     rcr_ach_enable(bool on, bool with_cheats, bool sound);
bool     rcr_ach_blocked(void);                      /* a cheat is on: nothing counts */
void     rcr_ach_frame(bool replaying, bool online); /* award what was earned, once it is certain */
/* The message to show, and how long it has been up (frames). */
int      rcr_ach_popup(uint32_t *age);
void     rcr_ach_audio(int16_t *samples, size_t count, unsigned rate);
void     rcr_ach_test(int id);                       /* QA: show a message */

/* A 16x16 badge: 0 clear, else a color 0xFFRRGGBB. */
void     rcr_ach_badge(int id, bool lit, uint32_t out[256]);

/* The gallery page (rcr_gallery.cpp). */
void rcr_gallery_open(void);
bool rcr_gallery_is_open(void);
void rcr_gallery_render(void);
#ifdef __cplusplus
}
#endif
