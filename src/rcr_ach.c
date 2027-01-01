/* rcr_ach.c - see rcr_ach.h. */
#include "rcr_ach.h"

#include "cyc_host_extras.h"
#if __has_include(<SDL.h>)
#include "cyc_user_path.h"
#else                                                      /* the windowless QA program */
static bool cyc_user_path(char *out, size_t n, const char *leaf) { return snprintf(out, n, "%s", leaf) < (int)n; }
#endif
#include "rcr_icons.inc"
#include "rcr_rules.h"
#include "rcr_track.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* color: ground of the badge, an index into GROUND */
enum { GOLD, GREEN, BLUE, RED, PURPLE, TEAL, GREY, ORANGE, PINK, NIGHT };
static const RcrAchievement LIST[ACHIEVEMENTS] = {
    { "Maybe Just a Smile?", "Have $25 in your pocket.", 5, I_COIN, GREEN, -1, 0 },
    { "Sushi Tonight!", "Have $60 in your pocket.", 5, I_SUSHI, GREEN, -1, 0 },
    { "Sushi Every Night!!", "Have $90 in your pocket.", 10, I_FEAST, GOLD, -1, 0 },
    { "Fully Stocked", "Carry a Karma Jolt in each of your last five slots.", 5, I_BOTTLE, PURPLE, -1, 0 },
    { "Get Back Up!!!", "Everybody gets knocked out sometimes.", 1, I_DIZZY, GREY, -1, 0 },
    { "Jujutsu Master", "The ultimate secret technique: knowing Javelin Man, throw one enemy into another.", 10, I_SWIRL, RED, -1, 0 },
    { "Up Up and Away", "Bring Throwing to its maximum.", 10, I_THROW, BLUE, -1, 0 },
    { "Fisting Master", "Bring Punch to its maximum.", 10, I_FIST, BLUE, -1, 0 },
    { "Trial of the Dragon", "Bring Kick to its maximum.", 10, I_FOOT, BLUE, -1, 0 },
    { "Blunt Force Drama", "Bring Weapon to its maximum.", 10, I_PIPE, BLUE, -1, 0 },
    { "Air Bender", "Bring Agility to its maximum.", 10, I_WING, BLUE, -1, 0 },
    { "Come at Me Bro", "Bring Defense to its maximum.", 10, I_SHIELD, BLUE, -1, 0 },
    { "Do You Even Lift Brah?", "Bring Strength to its maximum.", 10, I_WEIGHT, BLUE, -1, 0 },
    { "John Cena Mode", "Bring Will Power to its maximum.", 10, I_FLAME, BLUE, -1, 0 },
    { "Vigorous!", "Bring Max Power to its maximum.", 10, I_HEART, RED, -1, 0 },
    { "Beating a Dead Moose", "Defeat Moose.", 5, I_ANTLERS, ORANGE, -1, 0 },
    { "Runaway Duo", "Defeat Benny and Clyde.", 10, I_DUO, ORANGE, -1, 0 },
    { "Was That a Midboss?", "Defeat Rocko.", 10, I_BRUTE, ORANGE, -1, 0 },
    { "Whip vs Blade", "Defeat Blade.", 10, I_BLADE, ORANGE, -1, 0 },
    { "The Party Zombie", "Defeat Turk.", 10, I_HAT, ORANGE, -1, 0 },
    { "Groovy, Baby~!", "Defeat Mojo.", 10, I_SHADES, ORANGE, -1, 0 },
    { "Banged Up", "Hit the same enemy 20 times in a row.", 4, I_BURST, RED, COUNT_BEST_STRING, 20 },
    { "Zombie God", "Defeat Thor.", 10, I_SKULL, NIGHT, -1, 0 },
    { "The Runaway Duo... Again?", "Defeat Benny and Clyde a second time.", 25, I_DUO, NIGHT, -1, 0 },
    { "Gate Keeper", "Defeat Ivan and enter River City High.", 25, I_GATE, PURPLE, -1, 0 },
    { "Cleanup Time", "Defeat Otis.", 10, I_MOP, TEAL, -1, 0 },
    { "Twin Dragons", "Defeat Randy and Andy.", 25, I_DUO, RED, -1, 0 },
    { "Honor Student", "Defeat Simon and win the game.", 25, I_SCROLL, GOLD, -1, 0 },
    { "Everything Is Bigger..", "Buy a pair of Texas Boots and put them on.", 10, I_BOOT, ORANGE, -1, 0 },
    { "Olympic Training", "Learn Javelin Man.", 10, I_JAVELIN, TEAL, -1, 0 },
    { "Sweet Chin Music", "Learn Dragon Feet.", 5, I_FOOT, TEAL, -1, 0 },
    { "Hardcore Champion", "Learn Grand Slam.", 10, I_BAT, TEAL, -1, 0 },
    { "Rock Hard", "Learn Stone Hands.", 5, I_FIST, TEAL, -1, 0 },
    { "The Boy Wonder!", "Learn Acro Circus.", 5, I_SWIRL, TEAL, -1, 0 },
    { "Dirty Fighting", "Learn Fatal Steps.", 10, I_BOOT, TEAL, -1, 0 },
    { "Welcome to the Velvet Room", "Find Merlin's Mystery Shop.", 4, I_CRYSTAL, PURPLE, -1, 0 },
    { "Shopping Emergency!", "Come to Cyndi's rescue.", 5, I_BAG, PINK, -1, 0 },
    { "Dat Ass", "Take a sauna at the health club, in front of everybody.", 1, I_SHOWER, PINK, -1, 0 },
    { "Garbage Day", "Defeat 10 enemies with a trash can.", 5, I_TRASH, GREY, COUNT_TRASH_CAN, 10 },
    { "Grudge Match", "Defeat more than 100 enemies.", 10, I_HUNDRED, RED, COUNT_DEFEATED, 101 },
    { "Mercy Rule?", "Defeat 5 enemies using other enemies.", 10, I_THROW, RED, COUNT_BY_ENEMY, 5 },
    { "Left My Books at Home", "Defeat every boss inside River City High without knowing a technique.", 25, I_BOOK, NIGHT, -1, 0 },
    { "Advanced Honor Student", "Win the game on Advanced.", 50, I_SCROLL, NIGHT, -1, 0 },
    { "River Cityvania", "Defeat 25 members of the Plague with the chain.", 10, I_CHAIN, NIGHT, COUNT_CHAIN_PLAGUE, 25 },
    { "Fistful of Fingers", "Defeat 25 enemies in a row with Stone Hands: no kicks, no weapons.", 10, I_FIST, GOLD, COUNT_BEST_STONE, 25 },
    { "Late for School", "Go from the first street into River City High: no shops, no fights, not a scratch.", 50, I_CLOCK, GOLD, -1, 0 },
    { "Messing with Tex", "Find and defeat Tex.", 25, I_SHERIFF, GOLD, -1, 0 },
    { "Dragon Your Feet", "Defeat 25 enemies in a row with Dragon Feet: no punches, no weapons.", 10, I_FOOT, GOLD, COUNT_BEST_DRAGON, 25 },
};

