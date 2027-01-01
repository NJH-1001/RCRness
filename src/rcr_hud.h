/* rcr_hud.h - what is painted over the finished picture: bars and names over
 * the enemies, damage numbers, the hit counter, messages. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
typedef struct {
    uint32_t *out;                 /* width x 240 */
    int  width, x0;                /* x0: column of the old picture's left edge */
    bool street, paused;
    int  left;                     /* world x of column 0 */
    struct { bool drawn; int x, y; } actor[9];   /* feet, in the picture */
} RcrView;
void rcr_hud_set(bool bars, bool names, bool numbers, bool combo);
void rcr_hud_draw(const RcrView *v);
