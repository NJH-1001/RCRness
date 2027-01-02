/* rcr_extras.c - River City Ransom's additions to the cycle host. */
#include "cyc_host_extras.h"
#include "mod_runtime.h"
#ifdef NESRECOMP_NET
#include "cyc_net.h"
#define RCR_NET_ACTIVE() (nes_netplay_active() != 0)
#define RCR_NET_REPLAYING() (nes_netplay_active() && cyc_net_replaying())
#else
#define RCR_NET_ACTIVE() false
#define RCR_NET_REPLAYING() false
#endif
#if __has_include("recomp_runtime_ui.h")
#include "recomp_runtime_ui.h"
#define RCR_HAS_MENU 1
#endif
#include "cyc_input.h"
#include "cyc_video.h"
#include "cyc_core.h"
#include "cyc_mod.h"
#include "cyc_widescreen.h"
#include "mod_runtime.h"
#include "rcr_ach.h"
#include "rcr_crt.h"
#include "rcr_game.h"
#include "hd/rcr_hd.h"
#include "rcr_hud.h"
#include "rcr_rules.h"
#include "rcr_scene.h"
#include "rcr_track.h"
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>

static bool s_clean, s_motion, s_lock, s_report, s_wide, s_bars, s_names, s_numbers, s_combo, s_ach, s_fit, s_hd, s_weather;

static double s_pixel = 1;      /* how wide a dot is on the chosen television */

/* Every part gets its settings again whenever the choice of mods changes. */
static void settle(void)
{
    const bool fight = s_bars || s_numbers || s_combo;
    rcr_hud_set(s_bars, s_bars && s_names, s_numbers, s_combo);
    rcr_scene_set(s_clean, s_motion, s_wide, fight || s_ach, s_hd);
    rcr_track_enable(fight, s_ach);
    rcr_rules_apply();
}
static void reset_mods(void)
{
    s_clean = s_motion = s_lock = s_bars = s_names = s_numbers = s_combo = s_ach = s_hd = s_weather = false;
    rcr_hd_set(NULL, NULL);
    rcr_rules_reset();
    if (s_wide) rcr_rules_view(256);
    rcr_ach_enable(false, false, false);
    settle();
    rcr_crt_select(NULL, NULL, 0, false);
    s_pixel = 1;
}
static bool yes(const char *package, const char *feature, const char *option, bool otherwise)
{
    char v[16];
    if (!nes_mod_option_value(package, feature, option, v, sizeof v)) return otherwise;
    return !strcmp(v, "true") || !strcmp(v, "1");
}
static void on_clean(void) { s_clean = true; settle(); }
static void on_motion(void) { s_motion = true; settle(); }
static void on_bars(void) { s_bars = true; s_names = yes("rcr.fight", "hp-bars", "names", true); settle(); }
static void on_numbers(void) { s_numbers = true; settle(); }
static void on_combo(void) { s_combo = true; settle(); }
static void on_achievements(void)
{
    s_ach = true;
    rcr_ach_enable(true, yes("rcr.achievements", "achievements", "with-cheats", false), yes("rcr.achievements", "achievements", "sound", true));
    settle();
}
static void on_captains(void)
{
    char v[16];
    if (!nes_mod_option_value("rcr.captains", "captains", "often", v, sizeof v)) strcpy(v, "sometimes");
    rcr_rules_captains(!strcmp(v, "often") ? 4 : !strcmp(v, "rarely") ? 20 : 10);
    settle();
}
#define CHEAT(name, bit) static void on_##name(void) { rcr_rules_cheat(bit); settle(); }
CHEAT(health, CHEAT_HEALTH) CHEAT(will, CHEAT_WILL) CHEAT(one_hit, CHEAT_ONE_HIT) CHEAT(money, CHEAT_MONEY) CHEAT(stats, CHEAT_STATS)
CHEAT(techniques, CHEAT_TECHNIQUES) CHEAT(moon, CHEAT_MOON_JUMP) CHEAT(speed, CHEAT_SPEED) CHEAT(friends, CHEAT_NO_FRIENDLY_FIRE)
CHEAT(purse, CHEAT_KEEP_MONEY) CHEAT(coins, CHEAT_COINS_STAY) CHEAT(grip, CHEAT_KEEP_WEAPON) CHEAT(pickup, CHEAT_EASY_PICKUP)

