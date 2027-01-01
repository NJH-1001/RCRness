/*
 * rcr_crt.c - MiSTer FPGA display presets as a mod.
 *
 * Reads MiSTer's own files, unchanged, from the mod package:
 *   presets/<name>.ini   hfilter= vfilter= gamma= mask= maskmode=
 *   filters/ gamma/ masks/   the files those lines name (by file name)
 * and does to the picture what the MiSTer hardware does, in the same order:
 *   1. gamma: a 256-entry table on the console's 8-bit colours (sys/gamma_corr.sv)
 *   2. horizontal, then vertical 4-tap polyphase scaling (sys/ascal.vhd). A
 *      coefficient of 256 is 1.0; an 8-bit file counts double (video.cpp).
 *      An adaptive filter has a dark and a bright set; each output pixel mixes
 *      them by the brightest channel of the nearest source line, so bright
 *      scanlines bloom wider than dark ones.
 *   3. the shadow mask at output resolution (sys/shadowmask.sv): every
 *      channel times 1 + on/16 or off/16. A mask file holds one pattern per
 *      output height ("Resolution=1080"); the largest that fits is used.
 */
#include "rcr_crt.h"

#include "mod_runtime.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { PHASES = 256, MASK_MAX = 16, MASK_SETS = 8 };
typedef struct { int min_height, w, h; float mul[MASK_MAX * MASK_MAX][3]; } MaskSet;
static struct {
    bool on, adaptive, has_mask;
    int aspect, mask_scale;
    float horizontal[PHASES][4], vertical[2][PHASES][4];
    uint8_t gamma[256][3];
    MaskSet mask[MASK_SETS];
    int masks;
    unsigned revision;
} s;

bool rcr_crt_active(void) { return s.on; }

/* ---- MiSTer's files ---- */

static char *read_text(const char *package, const char *folder, const char *name)
{
    const char *base = name;
    for (const char *p = name; *p; ++p) if (*p == '/' || *p == '\\') base = p + 1;
    char path[300];
    snprintf(path, sizeof path, "%s/%s", folder, base);
    uint8_t *data = NULL;
    uint32_t size = 0;
    if (!nes_mod_read_package_file(package, path, &data, &size)) {
        fprintf(stderr, "[CRT] %s: %s\n", path, nes_mod_runtime_last_error_c());
        return NULL;
    }
    char *text = malloc((size_t)size + 1);
    if (text) { memcpy(text, data, size); text[size] = 0; }
    nes_mod_runtime_free_blob_c(data);
    return text;
}

/* Next line without its end, comment lines and blanks skipped as MiSTer's reader does. */
static char *next_line(char **at)
{
    while (*at && **at) {
        char *line = *at, *end = strpbrk(line, "\r\n");
        if (end) { *end = 0; *at = end + 1; } else *at = line + strlen(line);
        while (*line == ' ' || *line == '\t') ++line;
        size_t n = strlen(line);
        while (n && isspace((unsigned char)line[n - 1])) line[--n] = 0;
        if (*line && *line != '#') return line;
    }
    return NULL;
}
static bool same(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return false;
    return !*a && !*b;
}
static bool starts(const char *a, const char *prefix, const char **rest)
{
    while (*prefix) if (tolower((unsigned char)*a++) != *prefix++) return false;
    *rest = a;
    return true;
}

static bool load_filter(char *text, float sets[2][PHASES][4], bool *adaptive)
{
    static int raw[PHASES * 2][4];
    int count = 0, scale = 2;
    *adaptive = false;
    for (char *at = text, *line; (line = next_line(&at));) {
        if (!count && same(line, "adaptive")) { *adaptive = true; continue; }
        if (!count && same(line, "10bit")) { scale = 1; continue; }
        int t[4];
        if (sscanf(line, "%d,%d,%d,%d", &t[0], &t[1], &t[2], &t[3]) != 4) continue;
        if (count >= PHASES * 2) return false;
        for (int k = 0; k < 4; ++k) raw[count][k] = t[k] * scale;
        count++;
    }
    int each = *adaptive ? count / 2 : count == 32 ? 16 : count;   /* 32: the old format, horizontal half first */
    if (each < 1 || PHASES % each) return false;
    for (int set = 0; set < 2; ++set)
        for (int p = 0; p < PHASES; ++p) {
            const int *from = raw[(set && *adaptive ? each : 0) + p / (PHASES / each)];
            for (int k = 0; k < 4; ++k) sets[set][p][k] = (float)from[k] / 256.0f;
        }
    return true;
}