static struct { bool have; char date[12]; } s_mine[ACHIEVEMENTS];
static uint32_t s_counts[COUNTS];
static bool s_on, s_with_cheats, s_sound, s_loaded;
static uint64_t s_seen;                                    /* bits of this run already dealt with */
static uint32_t s_serial, s_since_save;
static uint8_t  s_sure[ACHIEVEMENTS];
static int      s_queue[ACHIEVEMENTS], s_queued;
static uint32_t s_age;
static double   s_chime = 1e9;                             /* seconds into the jingle */

const RcrAchievement *rcr_ach_info(int id) { return id >= 1 && id <= ACHIEVEMENTS ? &LIST[id - 1] : NULL; }
bool rcr_ach_have(int id) { return id >= 1 && id <= ACHIEVEMENTS && s_mine[id - 1].have; }
const char *rcr_ach_date(int id) { return rcr_ach_have(id) ? s_mine[id - 1].date : ""; }
uint32_t rcr_ach_progress(int id)
{
    const RcrAchievement *a = rcr_ach_info(id);
    if (!a || a->counter < 0) return 0;
    const uint32_t n = s_on ? rcr_track()->count[a->counter] : s_counts[a->counter];
    return rcr_ach_have(id) || n > a->goal ? a->goal : n;
}
int rcr_ach_total(int *points)
{
    int n = 0, p = 0;
    for (int i = 0; i < ACHIEVEMENTS; ++i) if (s_mine[i].have) { n++; p += LIST[i].points; }
    if (points) *points = p;
    return n;
}