/* How far the wider picture reaches changes where blows land and who may walk
 * in, so it follows the chosen aspect, never the size of somebody's window:
 * two players in a match have the same. */
static void widescreen(void *c, bool on, const char *aspect)
{
    (void)c;
    s_wide = on;
    s_fit = on && !strcmp(aspect, "fit");
    rcr_rules_view(!on ? 256 : !strcmp(aspect, "21-9") ? 560 : !strcmp(aspect, "32-9") ? 854 : 426);
    settle();
}

static void set_hd(void)
{
    char v[24];
    RcrHdSettings h = { HD_AUTO, "", 1, yes("rcr.hd2d", "hd2d", "bloom", true), yes("rcr.hd2d", "hd2d", "blur", true),
                        yes("rcr.hd2d", "hd2d", "air", true), yes("rcr.hd2d", "hd2d", "live", false), yes("rcr.hd2d", "hd2d", "fill", false) };
    if (nes_mod_option_value("rcr.hd2d", "hd2d", "quality", v, sizeof v))
        h.quality = !strcmp(v, "low") ? HD_LOW : !strcmp(v, "medium") ? HD_MEDIUM : !strcmp(v, "high") ? HD_HIGH : !strcmp(v, "ultra") ? HD_ULTRA : HD_AUTO;
    if (!s_weather) strcpy(h.light, "plain");              /* daylight and the game's own sky */
    else if (!nes_mod_option_value("rcr.hd2d", "weather", "light", v, sizeof v)) strcpy(h.light, "golden");
    else if (strcmp(v, "place")) snprintf(h.light, sizeof h.light, "%s", v);
    if (nes_mod_option_value("rcr.hd2d", "hd2d", "depth", v, sizeof v)) h.depth = !strcmp(v, "none") ? 0 : !strcmp(v, "strong") ? 1.8f : 1;
    rcr_hd_set("rcr.hd2d", &h);
    settle();
}
static void on_hd(void) { s_hd = true; set_hd(); }
static void on_weather(void) { s_weather = true; if (s_hd) set_hd(); }     /* whichever of the two comes first */
static void on_lock(void) { s_lock = true; }
static void on_crt(void)
{
    char tv[24], shape[24], mask[16];
    if (!nes_mod_option_value("rcr.crt", "crt", "display", tv, sizeof tv)) strcpy(tv, "trinitron");
    if (!nes_mod_option_value("rcr.crt", "crt", "shape", shape, sizeof shape)) strcpy(shape, "tv");
    if (!nes_mod_option_value("rcr.crt", "crt", "mask", mask, sizeof mask)) strcpy(mask, "true");
    rcr_crt_select("rcr.crt", !strcmp(tv, "jvc") ? "JVC.ini" : "Sony Trinitron.ini",
                   !strcmp(shape, "pixel") ? RCR_ASPECT_PIXEL : !strcmp(shape, "square") ? RCR_ASPECT_SQUARE : RCR_ASPECT_TV,
                   strcmp(mask, "false") && strcmp(mask, "0"));
    s_pixel = !strcmp(shape, "pixel") ? 8.0 / 7 : !strcmp(shape, "square") ? 1 : 1.25;
}

/* "Fit to screen" counts square dots. A television's are wider, so fewer of
 * them fill the same screen. */
static void fit_television(void)
{
    static int last;
    int w = 0, h = 0, width = 0;
    if (s_wide && s_fit && s_pixel > 1 && !RCR_NET_ACTIVE()) {
        cyc_video_drawable_size(&w, &h);
        if (w > 0 && h > 0) width = (int)(240.0 * w / h / s_pixel / 2 + 0.5) * 2;
        if (width && width < 256) width = 256;
        if (width > 854) width = 854;
    }
    if (width != last) { last = width; cyc_video_override_width(width); }
}