static bool load_gamma(char *text)
{
    int i = 0;
    for (char *at = text, *line; i < 256 && (line = next_line(&at));) {
        int a, b, c, n = sscanf(line, "%d,%d,%d", &a, &b, &c);
        if (n == 1) b = c = a;
        else if (n != 3) continue;
        s.gamma[i][0] = (uint8_t)a; s.gamma[i][1] = (uint8_t)b; s.gamma[i][2] = (uint8_t)c;
        i++;
    }
    return i == 256;
}

static bool load_mask(char *text)
{
    int height = 0, y = 0;
    bool v2 = false;
    MaskSet *m = NULL;
    s.masks = 0;
    for (char *at = text, *line; (line = next_line(&at));) {
        const char *rest;
        if (starts(line, "resolution=", &rest)) { height = atoi(rest); m = NULL; v2 = false; continue; }
        if (!m) {
            if (same(line, "v2")) { v2 = true; continue; }
            int w, h;
            if (s.masks >= MASK_SETS || sscanf(line, "%d,%d", &w, &h) != 2 || w < 1 || h < 1 || w > MASK_MAX || h > MASK_MAX)
                return false;
            m = &s.mask[s.masks++];
            m->min_height = height; m->w = w; m->h = h;
            y = 0;
            continue;
        }
        if (y >= m->h) continue;
        char *p = line;
        for (int x = 0; x < m->w; ++x) {
            char *end;
            unsigned v = (unsigned)strtoul(p, &end, 16);
            if (end == p) return false;
            p = end;
            while (*p == ',' || *p == ' ') ++p;
            v = v2 ? v & 0x7FF : (v & 7) << 8 | 0x2A;
            for (int c = 0; c < 3; ++c)
                m->mul[y * m->w + x][c] = v & (0x400u >> c) ? 1.0f + (float)(v >> 4 & 15) / 16.0f : (float)(v & 15) / 16.0f;
        }
        y++;
    }
    return s.masks > 0 && y == s.mask[s.masks - 1].h;
}

bool rcr_crt_select(const char *package, const char *ini, int aspect, bool mask)
{
    s.on = false;
    s.revision++;
    if (!package || !ini) return true;
    char *text = read_text(package, "presets", ini), name[4][200] = { "", "", "", "" };
    if (!text) return false;
    int mode = 1;
    for (char *at = text, *line; (line = next_line(&at));) {
        const char *v;
        if (starts(line, "hfilter=", &v)) snprintf(name[0], sizeof name[0], "%s", v);
        else if (starts(line, "vfilter=", &v)) snprintf(name[1], sizeof name[1], "%s", v);
        else if (starts(line, "gamma=", &v)) snprintf(name[2], sizeof name[2], "%s", v);
        else if (starts(line, "mask=", &v)) snprintf(name[3], sizeof name[3], "%s", v);
        else if (starts(line, "maskmode=", &v)) mode = same(v, "off") || same(v, "none") ? 0 : v[0] == '2' ? 2 : 1;
    }
    free(text);

    static float sets[2][PHASES][4];
    bool ok = false, adaptive;
    if ((text = read_text(package, "filters", name[0]))) {
        ok = load_filter(text, sets, &adaptive);
        memcpy(s.horizontal, sets[0], sizeof s.horizontal);
        free(text);
    }
    if (ok && !same(name[1], "same")) {
        ok = (text = read_text(package, "filters", name[1])) != NULL && load_filter(text, sets, &adaptive);
        free(text);
    }
    if (ok) { memcpy(s.vertical, sets, sizeof s.vertical); s.adaptive = adaptive; }
    for (int i = 0; i < 256; ++i) s.gamma[i][0] = s.gamma[i][1] = s.gamma[i][2] = (uint8_t)i;
    if (ok && name[2][0] && !same(name[2], "off") && !same(name[2], "none")) {
        ok = (text = read_text(package, "gamma", name[2])) != NULL && load_gamma(text);
        free(text);
    }
    s.has_mask = false;
    if (ok && mask && mode && name[3][0] && !same(name[3], "off") && !same(name[3], "none")) {
        ok = (text = read_text(package, "masks", name[3])) != NULL && load_mask(text);
        free(text);
        s.has_mask = ok;
        s.mask_scale = mode;
    }
    if (!ok) { fprintf(stderr, "[CRT] preset %s could not be read\n", ini); return false; }
    s.aspect = aspect;
    s.on = true;
    printf("[CRT] %s: %s vertical filter, %d mask pattern%s\n", ini, s.adaptive ? "adaptive" : "plain", s.has_mask ? s.masks : 0,
           s.has_mask && s.masks == 1 ? "" : "s");
    return true;
}

