/* hd_gl.c - draws an RcrHdScene with OpenGL 3.3, in a context of its own on
 * SDL's window. The passes: shadow map, the scene in linear HDR light (with a
 * mirrored one first when the ground is wet), ambient occlusion, light in the
 * air, glow, and the finish with the bars and words on top. */
#include "rcr_hd.h"

#include "mod_runtime.h"

#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static RcrHdScene    s_scene;
static RcrHdSettings s_set = { HD_HIGH, "", 1, true, true, true, false, false };
static char          s_package[40];
static bool          s_on, s_look_back;      /* F9: the original for a while */
static int           s_level = HD_HIGH;       /* the quality in use */
static unsigned      s_faults;               /* errors from OpenGL so far */
static int           s_show_first;            /* --rcr-hd-view */
static int           s_show;                 /* F10 */

bool rcr_hd_wanted(void) { return s_on && !s_look_back; }
RcrHdScene *rcr_hd_scene(void) { return &s_scene; }

/* as common.glsl parallax() */
static float parallax(float z)
{
    const float near_part = z < -60 ? -60 : z > 113 ? 113 : z;
    return 1.0f / (1.0f + s_set.depth * (0.35f * (near_part - 80) + (z > 113 ? z - 113 : 0)) * 0.001f);
}
float rcr_hd_picture_x(const RcrHdScene *s, float x, float z)
{
    const float half = (float)s->width / 2;
    return (x - s->left - half) * parallax(z) + half;
}

/* ---- lights.txt ---- */

typedef struct {
    float sun[2], sun_color[3], sky_color[3], bounce[3], sky_top[3], sky_low[3], cloud_color[3], fog_color[3], tint[3], fog[3];
    float clouds, stars, glow, air, bloom, exposure, saturation, contrast, vignette, lamps, glass, leaves, motes, wet, rain,
          shadow_soft, shadow, rim, shade, windows, own_sky;
} Light;
static Light s_light;

static void read_light(const char *name)
{
    Light l = { .sun = { -50, 45 }, .sun_color = { 1, 1, 1 }, .sky_color = { .5f, .5f, .5f }, .bounce = { .3f, .3f, .3f }, .tint = { 1, 1, 1 },
                .fog = { 0, 120, 0 }, .exposure = 1, .saturation = 1, .shadow = 0.92f, .shadow_soft = 1.6f, .rim = 0.7f, .glass = 0.1f };
#define ONE(f) { #f, offsetof(Light, f), 1 }
#define THREE(f) { #f, offsetof(Light, f), 3 }
    static const struct { const char *name; size_t at; int count; } KEY[] = {
        { "sun", offsetof(Light, sun), 2 }, THREE(sun_color), THREE(sky_color), THREE(bounce), THREE(sky_top), THREE(sky_low), THREE(cloud_color),
        THREE(fog_color), THREE(tint), THREE(fog), ONE(clouds), ONE(stars), ONE(glow), ONE(air), ONE(bloom), ONE(exposure), ONE(saturation),
        ONE(contrast), ONE(vignette), ONE(lamps), ONE(glass), ONE(leaves), ONE(motes), ONE(wet), ONE(rain), ONE(shadow_soft), ONE(shadow), ONE(rim), ONE(shade), ONE(windows),
        ONE(own_sky),
    };
    char *text = hd_read_text(s_package, "lights.txt"), want[32];
    snprintf(want, sizeof want, "[%s]", name[0] ? name : "afternoon");
    bool in = false, found = false;
    for (char *line = text ? strtok(text, "\r\n") : NULL; line; line = strtok(NULL, "\r\n")) {
        char *note = strchr(line, '#'), key[24];
        if (note) *note = 0;
        while (isspace((unsigned char)*line)) ++line;
        if (*line == '[') { in = !strncmp(line, want, strlen(want)); found |= in; continue; }
        int used = 0;
        if (!in || sscanf(line, "%23s%n", key, &used) != 1) continue;
        bool known = false;
        for (size_t i = 0; i < sizeof KEY / sizeof KEY[0]; ++i) {
            if (strcmp(KEY[i].name, key)) continue;
            known = true;
            char *at = line + used;
            for (int k = 0; k < KEY[i].count; ++k) ((float *)((char *)&l + KEY[i].at))[k] = strtof(at, &at);
        }
        if (!known) fprintf(stderr, "[HD] lights.txt %s: what is \"%s\"?\n", want, key);
    }
    free(text);
    if (!found) fprintf(stderr, "[HD] lights.txt has no %s\n", want);
    s_light = l;
}

static bool s_reload = true;

void rcr_hd_set(const char *package, const RcrHdSettings *settings)
{
    s_on = package != NULL;
    s_reload = true;
    s_scene.street = false;
    if (!package) return;
    snprintf(s_package, sizeof s_package, "%s", package);
    s_set = *settings;
    s_level = s_set.quality == HD_AUTO ? HD_HIGH : s_set.quality;
    if (!s_set.live) s_show = s_show_first;
}

#ifdef CYC_WITH_SDL
#include <SDL.h>
#include <SDL_opengl.h>
#include "SDL_opengl_glext.h"