NES_MOD_CONSTRUCTOR(register_rcr_mods)
{
    static const CycWidescreen WIDESCREEN = { widescreen, NULL };
    if (!nes_mod_register_reset_callback(reset_mods) ||
        !nes_mod_register_activation_plugin("rcr.clean-sprites", on_clean) ||
        !nes_mod_register_activation_plugin("rcr.motion60", on_motion) ||
        !nes_mod_register_activation_plugin("rcr.display-lock", on_lock) ||
        !nes_mod_register_activation_plugin("rcr.crt", on_crt) ||
        !nes_mod_register_activation_plugin("rcr.hd2d", on_hd) ||
        !nes_mod_register_activation_plugin("rcr.hd2d.weather", on_weather) ||
        !nes_mod_register_activation_plugin("rcr.hp-bars", on_bars) ||
        !nes_mod_register_activation_plugin("rcr.damage-numbers", on_numbers) ||
        !nes_mod_register_activation_plugin("rcr.combo", on_combo) ||
        !nes_mod_register_activation_plugin("rcr.achievements", on_achievements) ||
        !nes_mod_register_activation_plugin("rcr.captains", on_captains) ||
        !nes_mod_register_activation_plugin("rcr.cheat-health", on_health) ||
        !nes_mod_register_activation_plugin("rcr.cheat-will", on_will) ||
        !nes_mod_register_activation_plugin("rcr.cheat-one-hit", on_one_hit) ||
        !nes_mod_register_activation_plugin("rcr.cheat-money", on_money) ||
        !nes_mod_register_activation_plugin("rcr.cheat-stats", on_stats) ||
        !nes_mod_register_activation_plugin("rcr.cheat-techniques", on_techniques) ||
        !nes_mod_register_activation_plugin("rcr.cheat-moon", on_moon) ||
        !nes_mod_register_activation_plugin("rcr.cheat-speed", on_speed) ||
        !nes_mod_register_activation_plugin("rcr.cheat-friends", on_friends) ||
        !nes_mod_register_activation_plugin("rcr.cheat-purse", on_purse) ||
        !nes_mod_register_activation_plugin("rcr.cheat-coins", on_coins) ||
        !nes_mod_register_activation_plugin("rcr.cheat-grip", on_grip) ||
        !nes_mod_register_activation_plugin("rcr.cheat-pickup", on_pickup) ||
        !cyc_widescreen_register(&WIDESCREEN))
        fprintf(stderr, "[RCR] could not register the mods\n");
}

static void power_on(void *c)
{
    (void)c;
    rcr_game_power_on();
    rcr_scene_power_on();
    rcr_rules_power_on();
    rcr_track_power_on(rcr_ach_saved_counts());
}
static void state_loaded(void *c) { (void)c; rcr_scene_state_loaded(); rcr_track_loaded(); }
/* QA only: pokes at given frames ("frame addr value" lines, hex addr and value; addr "or" sets bits), and a tour of
 * every way into every place. */
