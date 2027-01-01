/* rcr_crt.h - MiSTer display presets (scaler filters, gamma, shadow mask) on the player's GPU. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
enum { RCR_ASPECT_TV, RCR_ASPECT_PIXEL, RCR_ASPECT_SQUARE };
/* package/ini name a preset inside a mod package; NULL turns the effect off. */
bool rcr_crt_select(const char *package, const char *ini, int aspect, bool mask);
bool rcr_crt_active(void);
/* CycHostExtras draw_picture: paints the whole window; false asks for the ordinary output. */
bool rcr_crt_draw(void *window, void *renderer, const uint32_t *argb, int w, int h);
void rcr_crt_lost(bool context_gone);
/* The same mathematics in C, for tests: out is ow x oh ARGB. */
void rcr_crt_reference(const uint32_t *argb, int w, int h, uint32_t *out, int ow, int oh);