static const MaskSet *mask_for(int height)
{
    const MaskSet *best = NULL;
    if (s.has_mask)
        for (int i = 0; i < s.masks; ++i) if (height >= s.mask[i].min_height) best = &s.mask[i];
    return best;
}

/* ---- the reference, in C ---- */

static float clamp01(float v) { return v < 0 ? 0 : v > 1 ? 1 : v; }
void rcr_crt_reference(const uint32_t *argb, int w, int h, uint32_t *out, int ow, int oh)
{
    const MaskSet *m = mask_for(oh);
    for (int oy = 0; oy < oh; ++oy) for (int ox = 0; ox < ow; ++ox) {
        const float px = ((float)ox + 0.5f) * (float)w / (float)ow - 0.5f, py = ((float)oy + 0.5f) * (float)h / (float)oh - 0.5f;
        const int ix = (int)floorf(px), iy = (int)floorf(py);
        int fx = (int)((px - (float)ix) * 256), fy = (int)((py - (float)iy) * 256);
        fx = fx > 255 ? 255 : fx; fy = fy > 255 ? 255 : fy;
        float row[4][3], lum = 0;
        for (int r = 0; r < 4; ++r) {
            int y = iy - 1 + r; y = y < 0 ? 0 : y >= h ? h - 1 : y;
            for (int c = 0; c < 3; ++c) {
                float v = 0;
                for (int k = 0; k < 4; ++k) {
                    int x = ix - 1 + k; x = x < 0 ? 0 : x >= w ? w - 1 : x;
                    v += s.horizontal[fx][k] * (float)s.gamma[argb[y * w + x] >> (16 - 8 * c) & 255][c] / 255.0f;
                }
                row[r][c] = clamp01(v);
            }
        }
        for (int c = 0; c < 3; ++c) if (row[fy < 128 ? 1 : 2][c] > lum) lum = row[fy < 128 ? 1 : 2][c];
        const float mix = s.adaptive ? lum * 255.0f / 256.0f : 0;
        uint32_t pixel = 0xFF;
        for (int c = 0; c < 3; ++c) {
            float v = 0;
            for (int r = 0; r < 4; ++r) v += (s.vertical[0][fy][r] * (1 - mix) + s.vertical[1][fy][r] * mix) * row[r][c];
            v = clamp01(v);
            if (m) v = clamp01(v * m->mul[(oy / s.mask_scale % m->h) * m->w + ox / s.mask_scale % m->w][c]);
            pixel = pixel << 8 | (uint32_t)(v * 255.0f + 0.5f);
        }
        out[oy * ow + ox] = pixel;
    }
}

/* ---- the GPU ---- */
#ifdef CYC_WITH_SDL
#include <SDL.h>
#include <SDL_opengl.h>