static struct { uint32_t frame; uint16_t at; uint8_t v, how; } s_poke[4096];
static int s_pokes, s_tour;
static uint32_t s_frame;
static int s_bot;
static void frame_begin(void *c)
{
    (void)c;
    /* "Fit" alone: the rules reach as far as this window really shows. In a match, 16:9 for both. */
    if (s_wide && s_fit) rcr_rules_view(!RCR_NET_ACTIVE() && rcr_scene_width() > 256 ? rcr_scene_width() : 426);
    rcr_rules_frame_begin();
    const uint8_t *m = cyc_cpu_ram();
    for (int i = 0; i < s_pokes; ++i)
        if (s_poke[i].frame == s_frame) cyc_mod_poke(s_poke[i].at, s_poke[i].how ? m[s_poke[i].at] | s_poke[i].v : s_poke[i].v);
    if (s_tour && s_frame >= 900 && (s_frame - 900) % (uint32_t)s_tour == 0 && (s_frame - 900) / (uint32_t)s_tour < 73) {
        cyc_mod_poke(0x46, (uint8_t)((s_frame - 900) / (uint32_t)s_tour));
        cyc_mod_poke(0x36, m[0x36] | 0x80);
        cyc_mod_poke(0x37, m[0x37] | 0x80);
    }
    if (s_bot && s_frame % 600 == 0 && getenv("RCR_VERBOSE") && rcr_in_street(m))
        printf("[RCR] at %u place %02X: spawned %u, who %02X/%02X slots %02X/%02X let in %02X/%02X doing %02X/%02X kind %02X/%02X hp %u/%u x %d/%d camera %d players %d/%d flags %02X %02X\n",
               (unsigned)s_frame, m[0x42], m[0x4E1], m[0x4F7], m[0x4F8], m[0x4A], m[0x4B], m[0x4F3], m[0x4F4], m[0x51], m[0x52], m[0xCD], m[0xCE],
               m[0x4C1], m[0x4C2], rcr_world_x(m, 2), rcr_world_x(m, 3), rcr_camera(m), rcr_world_x(m, 0), rcr_world_x(m, 1), m[0x44], m[0x45]);
    s_frame++;
}
static void frame_end(void *c)
{
    (void)c;
    fit_television();
    rcr_scene_frame_end();
    rcr_track_frame_end();
    rcr_ach_frame(RCR_NET_REPLAYING(), RCR_NET_ACTIVE());
}
static unsigned s_rate = 48000;
static void audio_mix(void *c, int16_t *samples, size_t count)
{
    (void)c;
    if (s_ach && !RCR_NET_REPLAYING()) rcr_ach_audio(samples, count, s_rate);
}

/* the in-game menu */
static int run_action(void *c, const struct RecompRuntimeUiItem *it) { (void)c; (void)it; rcr_gallery_open(); return 1; }

/* QA only: buttons as a function of the game's own step count, so two runs that
 * pace their steps differently still feed every step the same input, and a
 * per-step log of the actors to compare them. */
