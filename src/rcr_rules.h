/* rcr_rules.h - everything that changes how the game plays: cheats, captains
 * in the street, and the reach of the wider view. All of it happens inside
 * the machine's own time line (hooks and frame starts, own state saved with
 * the machine), so rollback replays it exactly. */
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum {
    CHEAT_HEALTH = 1u << 0, CHEAT_WILL = 1u << 1, CHEAT_ONE_HIT = 1u << 2, CHEAT_MONEY = 1u << 3, CHEAT_STATS = 1u << 4,
    CHEAT_TECHNIQUES = 1u << 5, CHEAT_MOON_JUMP = 1u << 6, CHEAT_SPEED = 1u << 7, CHEAT_NO_FRIENDLY_FIRE = 1u << 8,
    CHEAT_KEEP_MONEY = 1u << 9, CHEAT_COINS_STAY = 1u << 10, CHEAT_KEEP_WEAPON = 1u << 11, CHEAT_EASY_PICKUP = 1u << 12,
};
void     rcr_rules_reset(void);              /* mods: back to the plain game */
void     rcr_rules_cheat(unsigned bit);
unsigned rcr_rules_cheats(void);
void     rcr_rules_captains(int one_in);     /* 0 off; else one gang member in `one_in` is a captain */
void     rcr_rules_view(int width);          /* 256, or how far a wide picture shows the street */
void     rcr_rules_apply(void);              /* after the mods chose */
void     rcr_rules_power_on(void);
void     rcr_rules_frame_begin(void);
/* The captain in enemy slot 2 or 3: 0 none, else 1 + the gang. */
int      rcr_rules_captain(int actor);
const char *rcr_captain_name(int captain);
bool     rcr_rules_reward(int *player, int *dollars, uint32_t *frames_ago);
void     rcr_rules_force_captain(void);      /* QA: the next gang member */