#define GL_ALL(X) \
    X(const GLubyte *, GetString, (GLenum)) X(void, GetIntegerv, (GLenum, GLint *)) X(GLenum, GetError, (void)) \
    X(void, Enable, (GLenum)) X(void, Disable, (GLenum)) X(void, DepthFunc, (GLenum)) X(void, DepthMask, (GLboolean)) X(void, CullFace, (GLenum)) \
    X(void, BlendFunc, (GLenum, GLenum)) X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) X(void, Clear, (GLbitfield)) \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) X(void, Scissor, (GLint, GLint, GLsizei, GLsizei)) X(void, PolygonMode, (GLenum, GLenum)) X(void, PolygonOffset, (GLfloat, GLfloat)) \
    X(void, PixelStorei, (GLenum, GLint)) X(void, ActiveTexture, (GLenum)) X(void, BindTexture, (GLenum, GLuint)) \
    X(void, GenTextures, (GLsizei, GLuint *)) X(void, DeleteTextures, (GLsizei, const GLuint *)) X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *)) \
    X(GLuint, CreateShader, (GLenum)) X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) X(void, CompileShader, (GLuint)) \
    X(void, GetShaderiv, (GLuint, GLenum, GLint *)) X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) X(void, DeleteShader, (GLuint)) \
    X(GLuint, CreateProgram, (void)) X(void, AttachShader, (GLuint, GLuint)) X(void, LinkProgram, (GLuint)) X(void, GetProgramiv, (GLuint, GLenum, GLint *)) \
    X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) X(void, UseProgram, (GLuint)) X(void, DeleteProgram, (GLuint)) \
    X(GLint, GetUniformLocation, (GLuint, const GLchar *)) X(void, Uniform1i, (GLint, GLint)) X(void, Uniform1f, (GLint, GLfloat)) \
    X(void, Uniform2f, (GLint, GLfloat, GLfloat)) X(void, Uniform3fv, (GLint, GLsizei, const GLfloat *)) X(void, Uniform4fv, (GLint, GLsizei, const GLfloat *)) \
    X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) X(void, UniformMatrix4fv, (GLint, GLsizei, GLboolean, const GLfloat *)) \
    X(void, GenVertexArrays, (GLsizei, GLuint *)) X(void, BindVertexArray, (GLuint)) X(void, DeleteVertexArrays, (GLsizei, const GLuint *)) \
    X(void, GenBuffers, (GLsizei, GLuint *)) X(void, BindBuffer, (GLenum, GLuint)) X(void, BufferData, (GLenum, GLsizeiptr, const void *, GLenum)) \
    X(void, DeleteBuffers, (GLsizei, const GLuint *)) X(void, EnableVertexAttribArray, (GLuint)) \
    X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) \
    X(void, VertexAttribIPointer, (GLuint, GLint, GLenum, GLsizei, const void *)) \
    X(void, DrawArrays, (GLenum, GLint, GLsizei)) X(void, DrawElements, (GLenum, GLsizei, GLenum, const void *)) \
    X(void, DrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei)) \
    X(void, GenFramebuffers, (GLsizei, GLuint *)) X(void, BindFramebuffer, (GLenum, GLuint)) X(void, DeleteFramebuffers, (GLsizei, const GLuint *)) \
    X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) X(GLenum, CheckFramebufferStatus, (GLenum)) \
    X(void, DrawBuffers, (GLsizei, const GLenum *)) X(void, ReadBuffer, (GLenum)) X(void, DrawBuffer, (GLenum)) \
    X(void, GenRenderbuffers, (GLsizei, GLuint *)) X(void, BindRenderbuffer, (GLenum, GLuint)) X(void, DeleteRenderbuffers, (GLsizei, const GLuint *)) \
    X(void, RenderbufferStorageMultisample, (GLenum, GLsizei, GLenum, GLsizei, GLsizei)) \
    X(void, FramebufferRenderbuffer, (GLenum, GLenum, GLenum, GLuint)) \
    X(void, BlitFramebuffer, (GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(void, GenQueries, (GLsizei, GLuint *)) X(void, DeleteQueries, (GLsizei, const GLuint *)) X(void, BeginQuery, (GLenum, GLuint)) X(void, EndQuery, (GLenum)) \
    X(void, GetQueryObjectuiv, (GLuint, GLenum, GLuint *))

enum { P_SCENE, P_SHADOW, P_PERSON, P_SKY, P_MOTES, P_OCCLUSION, P_AIR, P_SHRINK, P_GROW, P_FINISH, PROGRAMS, GLOWS = 6, TIMES = 4 };
typedef struct { GLuint texture, frame; int w, h; } Target;

static struct {
#define DECLARE(ret, name, args) ret (APIENTRY *name) args;
    GL_ALL(DECLARE)
#undef DECLARE
    SDL_GLContext context;
    SDL_Window *window;
    bool failed, built;
    GLuint program[PROGRAMS], now;
    GLuint empty, scene_array, scene_vertex, scene_index;
    GLuint noise, clouds; GLuint canvas, cells, shapes, over;
    GLuint shadow_frame, shadow_map; int shadow_size;
    GLuint many_frame, many[3];                     /* multisampled: colour, surface, depth */
    Target scene, occlusion, air, glow[GLOWS], mirror;
    GLuint surface, depth, mirror_depth, mirror_surface;
    int w, h, samples;
    GLuint query[TIMES]; int asked; float gpu_ms; int waited; unsigned frames;
    unsigned room_revision;
    int area;
} g;
static HdPlace s_place = { .area = -1 };

typedef struct { int samples, shadow, taps, occlusion, air; float scale; bool mirror, glow; } Level;
static const Level LEVEL[] = {
    [HD_LOW]    = { 0, 1024, 4,  0,  0,  0.75f, false, true },
    [HD_MEDIUM] = { 2, 2048, 8,  6,  10, 1.0f,  true,  true },
    [HD_HIGH]   = { 4, 2048, 12, 10, 18, 1.0f,  true,  true },
    [HD_ULTRA]  = { 8, 4096, 12, 16, 32, 1.0f,  true,  true },
};

/* ---- programs ---- */

static GLuint compile(GLenum kind, const char *const *part, int parts, const char *name)
{
    GLuint id = g.CreateShader(kind);
    g.ShaderSource(id, parts, part, NULL);
    g.CompileShader(id);
    GLint ok = 0;
    g.GetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (ok) return id;
    char log[1500] = "";
    g.GetShaderInfoLog(id, sizeof log, NULL, log);
    fprintf(stderr, "[HD] %s: %s\n", name, log);
    g.DeleteShader(id);
    return 0;
}
static bool load_programs(void)
{
    static const struct { const char *vertex, *fragment; bool light; } WHAT[PROGRAMS] = {
        [P_SCENE] = { "scene.vert", "scene.frag", true }, [P_SHADOW] = { "scene.vert", "shadow.frag", false }, [P_PERSON] = { "person.vert", "person.frag", true },
        [P_SKY] = { "screen.vert", "sky.frag", false }, [P_MOTES] = { "motes.vert", "motes.frag", true },
        [P_OCCLUSION] = { "screen.vert", "occlusion.frag", false }, [P_AIR] = { "screen.vert", "air.frag", true },
        [P_SHRINK] = { "screen.vert", "shrink.frag", false }, [P_GROW] = { "screen.vert", "grow.frag", false }, [P_FINISH] = { "screen.vert", "finish.frag", false },
    };
    char *common = hd_read_text(s_package, "shaders/common.glsl"), *light = hd_read_text(s_package, "shaders/light.glsl");
    GLuint made[PROGRAMS] = { 0 };
    bool all = common && light;
    for (int i = 0; i < PROGRAMS && all; ++i) {
        char path[48];
        snprintf(path, sizeof path, "shaders/%s", WHAT[i].vertex);
        char *v = hd_read_text(s_package, path);
        snprintf(path, sizeof path, "shaders/%s", WHAT[i].fragment);
        char *f = hd_read_text(s_package, path);
        GLuint a = 0, b = 0;
        if (v && f) {
            const char *pv[2] = { common, v }, *pf[3] = { common, WHAT[i].light ? light : "", f };
            a = compile(GL_VERTEX_SHADER, pv, 2, WHAT[i].vertex);
            b = compile(GL_FRAGMENT_SHADER, pf, 3, WHAT[i].fragment);
        }
        GLint linked = 0;
        if (a && b) {
            made[i] = g.CreateProgram();
            g.AttachShader(made[i], a);
            g.AttachShader(made[i], b);
            g.LinkProgram(made[i]);
            g.GetProgramiv(made[i], GL_LINK_STATUS, &linked);
            if (!linked) { char log[1000] = ""; g.GetProgramInfoLog(made[i], sizeof log, NULL, log); fprintf(stderr, "[HD] %s: %s\n", WHAT[i].fragment, log); }
        }
        if (a) g.DeleteShader(a);
        if (b) g.DeleteShader(b);
        free(v);
        free(f);
        all = linked != 0;
    }
    free(common);
    free(light);
    for (int i = 0; i < PROGRAMS; ++i) {                   /* a mistake while editing keeps the last good ones */
        if (all) { if (g.program[i]) g.DeleteProgram(g.program[i]); g.program[i] = made[i]; }
        else if (made[i]) g.DeleteProgram(made[i]);
    }
    return all;
}

static GLint at(const char *name) { return g.GetUniformLocation(g.now, name); }
static void set1(const char *n, float v) { g.Uniform1f(at(n), v); }
static void seti(const char *n, int v) { g.Uniform1i(at(n), v); }
static void set2(const char *n, float a, float b) { g.Uniform2f(at(n), a, b); }
static void set3(const char *n, const float *v) { g.Uniform3fv(at(n), 1, v); }
static void set4(const char *n, float a, float b, float c, float d) { g.Uniform4f(at(n), a, b, c, d); }
static void texture(int unit, const char *name, GLuint id) { g.ActiveTexture((GLenum)(GL_TEXTURE0 + unit)); g.BindTexture(GL_TEXTURE_2D, id); g.ActiveTexture(GL_TEXTURE0); if (name) seti(name, unit); }

static void use(int program) { g.now = g.program[program]; g.UseProgram(g.now); seti("noise_map", 9); seti("clouds_map", 10); }

/* ---- memory on the card ---- */

static GLuint new_texture(GLint format, int w, int h, GLenum layout, GLenum type, GLint filter)
{
    GLuint id;
    g.GenTextures(1, &id);
    g.BindTexture(GL_TEXTURE_2D, id);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g.TexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, layout, type, NULL);
    return id;
}
static void new_target(Target *t, GLint format, int w, int h)
{
    t->w = w < 1 ? 1 : w;
    t->h = h < 1 ? 1 : h;
    t->texture = new_texture(format, t->w, t->h, GL_RGBA, GL_FLOAT, GL_LINEAR);
    g.GenFramebuffers(1, &t->frame);
    g.BindFramebuffer(GL_FRAMEBUFFER, t->frame);
    g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->texture, 0);
}
static void drop_target(Target *t)
{
    if (t->texture) g.DeleteTextures(1, &t->texture);
    if (t->frame) g.DeleteFramebuffers(1, &t->frame);
    memset(t, 0, sizeof *t);
}
static void drop_targets(void)
{
    Target *all[] = { &g.scene, &g.occlusion, &g.air, &g.mirror };
    for (int i = 0; i < 4; ++i) drop_target(all[i]);
    for (int i = 0; i < GLOWS; ++i) drop_target(&g.glow[i]);
    GLuint t[4] = { g.surface, g.depth, g.mirror_depth, g.mirror_surface };
    g.DeleteTextures(4, t);
    g.surface = g.depth = g.mirror_depth = g.mirror_surface = 0;
    if (g.many_frame) { g.DeleteFramebuffers(1, &g.many_frame); g.DeleteRenderbuffers(3, g.many); g.many_frame = 0; }
    if (g.shadow_frame) { g.DeleteFramebuffers(1, &g.shadow_frame); g.DeleteTextures(1, &g.shadow_map); g.shadow_frame = 0; }
    g.w = g.h = 0;
}
static bool size_targets(int w, int h, const Level *v)
{
    if (g.w == w && g.h == h && g.samples == v->samples && g.shadow_size == v->shadow) return true;
    drop_targets();
    static const GLenum TWO[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 };
    new_target(&g.scene, GL_RGBA16F, w, h);
    g.surface = new_texture(GL_RGBA8, w, h, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    g.depth = new_texture(GL_DEPTH_COMPONENT32F, w, h, GL_DEPTH_COMPONENT, GL_FLOAT, GL_NEAREST);
    g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, g.surface, 0);
    g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g.depth, 0);
    g.DrawBuffers(2, TWO);
    bool ok = g.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (v->samples) {
        GLint most = 0;
        g.GetIntegerv(GL_MAX_SAMPLES, &most);
        const int n = v->samples < most ? v->samples : most;
        static const GLenum FORMAT[3] = { GL_RGBA16F, GL_RGBA8, GL_DEPTH_COMPONENT32F }, WHERE[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_DEPTH_ATTACHMENT };
        g.GenFramebuffers(1, &g.many_frame);
        g.BindFramebuffer(GL_FRAMEBUFFER, g.many_frame);
        g.GenRenderbuffers(3, g.many);
        for (int i = 0; i < 3; ++i) {
            g.BindRenderbuffer(GL_RENDERBUFFER, g.many[i]);
            g.RenderbufferStorageMultisample(GL_RENDERBUFFER, n, FORMAT[i], w, h);
            g.FramebufferRenderbuffer(GL_FRAMEBUFFER, WHERE[i], GL_RENDERBUFFER, g.many[i]);
        }
        g.DrawBuffers(2, TWO);
        ok = ok && g.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    new_target(&g.occlusion, GL_RGBA8, (w + 1) / 2, (h + 1) / 2);
    new_target(&g.air, GL_RGBA16F, (w + 3) / 4, (h + 3) / 4);
    for (int i = 0; i < GLOWS; ++i) new_target(&g.glow[i], GL_RGBA16F, w >> (i + 1), h >> (i + 1));
    new_target(&g.mirror, GL_RGBA16F, (w + 1) / 2, (h + 1) / 2);
    g.mirror_depth = new_texture(GL_DEPTH_COMPONENT24, g.mirror.w, g.mirror.h, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, GL_NEAREST);
    g.mirror_surface = new_texture(GL_RGBA8, g.mirror.w, g.mirror.h, GL_RGBA, GL_UNSIGNED_BYTE, GL_NEAREST);
    g.BindFramebuffer(GL_FRAMEBUFFER, g.mirror.frame);
    g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT1, GL_TEXTURE_2D, g.mirror_surface, 0);
    g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g.mirror_depth, 0);
    g.DrawBuffers(2, TWO);
    g.shadow_map = new_texture(GL_DEPTH_COMPONENT24, v->shadow, v->shadow, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, GL_LINEAR);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    g.GenFramebuffers(1, &g.shadow_frame);
    g.BindFramebuffer(GL_FRAMEBUFFER, g.shadow_frame);
    g.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, g.shadow_map, 0);
    g.DrawBuffer(GL_NONE);
    g.ReadBuffer(GL_NONE);
    ok = ok && g.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    g.w = w; g.h = h; g.samples = v->samples; g.shadow_size = v->shadow;
    return ok;
}