#define GL_FUNCTIONS(X) \
    X(const GLubyte *, GetString, (GLenum)) X(void, GetIntegerv, (GLenum, GLint *)) X(GLboolean, IsEnabled, (GLenum)) \
    X(void, Enable, (GLenum)) X(void, Disable, (GLenum)) X(void, ActiveTexture, (GLenum)) \
    X(void, BindTexture, (GLenum, GLuint)) X(void, GenTextures, (GLsizei, GLuint *)) \
    X(void, DeleteTextures, (GLsizei, const GLuint *)) X(void, TexParameteri, (GLenum, GLenum, GLint)) \
    X(void, PixelStorei, (GLenum, GLint)) \
    X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) X(GLuint, CreateShader, (GLenum)) \
    X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) X(void, CompileShader, (GLuint)) \
    X(void, GetShaderiv, (GLuint, GLenum, GLint *)) X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
    X(void, DeleteShader, (GLuint)) X(GLuint, CreateProgram, (void)) X(void, AttachShader, (GLuint, GLuint)) \
    X(void, LinkProgram, (GLuint)) X(void, GetProgramiv, (GLuint, GLenum, GLint *)) X(void, UseProgram, (GLuint)) \
    X(void, DeleteProgram, (GLuint)) X(GLint, GetUniformLocation, (GLuint, const GLchar *)) \
    X(void, Uniform1i, (GLint, GLint)) X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(void, Uniform3i, (GLint, GLint, GLint, GLint))
/* OpenGL 3.3, and what stands in for it with 2.1: all a Mac gives SDL's renderer */
#define GL_MODERN(X) \
    X(void, GenVertexArrays, (GLsizei, GLuint *)) X(void, BindVertexArray, (GLuint)) \
    X(void, DeleteVertexArrays, (GLsizei, const GLuint *)) X(void, BindSampler, (GLuint, GLuint)) \
    X(void, DrawArrays, (GLenum, GLint, GLsizei))
#define GL_OLD(X) X(void, Begin, (GLenum)) X(void, End, (void)) X(void, Vertex2f, (GLfloat, GLfloat))

static struct {
#define DECLARE(ret, name, args) ret (APIENTRY *name) args;
    GL_FUNCTIONS(DECLARE) GL_MODERN(DECLARE) GL_OLD(DECLARE)
#undef DECLARE
    SDL_GLContext context;
    GLuint program, vao, texture[4];             /* picture, horizontal, vertical, mask */
    GLint area, source, mask_size, adaptive;
    unsigned revision;
    const MaskSet *mask;
    bool ready, failed, old;
} g;

static const char VERTEX[] =
    "#version 330 core\n"
    "void main(){vec2 p=vec2(gl_VertexID&1,gl_VertexID>>1)*2.0-1.0;gl_Position=vec4(p,0,1);}\n";
static const char FRAGMENT[] =
    "#version 330 core\n"
    "uniform sampler2D picture,horizontal,vertical,mask;\n"
    "uniform vec4 area;\n"                       /* left, top (from above), width, height; window height in source.z */
    "uniform vec4 source;\n"
    "uniform ivec3 mask_size;\n"
    "uniform int adaptive;\n"
    "out vec4 color;\n"
    "void main(){\n"
    "  vec2 o=vec2(gl_FragCoord.x-area.x,source.z-gl_FragCoord.y-area.y);\n"
    "  vec2 p=o*source.xy/area.zw-0.5;\n"
    "  ivec2 at=ivec2(floor(p)),top=ivec2(source.xy)-1;\n"
    "  ivec2 f=min(ivec2(fract(p)*256.0),ivec2(255));\n"
    "  vec4 h=texelFetch(horizontal,ivec2(f.x,0),0);\n"
    "  vec3 row[4];\n"
    "  for(int r=0;r<4;r++){\n"
    "    vec3 v=vec3(0);\n"
    "    for(int k=0;k<4;k++)v+=h[k]*texelFetch(picture,clamp(at+ivec2(k-1,r-1),ivec2(0),top),0).rgb;\n"
    "    row[r]=clamp(v,0.0,1.0);\n"
    "  }\n"
    "  vec3 near=f.y<128?row[1]:row[2];\n"
    "  float bright=adaptive!=0?max(near.r,max(near.g,near.b))*255.0/256.0:0.0;\n"
    "  vec4 v=mix(texelFetch(vertical,ivec2(f.y,0),0),texelFetch(vertical,ivec2(f.y,1),0),bright);\n"
    "  vec3 c=clamp(v.x*row[0]+v.y*row[1]+v.z*row[2]+v.w*row[3],0.0,1.0);\n"
    "  if(mask_size.x>0)c*=texelFetch(mask,ivec2(o)/mask_size.z%mask_size.xy,0).rgb;\n"
    "  color=vec4(clamp(c,0.0,1.0),1);\n"
    "}\n";