static unsigned s_step_seed;
static FILE *s_step_log;
/* QA: 1: both players walk up to the nearest enemy and punch and kick; 2: when nobody is there, walk right */
static void bot(uint8_t b[2])
{
    const uint8_t *m = cyc_cpu_ram();
    if (!rcr_in_street(m) || rcr_paused(m)) return;
    const uint32_t step = rcr_scene_steps() ? rcr_scene_steps() : s_frame / 2;
    if (s_bot == 4) {                                        /* run up and down the street */
        const int w = rcr_room_width(m[0x42]);
        static int way = 1;
        static uint32_t turned;
        const int x = rcr_world_x(m, 0);
        if (x > w - 60 && way == 1) { way = 2; turned = step; }
        if (x < 60 && way == 2) { way = 1; turned = step; }
        const uint32_t t = step - turned;
        b[0] = t < 4 || t >= 8 ? (uint8_t)way : 0;
        b[1] = 0;
        return;
    }
    for (int p = 0; p < 2; ++p) {
        b[p] = 0;
        int best = -1, far = 1 << 20;
        for (int e = 2; e < 4; ++e) {
            if (!rcr_enemy_present(m, e) || (m[0x4F + e] & 0x7F) == 0x19 || m[0xCB + e] >= 8) continue;
            const int d = abs(rcr_world_x(m, e) - rcr_world_x(m, p)) + 2 * abs(m[0x9E + e] - m[0x9E + p]);
            if (d < far) { far = d; best = e; }
        }
        if (best < 0) {
            if (s_bot == 3) {                                /* up and down the street, never out of it */
                const int w = rcr_room_width(m[0x42]) - 160, t = (int)(step * 2 % (unsigned)(2 * w)), to = 80 + (t < w ? t : 2 * w - t);
                b[p] = to > rcr_world_x(m, p) + 6 ? 1 : to < rcr_world_x(m, p) - 6 ? 2 : 0;
                if (step % 40 < 3) b[p] |= 0xC0;
            }
            if (s_bot == 2) b[p] = 1;
            continue;
        }
        const int dx = rcr_world_x(m, best) - rcr_world_x(m, p), dy = m[0x9E + best] - m[0x9E + p];
        static int was[2], still[2];
        still[p] = was[p] == rcr_world_x(m, p) ? still[p] + 1 : 0;
        was[p] = rcr_world_x(m, p);
        if (still[p] > 60 && abs(dx) > 18) { b[p] = (uint8_t)((dx > 0 ? 1 : 2) | (still[p] / 90 % 3 == 1 ? 4 : still[p] / 90 % 3 == 2 ? 8 : 0) | (still[p] % 60 < 4 ? 0xC0 : 0)); if (still[p] % 60 < 12) continue; }
        if (dy > 3) b[p] |= 8; else if (dy < -3) b[p] |= 4;
        if (dx > 18) b[p] |= 1; else if (dx < -18) b[p] |= 2;
        else if (abs(dy) <= 6) { const uint8_t st = m[0x4F + best] & 0x7F; if (st >= 0x0F && st <= 0x12) continue; if (step % 8 < 3) b[p] = (uint8_t)((step / 8 & 3) ? 0x80 : 0x40); else b[p] = dx > 0 ? 1 : 2; if (step % 8 > 4) b[p] = 0; }
    }
}
static void input(void *c, uint8_t b[2])
{
    (void)c;
    if (s_bot) { bot(b); return; }
    if (!s_step_seed) return;
    const uint32_t step = rcr_scene_steps();
    if (step < 40) return;                               /* menus: the --input file */
    for (int p = 0; p < 2; ++p) {
        uint32_t h = (step / 6 + 1) * 2654435761u ^ s_step_seed * 40503u ^ (uint32_t)p * 0x9E3779B9u;
        h ^= h >> 15; h *= 2246822519u; h ^= h >> 13;
        static const uint8_t DIR[8] = { 1, 1, 1, 2, 1 | 8, 1 | 4, 0, 2 };
        b[p] = DIR[h & 7];
        if (step % 6 < 2 && (h >> 8 & 3)) b[p] |= (h >> 10 & 1) ? 0x80 : 0x40;
    }
}