/* ---- starting ---- */

static float lattice(int x, int y, unsigned seed)
{
    unsigned h = (unsigned)x * 374761393u + (unsigned)y * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535;
}
/* Noise is looked up, not worked out: a good part of the work per dot on older cards. */
static void bake_noise(void)
{
    enum { N = 256, C = 1024, UNITS = 64 };
    uint16_t *t = malloc(C * C * sizeof *t);
    if (!t) return;
    for (int y = 0; y < N; ++y) for (int x = 0; x < N; ++x) t[y * N + x] = (uint16_t)(lattice(x, y, 1) * 65535);
    g.noise = new_texture(GL_R16, N, N, GL_RED, GL_UNSIGNED_SHORT, GL_LINEAR);
    g.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    g.BindTexture(GL_TEXTURE_2D, g.noise);
    g.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, N, N, GL_RED, GL_UNSIGNED_SHORT, t);
    for (int y = 0; y < C; ++y) for (int x = 0; x < C; ++x) {
        float sum = 0, size = 0.5f;
        for (int o = 0; o < 4; ++o, size /= 2) {
            const int cell = C / UNITS >> o, n = UNITS << o, i = x / cell, j = y / cell;
            float u = ((float)(x % cell)) / (float)cell, v = ((float)(y % cell)) / (float)cell;
            u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
            const unsigned k = (unsigned)o + 2;
            const float a = lattice(i, j, k), b = lattice((i + 1) % n, j, k), c = lattice(i, (j + 1) % n, k), d = lattice((i + 1) % n, (j + 1) % n, k);
            sum += size * (a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v);
        }
        t[y * C + x] = (uint16_t)(sum * 65535);
    }
    g.clouds = new_texture(GL_R16, C, C, GL_RED, GL_UNSIGNED_SHORT, GL_LINEAR);
    g.BindTexture(GL_TEXTURE_2D, g.clouds);
    g.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, C, C, GL_RED, GL_UNSIGNED_SHORT, t);
    const GLuint both[2] = { g.noise, g.clouds };
    for (int i = 0; i < 2; ++i) {
        g.BindTexture(GL_TEXTURE_2D, both[i]);
        g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
        g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_REPEAT);
    }
    free(t);
}