/* ---- the file ---- */

static bool path(char *out, size_t n, const char *leaf) { return cyc_user_path(out, n, leaf); }

void rcr_ach_load(void)
{
    if (s_loaded) return;
    s_loaded = true;
    char p[1024], line[128];
    FILE *f = path(p, sizeof p, "achievements.txt") ? fopen(p, "r") : NULL;
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        int id; char date[12]; unsigned n;
        if (sscanf(line, "unlocked %d %11s", &id, date) == 2 && id >= 1 && id <= ACHIEVEMENTS) {
            s_mine[id - 1].have = true;
            memcpy(s_mine[id - 1].date, date, sizeof date);
        } else if (sscanf(line, "count %d %u", &id, &n) == 2 && id >= 0 && id < COUNTS) {
            s_counts[id] = n;
        }
    }
    fclose(f);
}

void rcr_ach_save(void)
{
    if (!cyc_host_saves_enabled() || !s_loaded) return;
    char p[1024], q[1024];
    if (!path(p, sizeof p, "achievements.txt") || !path(q, sizeof q, "achievements.new")) return;
    FILE *f = fopen(q, "w");
    if (!f) return;
    fprintf(f, "# River City Ransom - achievements unlocked on this computer\n");
    for (int i = 0; i < ACHIEVEMENTS; ++i)
        if (s_mine[i].have) fprintf(f, "unlocked %d %s %s\n", i + 1, s_mine[i].date, LIST[i].title);
    for (int i = 0; i < COUNTS; ++i) fprintf(f, "count %d %u\n", i, (unsigned)s_counts[i]);
    const bool ok = !ferror(f);
    if (fclose(f) || !ok) { remove(q); return; }
#ifdef _WIN32
    remove(p);
#endif
    if (rename(q, p)) fprintf(stderr, "[RCR] could not write %s\n", p);
    s_since_save = 0;
}
const uint32_t *rcr_ach_saved_counts(void) { rcr_ach_load(); s_seen = 0; memset(s_sure, 0, sizeof s_sure); return s_counts; }
void rcr_ach_reset_all(void)
{
    memset(s_mine, 0, sizeof s_mine);
    memset(s_counts, 0, sizeof s_counts);
    s_queued = 0;
    rcr_track_forget();
    s_seen = 0;
    rcr_ach_save();
}

/* ---- awarding ---- */

void rcr_ach_enable(bool on, bool with_cheats, bool sound) { s_on = on; s_with_cheats = with_cheats; s_sound = sound; if (on) rcr_ach_load(); }
bool rcr_ach_blocked(void) { return !s_with_cheats && rcr_rules_cheats() != 0; }

static void show(int id) { if (s_queued < ACHIEVEMENTS) s_queue[s_queued++] = id; if (s_queued == 1) { s_age = 0; s_chime = 0; } }
void rcr_ach_test(int id) { if (rcr_ach_info(id)) show(id); }

void rcr_ach_frame(bool replaying, bool online)
{
    if (!s_on || replaying) return;
    const RcrTrack *t = rcr_track();
    if (s_serial != rcr_track_load_serial()) {             /* a loaded state brings back what was earned before it */
        s_serial = rcr_track_load_serial();
        s_seen = t->got;
        memset(s_sure, 0, sizeof s_sure);
    }
    bool fresh = false;
    for (int i = 0; i < ACHIEVEMENTS; ++i) {
        const uint64_t bit = 1ull << i;
        if (!(t->got & bit)) { s_sure[i] = 0; s_seen &= ~bit; continue; }
        if (s_seen & bit) continue;
        if (online && ++s_sure[i] < 40) continue;          /* a guess of the other side's buttons may still be taken back */
        s_seen |= bit;
        if (s_mine[i].have) continue;
        s_mine[i].have = true;
        const time_t now = time(NULL);
        const struct tm *l = localtime(&now);
        if (!l || !strftime(s_mine[i].date, sizeof s_mine[i].date, "%Y-%m-%d", l)) strcpy(s_mine[i].date, "-");
        show(i + 1);
        fresh = true;
    }
    memcpy(s_counts, t->count, sizeof s_counts);
    if (fresh || ++s_since_save > 60 * 60) rcr_ach_save();
    if (s_queued && ++s_age > 300) {
        memmove(s_queue, s_queue + 1, sizeof s_queue[0] * (size_t)--s_queued);
        s_age = 0;
        if (s_queued) s_chime = 0;
    }
}
int rcr_ach_popup(uint32_t *age) { *age = s_age; return s_queued ? s_queue[0] : 0; }