static void report(void)
{
    const RcrSceneStats *s = rcr_scene_stats();
    printf("[RCR] frames=%" PRIu64 " street=%" PRIu64 " other=%" PRIu64 " native=%" PRIu64 " between=%" PRIu64
           " bg_rebuilt=%" PRIu64 " bg_kept=%" PRIu64 " torn_uploads=%" PRIu64 " glitched_tile_frames=%" PRIu64 " blinks_held=%" PRIu64 " lines_over_8=%" PRIu64 " scenes=%" PRIu64
           " pictures_per_step=1:%" PRIu64 " 2:%" PRIu64 " 3:%" PRIu64 " 4:%" PRIu64 " 5+:%" PRIu64 "\n",
           s->frames, s->scene_frames, s->fallback_frames, s->native_frames, s->between, s->bg_rebuilt, s->bg_mismatch,
           s->torn_uploads, s->early_banks, s->held_blinks, s->overflow_lines, s->scenes, s->scene_gap[1], s->scene_gap[2], s->scene_gap[3],
           s->scene_gap[4], s->scene_gap[5] + s->scene_gap[6] + s->scene_gap[7]);
    printf("[RCR] wide=%" PRIu64 " from_map=%" PRIu64 " map_pixels=%" PRIu64 " map_diffs=%" PRIu64 " pieces=%" PRIu64 " piece_diffs=%" PRIu64 "\n",
           s->wide_frames, s->wide_mapped, s->map_pixels, s->map_diffs, s->pieces, s->piece_diffs);
    const RcrTrack *t = rcr_track();
    printf("[RCR] got=%012" PRIx64 " primed=%012" PRIx64 " beaten=%08x again=%u defeated=%u string=%u pops=%u\n", t->got, t->primed,
           (unsigned)t->beaten, t->again, (unsigned)t->count[COUNT_DEFEATED], (unsigned)t->count[COUNT_BEST_STRING], (unsigned)t->pops);
}
static bool option(void *c, const char *name, const char *value)
{
    (void)c;
    if (!strcmp(name, "--rcr-clean")) { s_clean = atoi(value) != 0; settle(); return true; }
    if (!strcmp(name, "--rcr-motion60")) { s_motion = atoi(value) != 0; settle(); return true; }
    if (!strcmp(name, "--rcr-hud")) { s_bars = s_names = s_numbers = s_combo = atoi(value) != 0; settle(); return true; }
    if (!strcmp(name, "--rcr-ach")) { s_ach = atoi(value) != 0; rcr_ach_enable(s_ach, atoi(value) == 2, true); settle(); return true; }
    if (!strcmp(name, "--rcr-cheats")) { rcr_rules_cheat((unsigned)strtoul(value, NULL, 0)); settle(); return true; }
    if (!strcmp(name, "--rcr-captains")) { rcr_rules_captains(atoi(value)); settle(); return true; }
    if (!strcmp(name, "--rcr-wide")) { const int w = atoi(value); s_wide = w > 256; rcr_rules_view(w); settle(); cyc_video_request_width(w); return true; }
    if (!strcmp(name, "--rcr-check")) { rcr_scene_check(true); return true; }
    if (!strcmp(name, "--rcr-bot")) { s_bot = atoi(value); return true; }
    if (!strcmp(name, "--rcr-trace")) { FILE *t = fopen(value, "w"); rcr_scene_trace(t); return t != NULL; }
    if (!strcmp(name, "--rcr-tour")) { s_tour = atoi(value); return true; }
    if (!strcmp(name, "--rcr-pokes")) {
        FILE *f = fopen(value, "r");
        char how[8]; unsigned fr, at, v;
        while (f && s_pokes < 4096 && fscanf(f, "%u %x %7s %x", &fr, &at, how, &v) == 4) {
            s_poke[s_pokes].frame = fr; s_poke[s_pokes].at = (uint16_t)at; s_poke[s_pokes].v = (uint8_t)v; s_poke[s_pokes++].how = !strcmp(how, "or");
        }
        if (f) fclose(f);
        return s_pokes > 0;
    }
    if (!strcmp(name, "--rcr-popup")) { rcr_ach_test(atoi(value)); return true; }
    if (!strcmp(name, "--rcr-report")) { if (!s_report) atexit(report); s_report = true; return true; }
    if (!strcmp(name, "--rcr-step-input")) { s_step_seed = (unsigned)atoi(value); return true; }
    if (!strcmp(name, "--rcr-step-log")) { s_step_log = fopen(value, "wb"); rcr_scene_log(s_step_log); return s_step_log != NULL; }
    return rcr_hd_option(name, value);
}
static const CycHostOption OPTIONS[] = {
    { "--rcr-clean", true, "0/1: draw finished sprite lists without the eight-per-line limit" },
    { "--rcr-motion60", true, "0/1: in-between pictures at 60 per second" },
    { "--rcr-hud", true, "0/1: HP bars, names, damage numbers, combo counter" },
    { "--rcr-ach", true, "0/1: achievements; 2: with cheats too" },
    { "--rcr-cheats", true, "cheats by bit (rcr_rules.h)" },
    { "--rcr-captains", true, "one gang member in N is a captain; 0 off" },
    { "--rcr-wide", true, "picture width, 256 to 864" },
    { "--rcr-check", false, "QA: compare the street maps with the console's picture" },
    { "--rcr-bot", true, "QA: 1 both players fight whoever is there; 2 and walk on" },
    { "--rcr-trace", true, "QA: write where everybody is on every wide picture" },
    { "--rcr-tour", true, "QA: every N frames, into the next of the 73 entrances" },
    { "--rcr-pokes", true, "QA: a file of 'frame address set|or value' lines" },
    { "--rcr-popup", true, "QA: show the message of achievement N" },
    { "--rcr-step-input", true, "QA: pseudo-random buttons per game step (seed)" },
    { "--rcr-step-log", true, "QA: write every step's actor state to a file" },
    { "--rcr-hd-view", true, "HD-2D debug view: 1 depth, 2 normals, 4 occlusion, 6 wireframe" },
    { "--rcr-report", false, "print compositor counters at exit" },
};