static bool start(SDL_Window *window)
{
    if (g.failed) return false;
    if (g.context) return g.window == window && SDL_GL_MakeCurrent(window, g.context) == 0;
    g.failed = true;
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
    SDL_GL_SetAttribute(SDL_GL_SHARE_WITH_CURRENT_CONTEXT, 0);
    g.context = SDL_GL_CreateContext(window);
    SDL_GL_ResetAttributes();
    if (!g.context) { fprintf(stderr, "[HD] needs OpenGL 3.3: %s\n", SDL_GetError()); return false; }
#define LOAD(ret, name, args) \
    if (!(g.name = (ret (APIENTRY *) args)SDL_GL_GetProcAddress("gl" #name))) { fprintf(stderr, "[HD] OpenGL lacks gl" #name "\n"); return false; }
    GL_ALL(LOAD)
#undef LOAD
    g.window = window;
    if (!load_programs()) return false;
    printf("[HD] OpenGL %s, %s\n", (const char *)g.GetString(GL_VERSION), (const char *)g.GetString(GL_RENDERER));
    g.GenVertexArrays(1, &g.empty);
    g.GenVertexArrays(1, &g.scene_array);
    g.BindVertexArray(g.scene_array);
    g.GenBuffers(1, &g.scene_vertex);
    g.GenBuffers(1, &g.scene_index);
    g.BindBuffer(GL_ARRAY_BUFFER, g.scene_vertex);
    g.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, g.scene_index);
    g.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(HdVertex), (void *)offsetof(HdVertex, x));
    g.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(HdVertex), (void *)offsetof(HdVertex, u));
    g.VertexAttribPointer(2, 3, GL_BYTE, GL_TRUE, sizeof(HdVertex), (void *)offsetof(HdVertex, normal));
    g.VertexAttribIPointer(3, 1, GL_UNSIGNED_BYTE, sizeof(HdVertex), (void *)offsetof(HdVertex, material));
    for (GLuint i = 0; i < 4; ++i) g.EnableVertexAttribArray(i);
    g.canvas = new_texture(GL_RG8UI, HD_CANVAS_W, HD_LINES, GL_RG_INTEGER, GL_UNSIGNED_BYTE, GL_NEAREST);
    g.cells = new_texture(GL_RGBA8, HD_CELL_W * HD_ACTORS, HD_CELL_H, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_NEAREST);
    g.shapes = new_texture(GL_RGBA8, HD_CELL_W * HD_ACTORS, HD_CELL_H, GL_RGBA, GL_UNSIGNED_BYTE, GL_LINEAR);
    g.over = new_texture(GL_RGBA8, HD_WIDE, HD_LINES, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, GL_NEAREST);
    bake_noise();
    g.GenQueries(TIMES, g.query);
    g.room_revision = 0;
    g.area = -1;
    g.failed = false;
    return true;
}

void rcr_hd_lost(bool gone)
{
    if (g.context && !gone) {
        SDL_GLContext was = SDL_GL_GetCurrentContext();
        SDL_Window *on = SDL_GL_GetCurrentWindow();
        SDL_GL_DeleteContext(g.context);                   /* and everything in it: nothing is shared */
        if (was && was != g.context) SDL_GL_MakeCurrent(on, was);
    }
    memset(&g, 0, sizeof g);
}

