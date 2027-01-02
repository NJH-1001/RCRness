/* hd_test PACKAGE-FOLDER: draws a made-up street in HD-2D with this computer's OpenGL,
 * at every quality and time of day, and checks that the shaders are accepted, that no
 * error comes back, that words on the picture keep their place and colour, and that
 * the ordinary picture can still be drawn afterwards. */
#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rcr_hd.h"

static const char *s_folder;
int nes_mod_read_package_file(const char *package, const char *path, uint8_t **out, uint32_t *size)
{
    char name[1000];
    (void)package;
    snprintf(name, sizeof name, "%s/%s", s_folder, path);
    FILE *f = fopen(name, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    *size = (uint32_t)ftell(f);
    rewind(f);
    *out = malloc(*size + 1);
    const int ok = *out && fread(*out, 1, *size, f) == *size;
    fclose(f);
    return ok;
}
void nes_mod_runtime_free_blob_c(uint8_t *blob) { free(blob); }
const char *nes_mod_runtime_last_error_c(void) { return "no such file"; }

const uint8_t *rcr_prg(void) { return NULL; }              /* no cartridge: the description file alone */

static void street(RcrHdScene *s)
{
    static const uint32_t COLOR[16] = { 0x000000, 0xADADAD, 0x5C5CFF, 0xA57BFF, 0, 0x003800, 0x0C9300, 0x64E000,
                                        0, 0xEEAA00, 0x995500, 0xDDEE77, 0, 0xADADAD, 0x666666, 0xFFFFFF };
    memset(s, 0, sizeof *s);
    s->street = true;
    s->width = 426;
    s->room_width = 768;
    s->room_revision = 1;
    memcpy(s->color, COLOR, sizeof COLOR);
    for (int y = 0; y < HD_ROOM_H; ++y) for (int x = 0; x < 768; ++x)
        s->room[y][x] = (uint8_t)(y < 32 ? 2 : y < 48 ? 5 + (x * 7 + y * 3) % 3 : y < 96 ? 9 + (x / 16 + y / 16) % 3 : 1);
    s->actors = 2;
    for (int i = 0; i < 2; ++i) {
        RcrHdActor *a = &s->actor[i];
        a->x = 150.0f + 90 * (float)i; a->z = 90.0f - 20 * (float)i; a->h = 24.0f * (float)i;
        for (int y = HD_FOOT_Y - 32; y < HD_FOOT_Y; ++y) for (int x = HD_FOOT_X - 8; x < HD_FOOT_X + 8; ++x) a->pixel[y][x] = y < HD_FOOT_Y - 12 ? 0xFFEE8844 : 0xFF2244DD;
    }
    for (int y = 16; y < 24; ++y) for (int x = 100; x < 140; ++x) s->over[y * 426 + x] = 0xFF30C040;
}

int main(int argc, char **argv)
{
    enum { OW = 1278, OH = 720 };                          /* three screen dots to one of the console's */
    static uint32_t got[OW * OH];
    static const char *const LIGHT[] = { "plain", "afternoon", "golden", "overcast", "twilight", "night", "rain" }, *const LEVEL[] = { "low", "medium", "high", "ultra" };
    if (argc != 2) return 2;
    s_folder = argv[1];
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengl");
    if (SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_Window *win = SDL_CreateWindow("hd_test", 0, 0, OW, OH, SDL_WINDOW_OPENGL);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED) : NULL;
    int w = 0, h = 0, bad = 0;
    if (!ren || SDL_GetRendererOutputSize(ren, &w, &h) || w != OW || h != OH) { fprintf(stderr, "window %dx%d: %s\n", w, h, SDL_GetError()); return 1; }
    for (int q = 0; q < 4; ++q) for (int l = 0; l < 7; ++l) {
        if (q != 1 && l != 0 && l != 6) continue;          /* every light once, every quality dry and wet */
        RcrHdSettings set = { (RcrHdQuality)q, "", 1, true, true, true, false, l & 1 };
        snprintf(set.light, sizeof set.light, "%s", LIGHT[l]);
        rcr_hd_set("rcr.hd2d", &set);
        street(rcr_hd_scene());
        bool drawn = true;
        for (int i = 0; i < 2 && drawn; ++i) drawn = rcr_hd_draw(win, ren, 426, HD_LINES);
        if (!drawn) { printf("FAIL %s %s was not drawn\n", LEVEL[q], LIGHT[l]); return 1; }
        memset(got, 0, sizeof got);
        SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_ARGB8888, got, OW * 4);
        double sum = 0;
        for (int y = OH / 3; y < OH; ++y) for (int x = 0; x < OW; ++x) sum += (got[y * OW + x] >> 8) & 255;
        sum /= OW * (OH - OH / 3);
        int off = 0;
        for (int y = 17 * 3; y < 23 * 3; ++y) for (int x = 101 * 3; x < 139 * 3; ++x)
            for (int c = 0; c < 24; c += 8) off += abs((int)(got[y * OW + x] >> c & 255) - (int)(0x30C040u >> c & 255)) > 3;
        int lit = 0;                                       /* above and below the street: black, or scenery if asked for */
        for (int x = 0; x < OW; ++x) lit += (got[5 * 3 * OW + x] & 0xFEFEFE) != 0, lit += (got[230 * 3 * OW + x] & 0xFEFEFE) != 0;
        const bool ok = sum > 12 && sum < 230 && !off && (set.fill ? lit > OW : !lit) && !rcr_hd_faults();
        printf("%s %s %s: brightness %.0f, %d wrong values in the words, %s, %u errors, %.1f ms\n", ok ? "PASS" : "FAIL", LEVEL[q], LIGHT[l], sum, off, lit ? "filled" : "black bars", rcr_hd_faults(), rcr_hd_gpu_ms());
        fflush(stdout);
        bad += !ok;
    }
    SDL_SetRenderDrawColor(ren, 200, 100, 50, 255);
    SDL_RenderClear(ren);
    SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_ARGB8888, got, OW * 4);
    const bool after = (got[OW * OH / 2] & 0xFFFFFF) == 0xC86432;
    printf("%s the ordinary picture afterwards\n", after ? "PASS" : "FAIL");
    rcr_hd_lost(false);
    SDL_Quit();
    return bad || !after;
}