/* The same for GLSL 1.20, which has no integer arithmetic and no texelFetch. */
static const char VERTEX_OLD[] = "#version 120\nvoid main(){gl_Position=gl_Vertex;}\n";
static const char FRAGMENT_OLD[] =
    "#version 120\n"
    "uniform sampler2D picture,horizontal,vertical,mask;\n"
    "uniform vec4 area;\n"
    "uniform vec4 source;\n"
    "uniform ivec3 mask_size;\n"
    "uniform int adaptive;\n"
    "void main(){\n"
    "  vec2 o=vec2(gl_FragCoord.x-area.x,source.z-gl_FragCoord.y-area.y);\n"
    "  vec2 p=o*source.xy/area.zw-0.5;\n"
    "  vec2 at=floor(p),f=min(floor(fract(p)*256.0),255.0);\n"
    "  vec4 h=texture2D(horizontal,vec2((f.x+0.5)/256.0,0.5));\n"
    "  vec3 row[4];\n"
    "  for(int r=0;r<4;r++){\n"
    "    vec3 v=vec3(0.0);\n"
    "    for(int k=0;k<4;k++)v+=h[k]*texture2D(picture,(clamp(at+vec2(float(k)-1.0,float(r)-1.0),vec2(0.0),source.xy-1.0)+0.5)/source.xy).rgb;\n"
    "    row[r]=clamp(v,0.0,1.0);\n"
    "  }\n"
    "  vec3 near=f.y<128.0?row[1]:row[2];\n"
    "  float bright=adaptive!=0?max(near.r,max(near.g,near.b))*255.0/256.0:0.0;\n"
    "  vec4 v=mix(texture2D(vertical,vec2((f.y+0.5)/256.0,0.25)),texture2D(vertical,vec2((f.y+0.5)/256.0,0.75)),bright);\n"
    "  vec3 c=clamp(v.x*row[0]+v.y*row[1]+v.z*row[2]+v.w*row[3],0.0,1.0);\n"
    "  if(mask_size.x>0){\n"
    "    vec2 size=vec2(float(mask_size.x),float(mask_size.y));\n"
    "    c*=texture2D(mask,(mod(floor(floor(o)/float(mask_size.z)),size)+0.5)/size).rgb;\n"
    "  }\n"
    "  gl_FragColor=vec4(clamp(c,0.0,1.0),1.0);\n"
    "}\n";

static GLuint compile(GLenum kind, const char *text)
{
    GLuint id = g.CreateShader(kind);
    g.ShaderSource(id, 1, &text, NULL);
    g.CompileShader(id);
    GLint ok = 0;
    g.GetShaderiv(id, GL_COMPILE_STATUS, &ok);
    if (ok) return id;
    char log[800] = "";
    g.GetShaderInfoLog(id, sizeof log, NULL, log);
    fprintf(stderr, "[CRT] shader: %s\n", log);
    g.DeleteShader(id);
    return 0;
}