/* ---- one picture ---- */

static float linear(uint32_t byte) { const float c = (float)(byte & 255) / 255; return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); }

/* The console fades by darkening its palette. Sky and light have to follow. */
static float fade_of(const RcrHdScene *s)
{
    static int area = -1;
    static float most;
    float sum = 0;
    for (int i = 0; i < 16; ++i) sum += linear(s->color[i] >> 16) + linear(s->color[i] >> 8) + linear(s->color[i]);
    if (area != s->area) { area = s->area; most = 0; }
    if (sum > most) most = sum;
    const float f = most > 0 ? sum / most : 1;
    return f > 0.9f ? 1 : f;
}

/* A rounded body from a flat figure: each row is taken as a slice of something round. */
static void shape(const RcrHdActor *a, uint8_t out[HD_CELL_H][HD_CELL_W][4], int reach[4])
{
    int top[HD_CELL_W], bottom[HD_CELL_W];
    reach[0] = HD_CELL_W; reach[1] = HD_CELL_H; reach[2] = reach[3] = -1;
    for (int x = 0; x < HD_CELL_W; ++x) {
        top[x] = HD_CELL_H; bottom[x] = -1;
        for (int y = 0; y < HD_CELL_H; ++y)
            if (a->pixel[y][x]) {
                if (y < top[x]) top[x] = y;
                bottom[x] = y;
                if (x < reach[0]) reach[0] = x;
                if (x > reach[2]) reach[2] = x;
                if (y < reach[1]) reach[1] = y;
                if (y > reach[3]) reach[3] = y;
            }
    }
    for (int y = 0; y < HD_CELL_H; ++y) {
        int from = 0, to = -1;
        for (int x = 0; x < HD_CELL_W; ++x) {
            float n[3] = { 0, 0, -1 };
            if (a->pixel[y][x]) {
                if (x > to) {
                    for (from = to = x; to + 1 < HD_CELL_W && (a->pixel[y][to + 1] || (to + 2 < HD_CELL_W && a->pixel[y][to + 2])); ++to) { }
                }
                n[0] = (((float)(x - from) + 0.5f) / (float)(to - from + 1) * 2 - 1) * 0.80f;
                n[1] = -(((float)(y - top[x]) + 0.5f) / (float)(bottom[x] - top[x] + 1) * 2 - 1) * 0.40f;
                n[2] = -sqrtf(1 - n[0] * n[0] - n[1] * n[1]);
            }
            for (int k = 0; k < 3; ++k) out[y][x][k] = (uint8_t)((n[k] * 0.5f + 0.5f) * 255 + 0.5f);
            out[y][x][3] = 255;
        }
    }
}

static void cross(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0];
    const float l = sqrtf(o[0] * o[0] + o[1] * o[1] + o[2] * o[2]);
    for (int i = 0; i < 3; ++i) o[i] /= l;
}
/* The part of the street that can be seen, looked at from the sun. It moves in whole dots of the shadow map, so shadows hold still. */
static void sun_view(const RcrHdScene *s, const float sun[3], int size, float m[16], float *units)
{
    static const float UP[3] = { 0, 1, 0 };
    float r[3], u[3];
    cross(UP, sun, r);
    cross(sun, r, u);
    const float lo[3] = { -150, -6, -60 }, hi[3] = { (float)s->width + 150, 190, 250 };
    float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f };
    for (int i = 0; i < 8; ++i) {
        const float p[3] = { i & 1 ? hi[0] : lo[0], i & 2 ? hi[1] : lo[1], i & 4 ? hi[2] : lo[2] };
        const float q[3] = { r[0] * p[0] + r[1] * p[1] + r[2] * p[2], u[0] * p[0] + u[1] * p[1] + u[2] * p[2], -(sun[0] * p[0] + sun[1] * p[1] + sun[2] * p[2]) };
        for (int k = 0; k < 3; ++k) { if (q[k] < low[k]) low[k] = q[k]; if (q[k] > high[k]) high[k] = q[k]; }
    }
    const float move[3] = { r[0] * s->left, u[0] * s->left, -sun[0] * s->left };
    memset(m, 0, 16 * sizeof *m);
    const float *axis[3] = { r, u, sun };
    for (int k = 0; k < 3; ++k) {
        const float wide = high[k] - low[k], step = wide / (float)size, from = low[k] + floorf(move[k] / step) * step, sign = k == 2 ? -1.0f : 1.0f;
        for (int i = 0; i < 3; ++i) m[i * 4 + k] = sign * axis[k][i] * 2 / wide;
        m[12 + k] = -1 - 2 * from / wide;
    }
    m[15] = 1;
    *units = (high[0] - low[0]) / (float)size;
}

static struct { float sun[3], matrix[16], units, view[4], fade, person[HD_ACTORS][4]; int reach[HD_ACTORS][4]; const Level *level; } f;

static void common_light(void)
{
    const float k = f.fade;
    const Light *l = &s_light;
    const float sun[3] = { l->sun_color[0], l->sun_color[1], l->sun_color[2] }, fog[3] = { l->fog_color[0] * k, l->fog_color[1] * k, l->fog_color[2] * k };
    set3("sun_dir", f.sun);
    set3("sun_color", sun);
    set3("sky_color", l->sky_color);
    set3("bounce_color", l->bounce);
    set3("fog_color", fog);
    set4("fog", l->fog[0], l->fog[1], l->fog[2], l->wet);
    g.UniformMatrix4fv(at("sun_matrix"), 1, GL_FALSE, f.matrix);
    texture(7, "shadow_map", g.shadow_map);
    set4("shadow", 1.0f / (float)f.level->shadow, l->shadow_soft / f.units, (float)f.level->taps, l->shadow);
    float where[HD_LAMPS][4], color[HD_LAMPS][3];
    const int n = l->lamps > 0 ? s_place.lamps : 0;
    for (int i = 0; i < n; ++i) {
        const HdLamp *a = &s_place.lamp[i];
        where[i][0] = a->x; where[i][1] = a->h; where[i][2] = a->z; where[i][3] = a->reach;
        color[i][0] = a->r * l->lamps; color[i][1] = a->g * l->lamps; color[i][2] = a->b * l->lamps;
    }
    if (n) { g.Uniform4fv(at("lamp"), n, where[0]); g.Uniform3fv(at("lamp_color"), n, color[0]); }
    seti("lamps", n);
    set1("shade", s_level == HD_LOW ? 0 : l->shade);
}
static void common_view(void) { g.Uniform4fv(at("view"), 1, f.view); }

