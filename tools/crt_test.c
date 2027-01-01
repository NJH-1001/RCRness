/* crt_test PACKAGE-FOLDER: draws both CRT presets with this computer's OpenGL
 * and compares every dot with the same mathematics in C (rcr_crt_reference). */
#include <SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "rcr_crt.h"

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

int main(int argc, char **argv)
{
    enum { W = 256, H = 240, OW = 1024, OH = 768 };
    static uint32_t picture[W * H], want[OW * OH], got[OW * OH];
    static const char *const PRESET[] = { "Sony Trinitron.ini", "JVC.ini" };
    if (argc != 2) return 2;
    s_folder = argv[1];
    for (int i = 0; i < W * H; ++i) {                      /* blocks of many colours, and noise */
        const unsigned x = (unsigned)i % W, y = (unsigned)i / W, n = (unsigned)i * 2654435761u;
        picture[i] = 0xFF000000u | (y < 120 ? (x / 8 * 37 & 255) << 16 | (y / 8 * 53 & 255) << 8 | ((x + y) / 16 * 29 & 255) : n >> 8);
    }
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_RENDER_DRIVER, "opengl");
    if (SDL_Init(SDL_INIT_VIDEO)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    SDL_Window *win = SDL_CreateWindow("crt_test", 0, 0, OW, OH, SDL_WINDOW_OPENGL);
    SDL_Renderer *ren = win ? SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED) : NULL;
    int w = 0, h = 0, bad = 0;
    if (!ren || SDL_GetRendererOutputSize(ren, &w, &h) || w != OW || h != OH) { fprintf(stderr, "window %dx%d: %s\n", w, h, SDL_GetError()); return 1; }
    for (int p = 0; p < 2; ++p) {
        if (!rcr_crt_select("rcr.crt", PRESET[p], RCR_ASPECT_TV, true)) return 1;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        if (!rcr_crt_draw(win, ren, picture, W, H)) { printf("FAIL %s was not drawn\n", PRESET[p]); return 1; }
        SDL_RenderReadPixels(ren, NULL, SDL_PIXELFORMAT_ARGB8888, got, OW * 4);
        rcr_crt_reference(picture, W, H, want, OW, OH);
        int most = 0, off = 0;
        for (int i = 0; i < OW * OH; ++i)
            for (int c = 0; c < 24; c += 8) {
                const int d = abs((int)(got[i] >> c & 255) - (int)(want[i] >> c & 255));
                if (d > most) most = d;
                off += d > 2;
            }
        const double share = off * 100.0 / (OW * OH * 3.0);
        printf("%s %s: largest difference %d of 255, %.4f%% of values off by more than 2\n", share < 0.5 ? "PASS" : "FAIL", PRESET[p], most, share);
        bad += share >= 0.5;
    }
    SDL_Quit();
    return bad != 0;
}