static bool gl_ready(SDL_Renderer *ren)
{
    if (g.ready) return SDL_GL_GetCurrentContext() == g.context;
    if (g.failed) return false;
    g.failed = true;
    SDL_RendererInfo info;
    if (SDL_GetRendererInfo(ren, &info) || strcmp(info.name, "opengl") || !SDL_GL_GetCurrentContext()) {
        fprintf(stderr, "[CRT] needs the OpenGL renderer\n");
        return false;
    }
#define LOAD(ret, name, args) \
    if (!(g.name = (ret (APIENTRY *) args)SDL_GL_GetProcAddress("gl" #name))) { \
        fprintf(stderr, "[CRT] OpenGL lacks gl" #name "\n"); return false; }
    GL_FUNCTIONS(LOAD)
    int major = 0, minor = 0;
    const char *version = (const char *)g.GetString(GL_VERSION);
    if (!version || sscanf(version, "%d.%d", &major, &minor) != 2 || major * 10 + minor < 21) {
        fprintf(stderr, "[CRT] needs OpenGL 2.1, this is %s\n", version ? version : "unknown");
        return false;
    }
    g.old = major * 10 + minor < 33;
    if (g.old) { GL_OLD(LOAD) } else { GL_MODERN(LOAD) }
#undef LOAD
    GLuint v = compile(GL_VERTEX_SHADER, g.old ? VERTEX_OLD : VERTEX), f = compile(GL_FRAGMENT_SHADER, g.old ? FRAGMENT_OLD : FRAGMENT);
    GLint linked = 0;
    if (v && f) {
        g.program = g.CreateProgram();
        g.AttachShader(g.program, v);
        g.AttachShader(g.program, f);
        g.LinkProgram(g.program);
        g.GetProgramiv(g.program, GL_LINK_STATUS, &linked);
    }
    if (v) g.DeleteShader(v);
    if (f) g.DeleteShader(f);
    if (!linked) return false;
    g.area = g.GetUniformLocation(g.program, "area");
    g.source = g.GetUniformLocation(g.program, "source");
    g.mask_size = g.GetUniformLocation(g.program, "mask_size");
    g.adaptive = g.GetUniformLocation(g.program, "adaptive");
    if (!g.old) g.GenVertexArrays(1, &g.vao);
    g.GenTextures(4, g.texture);
    g.context = SDL_GL_GetCurrentContext();
    g.revision = s.revision - 1;
    g.failed = false;
    g.ready = true;
    printf("[CRT] OpenGL %s\n", version);
    return true;
}

static void upload(GLuint id, GLint format, int w, int h, GLenum layout, GLenum type, const void *data)
{
    g.BindTexture(GL_TEXTURE_2D, id);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    g.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    g.TexImage2D(GL_TEXTURE_2D, 0, format, w, h, 0, layout, type, data);
}

bool rcr_crt_draw(void *window, void *renderer, const uint32_t *argb, int w, int h)
{
    (void)window;
    SDL_Renderer *ren = renderer;
    if (!s.on || !argb || SDL_GetRenderTarget(ren) || SDL_RenderFlush(ren) || !gl_ready(ren)) return false;
    int ow = 0, oh = 0;
    if (SDL_GetRendererOutputSize(ren, &ow, &oh) || ow < 16 || oh < 16) return false;
    const double shape = s.aspect == RCR_ASPECT_TV ? 4.0 / 3.0 * w / 256 : s.aspect == RCR_ASPECT_PIXEL ? 8.0 / 7.0 * w / h : (double)w / h;
    int aw = (int)(oh * shape + 0.5), ah = oh;
    if (aw > ow) { aw = ow; ah = (int)(ow / shape + 0.5); }
    const int left = (ow - aw) / 2, above = (oh - ah) / 2;

    static uint32_t *shaded;
    static int shaded_size;
    if (shaded_size < w * h) {
        uint32_t *more = realloc(shaded, (size_t)(w * h) * 4);
        if (!more) return false;
        shaded = more;
        shaded_size = w * h;
    }
    for (int i = 0; i < w * h; ++i)
        shaded[i] = 0xFF000000u | (uint32_t)s.gamma[argb[i] >> 16 & 255][0] << 16 | (uint32_t)s.gamma[argb[i] >> 8 & 255][1] << 8 |
                    s.gamma[argb[i] & 255][2];

    /* SDL's renderer tracks its own state: put back everything changed here */
    GLint viewport[4], program, vao = 0, active, textures[4], samplers[4] = { 0 }, unpack, row;
    const GLboolean blend = g.IsEnabled(GL_BLEND), scissor = g.IsEnabled(GL_SCISSOR_TEST);
    g.GetIntegerv(GL_VIEWPORT, viewport);
    g.GetIntegerv(GL_CURRENT_PROGRAM, &program);
    if (!g.old) g.GetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    g.GetIntegerv(GL_ACTIVE_TEXTURE, &active);
    g.GetIntegerv(GL_UNPACK_ALIGNMENT, &unpack);
    g.GetIntegerv(GL_UNPACK_ROW_LENGTH, &row);
    for (int i = 0; i < 4; ++i) {
        g.ActiveTexture((GLenum)(GL_TEXTURE0 + i));
        g.GetIntegerv(GL_TEXTURE_BINDING_2D, &textures[i]);
        if (g.old) continue;
        g.GetIntegerv(GL_SAMPLER_BINDING, &samplers[i]);
        g.BindSampler((GLuint)i, 0);
    }
    g.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
    g.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);

    const MaskSet *mask = mask_for(ah);
    if (g.revision != s.revision || g.mask != mask) {
        g.ActiveTexture(GL_TEXTURE1);
        upload(g.texture[1], GL_RGBA32F, PHASES, 1, GL_RGBA, GL_FLOAT, s.horizontal);
        g.ActiveTexture(GL_TEXTURE2);
        upload(g.texture[2], GL_RGBA32F, PHASES, 2, GL_RGBA, GL_FLOAT, s.vertical);
        g.ActiveTexture(GL_TEXTURE3);
        static const float ONE[3] = { 1, 1, 1 };
        if (mask) upload(g.texture[3], GL_RGB32F, mask->w, mask->h, GL_RGB, GL_FLOAT, mask->mul);
        else upload(g.texture[3], GL_RGB32F, 1, 1, GL_RGB, GL_FLOAT, ONE);
        g.revision = s.revision;
        g.mask = mask;
    }
    g.ActiveTexture(GL_TEXTURE1); g.BindTexture(GL_TEXTURE_2D, g.texture[1]);
    g.ActiveTexture(GL_TEXTURE2); g.BindTexture(GL_TEXTURE_2D, g.texture[2]);
    g.ActiveTexture(GL_TEXTURE3); g.BindTexture(GL_TEXTURE_2D, g.texture[3]);
    g.ActiveTexture(GL_TEXTURE0);
    upload(g.texture[0], GL_RGBA8, w, h, GL_BGRA, GL_UNSIGNED_INT_8_8_8_8_REV, shaded);

    g.Disable(GL_BLEND);
    g.Disable(GL_SCISSOR_TEST);
    g.Viewport(left, oh - above - ah, aw, ah);
    g.UseProgram(g.program);
    if (!g.old) g.BindVertexArray(g.vao);
    static const char *const NAMES[4] = { "picture", "horizontal", "vertical", "mask" };
    for (int i = 0; i < 4; ++i) g.Uniform1i(g.GetUniformLocation(g.program, NAMES[i]), i);
    g.Uniform4f(g.area, (float)left, (float)above, (float)aw, (float)ah);
    g.Uniform4f(g.source, (float)w, (float)h, (float)oh, 0);
    g.Uniform3i(g.mask_size, mask ? mask->w : 0, mask ? mask->h : 0, s.mask_scale);
    g.Uniform1i(g.adaptive, s.adaptive);
    if (g.old) {
        g.Begin(GL_TRIANGLE_STRIP);
        g.Vertex2f(-1, -1); g.Vertex2f(1, -1); g.Vertex2f(-1, 1); g.Vertex2f(1, 1);
        g.End();
    } else {
        g.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }

    for (int i = 0; i < 4; ++i) {
        g.ActiveTexture((GLenum)(GL_TEXTURE0 + i));
        g.BindTexture(GL_TEXTURE_2D, (GLuint)textures[i]);
        if (!g.old) g.BindSampler((GLuint)i, (GLuint)samplers[i]);
    }
    g.ActiveTexture((GLenum)active);
    g.PixelStorei(GL_UNPACK_ALIGNMENT, unpack);
    g.PixelStorei(GL_UNPACK_ROW_LENGTH, row);
    if (blend) g.Enable(GL_BLEND);
    if (scissor) g.Enable(GL_SCISSOR_TEST);
    if (!g.old) g.BindVertexArray((GLuint)vao);
    g.UseProgram((GLuint)program);
    g.Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    return true;
}

void rcr_crt_lost(bool gone)
{
    if (g.ready && !gone && SDL_GL_GetCurrentContext() == g.context) {
        g.DeleteTextures(4, g.texture);
        if (!g.old) g.DeleteVertexArrays(1, &g.vao);
        g.DeleteProgram(g.program);
    }
    memset(&g, 0, sizeof g);
}
#else
bool rcr_crt_draw(void *w, void *r, const uint32_t *p, int a, int b) { (void)w; (void)r; (void)p; (void)a; (void)b; return false; }
void rcr_crt_lost(bool gone) { (void)gone; }
#endif