static void draw_street(int program, int pass)
{
    use(program);
    common_view();
    seti("pass", pass);
    float a[HD_MATERIALS][4], b[HD_MATERIALS][4];
    for (int i = 0; i < HD_MATERIALS; ++i) {
        const HdMaterial *m = &s_place.material[i < s_place.materials ? i : 0];
        a[i][0] = m->grain; a[i][1] = m->grain_size > 0 ? m->grain_size : 1; a[i][2] = m->bevel; a[i][3] = m->gloss;
        b[i][0] = m->pattern; b[i][1] = m->glow; b[i][2] = s_set.air ? m->sway : 0; b[i][3] = m->soft;
    }
    g.Uniform4fv(at("material_b"), HD_MATERIALS, b[0]);
    if (program == P_SHADOW) {
        g.UniformMatrix4fv(at("sun_matrix"), 1, GL_FALSE, f.matrix);
    } else {
        common_light();
        g.Uniform4fv(at("material_a"), HD_MATERIALS, a[0]);
        float color[16][3];
        for (int i = 0; i < 16; ++i) for (int k = 0; k < 3; ++k) color[i][k] = linear(s_scene.color[i] >> (16 - 8 * k));
        g.Uniform3fv(at("palette"), 16, color[0]);
        g.Uniform4fv(at("person"), HD_ACTORS, f.person[0]);
        texture(0, "canvas", g.canvas);
        texture(1, "reflection", g.mirror.texture);
        const bool mirrored = pass == 0 && f.level->mirror && s_light.wet > 0;
        set2("reflection_size", mirrored ? (float)g.w : 0, (float)g.h);
        set1("glow_scale", s_light.glass);
        set1("windows", s_light.windows);
        set1("road", s_place.road);
        seti("show", pass ? 0 : s_show);
    }
    g.BindVertexArray(g.scene_array);
    g.DrawElements(GL_TRIANGLES, s_place.indices, GL_UNSIGNED_INT, NULL);
}
static void draw_people(int pass)
{
    use(P_PERSON);
    common_view();
    common_light();
    seti("pass", pass);
    set1("rim", s_light.rim);
    seti("show", pass ? 0 : s_show);
    texture(0, "cells", g.cells);
    texture(1, "shapes", g.shapes);
    g.BindVertexArray(g.empty);
    for (int i = 0; i < s_scene.actors; ++i) {             /* back to front, in the game's own order */
        const RcrHdActor *a = &s_scene.actor[i];
        const int *r = f.reach[i];
        if (r[2] < 0) continue;
        set4("where", a->x, a->h, a->z, (float)i);
        set4("reach", (float)(r[0] - 1 - HD_FOOT_X), (float)(HD_FOOT_Y - r[3] - 2), (float)(r[2] + 2 - HD_FOOT_X), (float)(HD_FOOT_Y - r[1] + 1));
        g.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
}
static void draw_sky(int pass)
{
    use(P_SKY);
    common_view();
    seti("pass", pass);
    const Light *l = &s_light;
    float c[4][3];
    const float shown = s_place.described ? f.fade : 0;    /* elsewhere the console's own painted sky is used, and nothing is beside the street */
    for (int i = 0; i < 3; ++i) { c[0][i] = l->sky_top[i] * shown; c[1][i] = l->sky_low[i] * shown; c[2][i] = l->sun_color[i] * shown; c[3][i] = l->cloud_color[i] * shown; }
    const int own = l->own_sky > 0 && s_place.described ? s_place.skies : 0;
    float line[HD_SKY][3];
    for (int i = 0; i < own; ++i) for (int k = 0; k < 3; ++k) line[i][k] = linear(s_scene.color[s_place.sky[i]] >> (16 - 8 * k));
    if (own) g.Uniform3fv(at("own"), own, line[0]);
    seti("owns", own);
    set3("sky_top", c[0]); set3("sky_low", c[1]); set3("sun_color", c[2]); set3("cloud_color", c[3]);
    set3("sun_dir", f.sun);
    set4("sky", l->clouds, l->stars * shown, 72, l->glow);
    g.BindVertexArray(g.empty);
    g.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}
static void screen(const Target *to) { g.BindFramebuffer(GL_FRAMEBUFFER, to->frame); g.Viewport(0, 0, to->w, to->h); g.DrawArrays(GL_TRIANGLE_STRIP, 0, 4); }

static void upload(void)
{
    static unsigned quiet;
    if (s_reload || g.area != s_scene.area || g.room_revision != s_scene.room_revision) {
        const Uint64 since = SDL_GetPerformanceCounter();
        hd_place_build(&s_place, &s_scene, s_package);
        read_light(s_set.light[0] ? s_set.light : s_place.light);
        g.area = s_scene.area;
        g.room_revision = s_scene.room_revision;
        g.BindVertexArray(g.scene_array);
        g.BindBuffer(GL_ARRAY_BUFFER, g.scene_vertex);
        g.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)s_place.vertices * (GLsizeiptr)sizeof(HdVertex), s_place.vertex, GL_DYNAMIC_DRAW);
        g.BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)s_place.indices * 4, s_place.index, GL_DYNAMIC_DRAW);
        g.BindTexture(GL_TEXTURE_2D, g.canvas);
        g.TexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, HD_CANVAS_W, HD_LINES, GL_RG_INTEGER, GL_UNSIGNED_BYTE, s_place.canvas);
        s_reload = false;
        if (getenv("RCR_VERBOSE")) printf("[HD] place %02X: %d corners, %d triangles, %.1f ms%s\n", s_place.area, s_place.vertices, s_place.indices / 3,
                                            (double)(SDL_GetPerformanceCounter() - since) * 1000 / (double)SDL_GetPerformanceFrequency(), s_place.described ? "" : ", no description");
    }
    if (s_set.live && ++quiet % 45 == 0) { s_reload = true; load_programs(); }
    static uint8_t normals[HD_CELL_H][HD_CELL_W][4];
    for (int i = 0; i < s_scene.actors; ++i) {
        shape(&s_scene.actor[i], normals, f.reach[i]);
        g.BindTexture(GL_TEXTURE_2D, g.cells);
        g.TexSubImage2D(GL_TEXTURE_2D, 0, i * HD_CELL_W, 0, HD_CELL_W, HD_CELL_H, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, s_scene.actor[i].pixel);
        g.BindTexture(GL_TEXTURE_2D, g.shapes);
        g.TexSubImage2D(GL_TEXTURE_2D, 0, i * HD_CELL_W, 0, HD_CELL_W, HD_CELL_H, GL_RGBA, GL_UNSIGNED_BYTE, normals);
    }
    g.BindTexture(GL_TEXTURE_2D, g.over);
    g.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, s_scene.width, HD_LINES, 0, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, s_scene.over);
}

