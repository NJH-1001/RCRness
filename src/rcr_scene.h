/* rcr_scene.h - River City Ransom's picture, rebuilt from finished game states. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
void rcr_scene_power_on(void);
void rcr_scene_frame_end(void);
void rcr_scene_state_loaded(void);
void rcr_scene_set(bool clean_sprites, bool motion60, bool wide, bool hud, bool hd);
void rcr_scene_check(bool on);                       /* QA: compare the street maps with the console's picture */
typedef struct {
    uint64_t frames, scene_frames, fallback_frames, native_frames;
    uint64_t between, bg_rebuilt, bg_mismatch, torn_uploads, early_banks, held_blinks, overflow_lines;
    uint64_t scenes, scene_gap[8];
    uint64_t wide_frames, wide_mapped, map_pixels, map_diffs, pieces, piece_diffs;
} RcrSceneStats;
uint32_t rcr_scene_steps(void);
int      rcr_scene_width(void);      /* columns of the last wide street picture, 0 before the first */
void rcr_scene_log(FILE *f);
void rcr_scene_trace(FILE *f);                       /* QA: where everybody is on every picture */
const RcrSceneStats *rcr_scene_stats(void);