/* One button for a jump or a run. The game jumps when A and B both become pressed in the same step ($D27B), and runs when
 * the same direction is pressed again one to seven steps after the first time, by somebody who stands or walks and carries
 * nothing heavy ($D2F9). The launcher's rows; what presses them is cyc_macro_frame. */
static const CycInputProfile MOVES = {
    .macro_heading = "One button for a whole move (hold a run button to keep running)",
    .macro = { { "jump", "Jump (A+B)", 0xC0, false },
               { "run_left", "Run left (double-tap)", 0x02, true },
               { "run_right", "Run right (double-tap)", 0x01, true } },
};
static int pad_seen(void *c, int seat) { (void)c; return seat < 2 ? cyc_cpu_ram()[0xF0 + seat] : -1; }
static bool can_run(void *c, int seat)
{
    (void)c;
    const uint8_t *m = cyc_cpu_ram();
    if (seat > 1 || !rcr_in_street(m) || rcr_paused(m)) return false;
    const bool burdened = (m[0x308 + seat] & 0x80) && m[0x3C5 + seat] < 4;
    return (m[0x4F + seat] & 0x7F) <= 1 && m[0x304 + seat] == 0x80 && !(m[0x5D + seat] & 0x20) && !burdened;
}
static bool lock_to_display(void *c) { (void)c; return s_lock; }
static bool draw_picture(void *c, void *win, void *ren, const uint32_t *argb, int w, int h) 
{
    (void)c;
    return rcr_hd_draw(win, ren, w, h) || rcr_crt_draw(win, ren, argb, w, h);
}
#ifdef CYC_WITH_SDL
#include <SDL.h>
static void event(void *c, const void *e, int player)
{
    (void)c; (void)player;
    const SDL_Event *ev = e;
    if (!s_hd || ev->type != SDL_KEYDOWN || ev->key.repeat) return;
    if (ev->key.keysym.scancode == SDL_SCANCODE_F9) rcr_hd_look_back();
    if (ev->key.keysym.scancode == SDL_SCANCODE_F10) rcr_hd_next_view();
}
#else
#define event NULL
#endif
static void picture_lost(void *c, bool gone) { (void)c; rcr_hd_lost(gone); rcr_crt_lost(gone); }
static bool ui_is_open(void *c) { (void)c; return rcr_gallery_is_open(); }
static void ui_render(void *c) { (void)c; rcr_gallery_render(); }
static CycHostExtras s_extras = {
    .prefer_opengl = true, .draw_picture = draw_picture, .picture_lost = picture_lost, .event = event, .lock_to_display = lock_to_display,
    .input = input, .power_on = power_on, .state_loaded = state_loaded, .frame_begin = frame_begin, .frame_end = frame_end,
    .audio_mix = audio_mix, .ui_is_open = ui_is_open, .ui_render = ui_render, .initial_fit_width = 426,
    .input_profile = &MOVES, .pad_seen = pad_seen, .macro_ready = can_run,
    .options = OPTIONS, .option_count = sizeof OPTIONS / sizeof OPTIONS[0], .option = option,
};
const CycHostExtras *cyc_host_extras(void)
{
#ifdef RCR_HAS_MENU
    static const RecompRuntimeUiItem ITEM[] = { { .key = "rcr.achievements", .section = "Achievements", .label = "Show all achievements",
        .description = "Everything you have unlocked, and what is still to do.", .type = RECOMP_RUNTIME_UI_ACTION } };
    static const RecompRuntimeUiCallbacks CALL = { .run_action = run_action };
    s_extras.menu_items = ITEM;
    s_extras.menu_item_count = 1;
    s_extras.menu_callbacks = &CALL;
#else
    (void)run_action;
#endif
    return &s_extras;
}