static void paint(int left, int below, int aw, int ah, int ow, int oh)
{
    const Level *v = f.level = &LEVEL[s_level];
    upload();
    const Light *l = &s_light;
    const float turn = l->sun[0] * 3.14159265f / 180, high = l->sun[1] * 3.14159265f / 180;
    f.sun[0] = sinf(turn) * cosf(high); f.sun[1] = sinf(high); f.sun[2] = -cosf(turn) * cosf(high);
    sun_view(&s_scene, f.sun, v->shadow, f.matrix, &f.units);
    f.fade = fade_of(&s_scene);
    f.view[0] = s_scene.left; f.view[1] = (float)s_scene.width; f.view[2] = s_set.depth; f.view[3] = (float)(SDL_GetTicks64() % 3600000) / 1000.0f;
    memset(f.person, 0, sizeof f.person);
    for (int i = 0; i < s_scene.actors; ++i) {
        const RcrHdActor *a = &s_scene.actor[i];
        if (a->type == 8 || f.reach[i][2] < 0) continue;   /* flashes and dust are not solid */
        const float floor = hd_place_floor(s_scene.area, a->x, a->z, a->h);
        f.person[i][0] = a->x; f.person[i][1] = a->h > floor ? a->h - floor : 0; f.person[i][2] = a->z; f.person[i][3] = 1;
    }
    int w = (int)((float)aw * v->scale + 0.5f), h = (int)((float)ah * v->scale + 0.5f);
    if (!size_targets(w, h, v)) { s_faults++; static bool said; if (!said) { said = true; fprintf(stderr, "[HD] this card refuses a picture buffer\n"); } }

    g.DepthMask(GL_TRUE);
    g.Enable(GL_DEPTH_TEST);
    g.DepthFunc(GL_LEQUAL);
    g.Disable(GL_BLEND);
    g.BindFramebuffer(GL_FRAMEBUFFER, g.shadow_frame);
    g.Viewport(0, 0, v->shadow, v->shadow);
    g.Clear(GL_DEPTH_BUFFER_BIT);
    g.Enable(GL_POLYGON_OFFSET_FILL);
    g.PolygonOffset(1.5f, 3.0f);
    texture(7, NULL, 0);
    texture(9, NULL, g.noise);
    texture(10, NULL, g.clouds);
    draw_street(P_SHADOW, 1);
    draw_people(1);
    g.Disable(GL_POLYGON_OFFSET_FILL);

    g.ClearColor(0, 0, 0, 0);
    for (int pass = v->mirror && l->wet > 0 ? 2 : 0; pass >= 0; pass -= 2) {       /* first what the wet ground shows */
        g.BindFramebuffer(GL_FRAMEBUFFER, pass == 2 ? g.mirror.frame : v->samples ? g.many_frame : g.scene.frame);
        g.Viewport(0, 0, pass == 2 ? g.mirror.w : w, pass == 2 ? g.mirror.h : h);
        g.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        const bool bars = !pass && !s_set.fill;            /* the scenery ends where the console's does; people may reach over */
        const int bar_low = h * (HD_LINES - HD_ROOM_TOP - HD_ROOM_H) / HD_LINES, bar_high = h * (HD_LINES - HD_ROOM_TOP) / HD_LINES;
        if (bars) { g.Scissor(0, bar_low, w, bar_high - bar_low); g.Enable(GL_SCISSOR_TEST); }
        g.Disable(GL_DEPTH_TEST);
        draw_sky(pass);
        g.Enable(GL_DEPTH_TEST);
        if (s_show == 6 && !pass) g.PolygonMode(GL_FRONT_AND_BACK, GL_LINE);
        draw_street(P_SCENE, pass);
        g.PolygonMode(GL_FRONT_AND_BACK, GL_FILL);
        g.Disable(GL_SCISSOR_TEST);
        g.Enable(GL_BLEND);
        g.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        g.DepthFunc(pass == 2 ? GL_LEQUAL : GL_ALWAYS);    /* the console never hides people behind the street on its own account */
        draw_people(pass);
        g.DepthFunc(GL_LEQUAL);
        const float drops = s_level == HD_LOW ? 220 : 520;
        if (!pass && s_set.air && l->motes + l->leaves + l->rain > 0) {
            g.DepthMask(GL_FALSE);
            if (bars) g.Enable(GL_SCISSOR_TEST);
            use(P_MOTES);
            common_view();
            common_light();
            static const float LEAF[3] = { 0.62f, 0.34f, 0.07f };
            set3("leaf_color", LEAF);
            set1("leaves", l->leaves);
            set1("drops", l->rain * drops);
            g.BindVertexArray(g.empty);
            g.DrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)(l->motes + l->leaves + l->rain * drops));
            g.Disable(GL_SCISSOR_TEST);
            g.DepthMask(GL_TRUE);
        }
        g.Disable(GL_BLEND);
    }
    if (v->samples) {
        g.BindFramebuffer(GL_READ_FRAMEBUFFER, g.many_frame);
        g.BindFramebuffer(GL_DRAW_FRAMEBUFFER, g.scene.frame);
        static const GLenum TWO[2] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1 }, FIRST[2] = { GL_COLOR_ATTACHMENT0, GL_NONE }, SECOND[2] = { GL_NONE, GL_COLOR_ATTACHMENT1 };
        g.ReadBuffer(GL_COLOR_ATTACHMENT0);
        g.DrawBuffers(2, FIRST);
        g.BlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
        g.ReadBuffer(GL_COLOR_ATTACHMENT1);
        g.DrawBuffers(2, SECOND);
        g.BlitFramebuffer(0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        g.DrawBuffers(2, TWO);
        g.ReadBuffer(GL_COLOR_ATTACHMENT0);
    }

    g.Disable(GL_DEPTH_TEST);
    g.BindVertexArray(g.empty);
    if (v->occlusion) {
        use(P_OCCLUSION);
        common_view();
        texture(0, "depth_map", g.depth);
        texture(1, "normals", g.surface);
        seti("samples", v->occlusion);
        screen(&g.occlusion);
    }
    const bool air = v->air && s_set.air && l->air > 0;
    if (air) {
        use(P_AIR);
        common_view();
        common_light();
        texture(0, "depth_map", g.depth);
        seti("samples", v->air);
        set1("amount", 1);
        screen(&g.air);
    }
    use(P_SHRINK);                                         /* [0] is also the soft copy for the miniature blur */
    for (int i = 0; i < GLOWS; ++i) {
        const Target *from = i ? &g.glow[i - 1] : &g.scene;
        texture(0, "source", from->texture);
        set2("texel", 1.0f / (float)from->w, 1.0f / (float)from->h);
        set2("knee", i == 2 ? 0.75f : 0, 0.6f);
        screen(&g.glow[i]);
    }
    use(P_GROW);
    g.Enable(GL_BLEND);
    g.BlendFunc(GL_ONE, GL_ONE);
    for (int i = GLOWS - 1; i > 2; --i) {
        texture(0, "source", g.glow[i].texture);
        set2("texel", 1.0f / (float)g.glow[i].w, 1.0f / (float)g.glow[i].h);
        set1("weight", 0.9f);
        screen(&g.glow[i - 1]);
    }
    g.Disable(GL_BLEND);

    g.BindFramebuffer(GL_FRAMEBUFFER, 0);
    g.Viewport(0, 0, ow, oh);
    g.Clear(GL_COLOR_BUFFER_BIT);
    g.Viewport(left, below, aw, ah);
    use(P_FINISH);
    common_view();
    texture(0, "picture", g.scene.texture);
    texture(1, "depth_map", g.depth);
    texture(2, "occlusion", g.occlusion.texture);
    texture(3, "air", g.air.texture);
    texture(4, "bloom", g.glow[2].texture);
    texture(5, "soft", g.glow[1].texture);
    texture(6, "over", g.over);
    texture(8, "normals", g.surface);
    const float sun[3] = { l->sun_color[0] * f.fade, l->sun_color[1] * f.fade, l->sun_color[2] * f.fade };
    set3("sun_color", sun);
    set3("tint", l->tint);
    set4("amount", v->occlusion ? 1 : 0, air ? l->air : 0, s_set.bloom ? l->bloom : 0, s_set.blur ? 1 : 0);
    set4("grade", l->exposure, l->saturation, l->contrast, l->vignette);
    static float dark;                                     /* comes and goes with the words */
    dark += ((s_scene.message ? 0.80f : 0.0f) - dark) * 0.2f;
    set2("dark", s_set.fill ? 0.62f : 0, s_set.fill ? dark : 0);
    set2("field", s_set.fill ? 0 : HD_ROOM_TOP, s_set.fill ? HD_LINES : HD_ROOM_TOP + HD_ROOM_H);
    seti("show", s_show);
    g.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