/* Three rising notes, mixed over the game's sound on its way out. */
void rcr_ach_audio(int16_t *out, size_t n, unsigned rate)
{
    if (!s_sound || s_chime > 1.2 || !rate) return;
    static const double NOTE[4] = { 659.26, 783.99, 1046.5, 1318.5 };
    for (size_t i = 0; i < n; ++i) {
        const double t = s_chime;
        s_chime += 1.0 / rate;
        const int k = t < 0.27 ? (int)(t / 0.09) : 3;
        const double in = t - k * 0.09;
        if (in < 0) continue;
        const double env = exp(-in * (k == 3 ? 4.0 : 9.0)) * (in < 0.003 ? in / 0.003 : 1);
        const double phase = fmod(t * NOTE[k], 1.0), wave = phase < 0.25 ? 1.0 : -0.333;
        int v = out[i] + (int)(wave * env * 3800);
        out[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
    }
}

/* ---- badges ---- */

void rcr_ach_badge(int id, bool lit, uint32_t out[256])
{
    static const uint32_t GROUND[][3] = {                  /* ground, its lower half, second tone of the ink */
        { 0xFFC98A12, 0xFFA66C08, 0xFFFFE08A }, { 0xFF2E8B45, 0xFF216B34, 0xFFB9F2A6 }, { 0xFF2F62C4, 0xFF234A98, 0xFFA9CBFF },
        { 0xFFC03A32, 0xFF972B26, 0xFFFFC2A8 }, { 0xFF7A3FB0, 0xFF5D2E8A, 0xFFE3C0FF }, { 0xFF1E8A8E, 0xFF166A6E, 0xFFA8F0EA },
        { 0xFF6B7280, 0xFF525863, 0xFFDDE3EC }, { 0xFFD06A1C, 0xFFA85212, 0xFFFFD7A6 }, { 0xFFD05A92, 0xFFA84574, 0xFFFFD0E4 },
        { 0xFF2A2F55, 0xFF1E2240, 0xFFB7BEF5 },
    };
    const RcrAchievement *a = rcr_ach_info(id);
    memset(out, 0, 256 * sizeof *out);
    if (!a) return;
    const uint32_t g = lit ? GROUND[a->color][0] : 0xFF3A3D44, h = lit ? GROUND[a->color][1] : 0xFF303339;
    const uint32_t tone = lit ? GROUND[a->color][2] : 0xFF565A63, ink = lit ? 0xFFFFFFFF : 0xFF7C818C;
    const uint32_t rim = lit ? (a->points >= 25 ? 0xFFFFD34A : 0xFFF2F2F2) : 0xFF60646E;
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            const bool corner = (x == 0 || x == 15) && (y == 0 || y == 15);
            if (corner) continue;
            out[y * 16 + x] = x == 0 || x == 15 || y == 0 || y == 15 ? rim : y < 8 ? g : h;
        }
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 12; ++x) {
            const char c = ICON[a->icon][y][x];
            uint32_t *p = &out[(y + 2) * 16 + x + 2];
            if (c == '#') { *p = ink; if (x < 11 && y < 11 && ICON[a->icon][y + 1][x + 1] == '.') out[(y + 3) * 16 + x + 3] = 0xFF101018; }
        }
    for (int y = 0; y < 12; ++y)
        for (int x = 0; x < 12; ++x) {
            const char c = ICON[a->icon][y][x];
            if (c != '.') out[(y + 2) * 16 + x + 2] = c == '#' ? ink : tone;
        }
}