bool rcr_hd_draw(void *win, void *renderer, int width, int height)
{
    SDL_Renderer *ren = renderer;
    if (!rcr_hd_wanted() || !s_scene.street || s_scene.width != width || height != HD_LINES || g.failed) return false;
    SDL_GLContext before = SDL_GL_GetCurrentContext();
    if (!before || SDL_GetRenderTarget(ren) || SDL_RenderFlush(ren)) return false;
    int ow = 0, oh = 0;
    if (SDL_GetRendererOutputSize(ren, &ow, &oh) || ow < 16 || oh < 16) return false;
    bool ok = start(win);
    if (ok) {
        const double shape_ = (double)width / height;
        int aw = (int)(oh * shape_ + 0.5), ah = oh;
        if (aw > ow) { aw = ow; ah = (int)(ow / shape_ + 0.5); }
        if (ow - aw < oh / 60) aw = ow;                    /* no bars thinner than a few dots */
        if (oh - ah < oh / 60) ah = oh;
        const int q = (int)(g.frames % TIMES);
        if (g.frames >= TIMES) {
            GLuint done = 0, ns = 0;
            g.GetQueryObjectuiv(g.query[q], GL_QUERY_RESULT_AVAILABLE, &done);
            if (done) { g.GetQueryObjectuiv(g.query[q], GL_QUERY_RESULT, &ns); g.gpu_ms += ((float)ns / 1e6f - g.gpu_ms) * 0.05f; }
            /* Automatic quality only ever goes down, and waits after each step, so it never hunts back and forth. */
            g.waited = s_set.quality == HD_AUTO && s_level > HD_LOW && g.gpu_ms > 11.5f ? g.waited + 1 : 0;
            if (g.waited > 90) { s_level--; g.waited = -120; g.gpu_ms = 0; }
        }
        g.BeginQuery(GL_TIME_ELAPSED, g.query[q]);
        paint((ow - aw) / 2, (oh - ah) / 2, aw, ah, ow, oh);
        g.EndQuery(GL_TIME_ELAPSED);
        g.frames++;
        const GLenum error = g.GetError();
        static int said;
        if (error) s_faults++;
        if (error && said++ < 5) fprintf(stderr, "[HD] OpenGL error %04X\n", error);
    }
    SDL_GL_MakeCurrent(win, before);
    return ok;
}
float rcr_hd_gpu_ms(void) { return g.gpu_ms; }
#else
bool  rcr_hd_draw(void *w, void *r, int a, int b) { (void)w; (void)r; (void)a; (void)b; return false; }
void  rcr_hd_lost(bool gone) { (void)gone; }
float rcr_hd_gpu_ms(void) { return 0; }
#endif

int rcr_hd_view(void) { return s_show; }
unsigned rcr_hd_faults(void) { return s_faults; }
const char *rcr_hd_note(void)
{
    static char line[80];
    static const char *const LEVELS[] = { "LOW", "MEDIUM", "HIGH", "ULTRA" }, *const VIEWS[] = { "", "DEPTH", "NORMALS", "LIGHT", "OCCLUSION", "LAYERS", "WIREFRAME" };
    if (!s_set.live) return NULL;
    const int tenths = (int)(rcr_hd_gpu_ms() * 10 + 0.5f);
    snprintf(line, sizeof line, "GPU %d.%d MS  %s  %s", tenths / 10, tenths % 10, LEVELS[s_level], VIEWS[s_show]);
    return line;
}

bool rcr_hd_option(const char *name, const char *value)
{
    if (!strcmp(name, "--rcr-hd-view")) { s_show = s_show_first = atoi(value); return true; }
    return false;
}
void rcr_hd_look_back(void) { if (s_on) { s_look_back = !s_look_back; s_scene.street = false; } }
void rcr_hd_next_view(void) { if (rcr_hd_wanted() && s_set.live) s_show = (s_show + 1) % 7; }
