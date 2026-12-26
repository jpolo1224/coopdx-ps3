// Draws coopdx materials with the RSX renderer next to the color the PC version gives, then reads
// the picture back and counts the differences. Left half: RSX. Right half: PC's answer.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/process.h>
#include "../game/ps3/rsx_video.h"
#include "../test/pc_reference.h"
#include "pc/gfx/gfx_rendering_api.h"
#include <PR/gbi.h>

SYS_PROCESS_PARAM(1001, 0x100000);

#define LOG "/dev_hdd0/game/CGFX00001/USRDIR/gfx_test.txt"
#define CELL 16
#define MAX_CELLS 1200

extern struct GfxRenderingAPI gfx_rsx_api;
static struct GfxRenderingAPI *R = &gfx_rsx_api;

// What gfx_pc.c and configfile.c normally provide.
Color gVertexColor = { 0xFF, 0x99, 0x33 };
int gShaderFlags[SHADER_FLAG_MAX];
float gShaderFlagValues[SHADER_FLAG_MAX];
unsigned int configFiltering = 2;

enum { T_MATERIAL, T_RANDOM, T_EFFECT, T_NOISE, T_STATE, T_KINDS };
static const char *kinds[] = { "game materials", "random materials", "effects", "noise (not scored)", "textures and state" };

struct Cell {
    int kind, id;
    struct ColorCombiner cc;
    bool three;
    int flags[SHADER_FLAG_MAX];
    float values[SHADER_FLAG_MAX];
    vec4 in[16];
    float want[3];
};
static struct Cell cells[MAX_CELLS];
static int num_cells, columns;
static uint32_t textures[2];
static struct ColorCombiner flat; // plain vertex color

static uint64_t mix_hash(int i) { return 0x9E3779B97F4A7C15ull * (i + 1); }
static float unit(float x) { return !(x > 0) ? 0 : x > 1 ? 1 : x; }

static void cell_place(int i, int *x, int *y) { *x = (i % columns) * CELL; *y = (i / columns) * CELL; } // from the top left

static struct ShaderProgram *use(struct ColorCombiner *cc) {
    struct ShaderProgram *p = R->lookup_shader(cc);
    if (p) R->load_shader(p); else p = R->create_and_load_new_shader(cc);
    return p;
}

// A rectangle in pixels from the top left. "in" holds the shader inputs by register, as in the Mac test.
static void quad(struct ColorCombiner *cc, const vec4 *in, float x0, float y0, float x1, float y1, float z, const float *uv) {
    struct CCFeatures f;
    float v[6 * 64];
    int n = 0;
    gfx_cc_get_features(cc, &f);
    static const int corner[6][2] = { {0,0}, {1,0}, {1,1}, {0,0}, {1,1}, {0,1} };
    for (int i = 0; i < 6; i++) {
        int cx = corner[i][0], cy = corner[i][1];
        v[n++] = (cx ? x1 : x0) / gRsxWidth * 2 - 1;
        v[n++] = 1 - (cy ? y1 : y0) / gRsxHeight * 2;
        v[n++] = z; v[n++] = 1;
        if (f.used_textures[0]) {
            v[n++] = uv ? uv[cx * 2] : in[RSX_IN_TC0].v[0];
            v[n++] = uv ? uv[cy * 2 + 1] : in[RSX_IN_TC0].v[1];
        }
        if (f.used_textures[1]) { v[n++] = in[RSX_IN_TC0].v[2]; v[n++] = in[RSX_IN_TC0].v[3]; }
        if (cc->cm.use_fog) for (int j = 0; j < 4; j++) v[n++] = in[RSX_IN_TC1].v[j];
        if (cc->cm.light_map) { v[n++] = in[RSX_IN_TC0].v[2]; v[n++] = in[RSX_IN_TC0].v[3]; }
        for (int k = 0; k < f.num_inputs; k++)
            for (int j = 0; j < (cc->cm.use_alpha ? 4 : 3); j++) v[n++] = in[k < 6 ? RSX_IN_TC2 + k : RSX_IN_COL0 + k - 6].v[j];
    }
    R->draw_triangles(v, n, 2);
}

static struct Cell *add(int kind, const struct ColorCombiner *cc) {
    struct Cell *c = &cells[num_cells];
    memset(c, 0, sizeof(*c));
    c->kind = kind; c->id = num_cells; c->cc = *cc;
    c->cc.hash = mix_hash(num_cells);
    c->cc.cm.world_geometry = false;
    if (kind != T_STATE && (cc->cm.use_dither && cc->cm.use_alpha)) c->kind = T_NOISE;
    for (int j = 0; j < 16; j++) if (cc->shader_commands[j] == SHADER_NOISE) c->kind = T_NOISE;
    for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++) c->in[i].v[j] = (rnd() & 255) / 255.0f;
    // the middle of a texel, up to three repeats away
    c->in[4].v[0] = ((int) (rnd() % 48) - 24 + 0.5f) / 8; c->in[4].v[1] = ((int) (rnd() % 48) - 24 + 0.5f) / 8;
    c->in[4].v[2] = ((int) (rnd() % 96) - 48 + 0.5f) / 16; c->in[4].v[3] = ((int) (rnd() % 24) - 12 + 0.5f) / 4;
    c->in[12] = (vec4) {{ 8, 8, 16, 4 }};
    c->in[13] = (vec4) {{ 1.0f, 0x99 / 255.0f, 0x33 / 255.0f, 0 }};
    int x, y;
    cell_place(num_cells++, &x, &y);
    c->in[0] = (vec4) {{ x + CELL / 2 + 0.5f, gRsxHeight - (y + CELL / 2) - 0.5f, 0, 1 }};
    return c;
}

static void expect(struct Cell *c) {
    struct RsxFpOptions o = { { c->three, c->three }, c->cc.cm.world_geometry ? c->flags : NULL, c->values };
    vec4 r = reference(&c->cc, &o, c->in);
    for (int j = 0; j < 3; j++) c->want[j] = unit(r.v[j]);
}

static void build_cells(void) {
    gfx_cc_precomp();
    for (int i = 0; i < ngame; i++) generate(&game[i]);
    for (int i = 0; i < ngame; i++) for (int t = 0; t < 2; t++) {
        struct Cell *c = add(T_MATERIAL, &game[i]);
        c->three = t;
        if (t) for (int j = 0; j < 4; j++) c->in[4].v[j] += 0.03f;
        expect(c);
    }
    for (int i = 0; i < 260; i++) {
        struct ColorCombiner cc; memset(&cc, 0, sizeof(cc));
        for (int j = 0; j < 16; j++) cc.cm.all_values[j] = rnd() % CC_ENUM_MAX;
        cc.cm.flags = rnd() & 0x3F;
        if (cc.cm.texture_edge) cc.cm.use_alpha = true;
        generate(&cc);
        bool invalid = false; // PC's shader for these does not compile, see fp_test.c
        if (!cc.cm.use_alpha && cc.cm.use_2cycle) for (int j = 8; j < 12; j++) invalid |= cc.shader_commands[j] == SHADER_COMBINEDA;
        if (!invalid) expect(add(T_RANDOM, &cc));
    }
    for (int i = 0; i < 120; i++) {
        struct Cell *c = add(T_EFFECT, &game[rnd() % ngame]);
        c->cc.cm.world_geometry = true;
        for (int j = 0; j < SHADER_FLAG_MAX; j++) { c->flags[j] = i < 64 ? j == i % 8 : rnd() & 1; c->values[j] = 0.25f + rf() * 1.5f; }
        c->values[SHADER_FLAG_POSTERIZATION] = 2 + rnd() % 8;
        expect(c);
    }
}

// Small scenes with an answer known in advance.
enum { S_CLAMP, S_MIRROR, S_LINEAR, S_TOP_LEFT, S_BOTTOM_RIGHT, S_DEPTH, S_DEPTH_EQUAL, S_NO_DEPTH, S_BLEND, S_SCISSOR, S_DECAL, S_VIEWPORT, S_COUNT };
static const char *scene_names[] = { "clamp", "mirror", "linear filter", "texture top left", "texture bottom right", "depth order", "equal depth",
                                     "depth off", "blending", "scissor", "decal", "viewport" };
static struct ColorCombiner textured;
static int first_scene;

static void sampler(bool linear, uint32_t s, uint32_t t) { R->set_sampler_parameters(0, linear, s, t); }

static void set_input(vec4 *in, float r, float g, float b, float a) { in[RSX_IN_TC2] = (vec4) {{ r, g, b, a }}; }

static void scene(struct Cell *c, int which, int x, int y) {
    vec4 in[16] = { 0 };
    float x1 = x + CELL, y1 = y + CELL;
    static const float whole[4] = { 0, 0, 1, 1 };
    vec4 want = { 0 };
    c->cc.cm.flags = which;
    switch (which) {
        case S_CLAMP: in[4].v[0] = 1.4f; in[4].v[1] = -0.3f; sampler(false, G_TX_CLAMP, G_TX_CLAMP); want = texel(0, 0.99f, 0.01f, 8, 8); break;
        case S_MIRROR: in[4].v[0] = 1 + 2.5f / 8; in[4].v[1] = 1.5f / 8; sampler(false, G_TX_MIRROR, 0); want = texel(0, 5.5f / 8, 1.5f / 8, 8, 8); break;
        case S_LINEAR: {
            in[4].v[0] = 3.25f / 8; in[4].v[1] = 4.75f / 8;
            sampler(true, 0, 0);
            for (int k = 0; k < 4; k++) {
                float wx = k & 1 ? 0.75f : 0.25f, wy = k & 2 ? 0.25f : 0.75f;
                vec4 t = texel(0, (2.5f + (k & 1)) / 8, (4.5f + (k >> 1)) / 8, 8, 8);
                for (int j = 0; j < 3; j++) want.v[j] += t.v[j] * wx * wy;
            }
            break;
        }
        case S_TOP_LEFT: case S_BOTTOM_RIGHT: sampler(false, 0, 0); want = which == S_TOP_LEFT ? texel(0, 4.5f / 8, 4.5f / 8, 8, 8) : texel(0, 0.5f / 8, 4.5f / 8, 8, 8); break;
        default: want = (vec4) {{ 0.2f, 0.8f, 0.4f, 1 }}; // green passes, red fails
    }
    if (which <= S_BOTTOM_RIGHT) {
        use(&textured);
        configFiltering = 1;
        // the second picture is shifted by half its width, so its middle shows the left edge
        static const float shifted[4] = { 0.5f, 0, 1.5f, 1 };
        quad(&textured, in, x, y, x1, y1, 0, which == S_TOP_LEFT ? whole : which == S_BOTTOM_RIGHT ? shifted : NULL);
        sampler(false, 0, 0);
        configFiltering = 2;
    } else {
        vec4 good[16] = { 0 }, bad[16] = { 0 };
        set_input(good, 0.2f, 0.8f, 0.4f, 1); set_input(bad, 0.9f, 0.1f, 0.1f, 1);
        use(&flat);
        switch (which) {
            case S_DEPTH: R->set_depth_test(true); R->set_depth_mask(true); quad(&flat, good, x, y, x1, y1, 0.1f, NULL); quad(&flat, bad, x, y, x1, y1, 0.6f, NULL); break;
            case S_DEPTH_EQUAL: R->set_depth_test(true); R->set_depth_mask(true); quad(&flat, bad, x, y, x1, y1, 0.1f, NULL); quad(&flat, good, x, y, x1, y1, 0.1f, NULL); break;
            case S_NO_DEPTH: R->set_depth_test(true); R->set_depth_mask(true); quad(&flat, bad, x, y, x1, y1, 0.1f, NULL); R->set_depth_test(false); quad(&flat, good, x, y, x1, y1, 0.6f, NULL); break;
            case S_BLEND: {
                vec4 half[16] = { 0 };
                set_input(bad, 0.1f, 0.6f, 0.4f, 1); set_input(half, 0.3f, 1.0f, 0.4f, 0.5f);
                quad(&flat, bad, x, y, x1, y1, 0, NULL); R->set_use_alpha(true); quad(&flat, half, x, y, x1, y1, 0, NULL); break;
            }
            case S_SCISSOR:
                quad(&flat, good, x, y, x1, y1, 0, NULL);
                R->set_scissor(x, gRsxHeight - y1, CELL, 3); // the bottom three rows only
                quad(&flat, bad, x, y, x1, y1, 0, NULL); break;
            case S_DECAL:
                R->set_depth_test(true); R->set_depth_mask(true); quad(&flat, bad, x, y, x1, y1, 0.1f, NULL);
                R->set_zmode_decal(true); quad(&flat, good, x, y, x1, y1, 0.1f + 1.0e-7f, NULL); break;
            case S_VIEWPORT:
                R->set_viewport(x, gRsxHeight - y1, CELL, CELL); quad(&flat, good, 0, 0, gRsxWidth, gRsxHeight, 0, NULL); break;
        }
        R->set_depth_test(false); R->set_depth_mask(false); R->set_use_alpha(false); R->set_zmode_decal(false);
        R->set_viewport(0, 0, gRsxWidth, gRsxHeight); R->set_scissor(0, 0, gRsxWidth, gRsxHeight);
    }
    for (int j = 0; j < 3; j++) c->want[j] = unit(want.v[j]);
}

static void draw(void) {
    int half = columns * CELL;
    for (int i = 0; i < num_cells; i++) {
        struct Cell *c = &cells[i];
        int x, y;
        cell_place(i, &x, &y);
        if (c->kind == T_STATE) scene(c, i - first_scene, x, y);
        else {
            configFiltering = c->three ? 2 : 1;
            sampler(c->three, 0, 0);
            R->set_sampler_parameters(1, c->three, 0, 0);
            memcpy(gShaderFlags, c->flags, sizeof(c->flags));
            memcpy(gShaderFlagValues, c->values, sizeof(c->values));
            use(&c->cc);
            quad(&c->cc, c->in, x, y, x + CELL, y + CELL, 0, NULL);
        }
        vec4 answer[16] = { 0 };
        set_input(answer, c->want[0], c->want[1], c->want[2], 1);
        use(&flat);
        quad(&flat, answer, half + x, y, half + x + CELL, y + CELL, 0, NULL);
    }
}

static bool judge(FILE *log, int frame) {
    const uint32_t *p = rsx_video_read_back();
    int total[T_KINDS] = { 0 }, wrong[T_KINDS] = { 0 }, blank = 0, shown = 0, half = columns * CELL;
    if (!p) { fprintf(log, "no read-back at this resolution\n"); return true; }
    // the right half is plain color: if that doesn't come back, the copy itself isn't working
    for (int i = 0; i < num_cells; i++) {
        int x, y; cell_place(i, &x, &y);
        uint32_t v = p[(y + CELL / 2) * gRsxWidth + half + x + CELL / 2];
        for (int j = 0; j < 3; j++) if (abs((int) (v >> (16 - j * 8) & 255) - (int) (cells[i].want[j] * 255 + 0.5f)) > 2) { blank++; break; }
    }
    fprintf(log, "frame %d: %d of %d plain answers read back wrong\n", frame, blank, num_cells);
    for (int i = 0; i < num_cells; i++) {
        struct Cell *c = &cells[i];
        int x, y, worst = 0; cell_place(i, &x, &y);
        uint32_t v = p[(y + CELL / 2) * gRsxWidth + x + CELL / 2];
        for (int j = 0; j < 3; j++) { int d = abs((int) (v >> (16 - j * 8) & 255) - (int) (c->want[j] * 255 + 0.5f)); if (d > worst) worst = d; }
        total[c->kind]++;
        if (worst <= 3) continue;
        wrong[c->kind]++;
        if (c->kind == T_NOISE || shown++ >= 40) continue;
        fprintf(log, "  %s %d%s%s: got %06x want %02x%02x%02x flags %x cmds", kinds[c->kind], i, c->kind == T_STATE ? " " : "",
                c->kind == T_STATE ? scene_names[i - first_scene] : "", (unsigned) (v & 0xFFFFFF),
                (int) (c->want[0] * 255 + 0.5f), (int) (c->want[1] * 255 + 0.5f), (int) (c->want[2] * 255 + 0.5f), (unsigned) c->cc.cm.flags);
        for (int j = 0; j < 16; j++) fprintf(log, " %d", c->cc.shader_commands[j]);
        for (int j = 0; j < SHADER_FLAG_MAX; j++) if (c->flags[j]) fprintf(log, " e%d=%.2f", j, c->values[j]);
        fprintf(log, "\n");
    }
    bool ok = !blank;
    for (int k = 0; k < T_KINDS; k++) {
        fprintf(log, "  %-20s %4d drawn, %4d different\n", kinds[k], total[k], wrong[k]);
        if (k != T_NOISE && wrong[k]) ok = false;
    }
    fprintf(log, "RESULT: %s\n", ok ? "every shader matches PC" : "differences found");
    return ok;
}

// what game/ps3/slow_log.c has in the game
#include "../game/ps3/slow_log.h"
uint32_t gSlow[SLOW_COUNT], gSlowTextures, gSlowReads;

int main(void) {
    if (!rsx_video_init()) { printf("gfxtest: no video\n"); return 1; }
    columns = gRsxWidth / 2 / CELL;
    R->init();

    flat.cm.flags = 0; flat.cm.use_alpha = true; flat.hash = mix_hash(-7);
    flat.shader_commands[3] = flat.shader_commands[7] = SHADER_INPUT_1;
    textured.cm.flags = 0; textured.hash = mix_hash(-9);
    textured.shader_commands[3] = textured.shader_commands[7] = SHADER_TEXEL0;

    static const int size[2][2] = { { 8, 8 }, { 16, 4 } };
    for (int i = 0; i < 2; i++) {
        uint8_t rgba[16 * 8 * 4];
        int w = size[i][0], h = size[i][1];
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            vec4 t = texel(i, (x + 0.5f) / w, (y + 0.5f) / h, w, h);
            for (int j = 0; j < 4; j++) rgba[(y * w + x) * 4 + j] = (uint8_t) (t.v[j] * 255 + 0.5f);
        }
        textures[i] = R->new_texture();
        R->select_texture(i, textures[i]);
        R->upload_texture(rgba, w, h);
        R->set_sampler_parameters(i, false, 0, 0);
    }
    build_cells();
    first_scene = num_cells;
    for (int i = 0; i < S_COUNT; i++) add(T_STATE, &flat);

    R->set_viewport(0, 0, gRsxWidth, gRsxHeight);
    R->set_scissor(0, 0, gRsxWidth, gRsxHeight);
    bool done = false;
    for (int frame = 1; !rsx_video_quit_requested(); frame++) {
        R->start_frame();
        draw();
        // the emulator may still be preparing shaders at first, so look more than once
        if (!done && (frame == 5 || frame % 60 == 0)) {
            FILE *f = fopen(LOG, frame == 5 ? "w" : "a");
            if (f) { done = judge(f, frame); fclose(f); }
            done = judge(stdout, frame) || frame >= 1200;
            fflush(stdout);
        }
        R->end_frame();
        rsx_video_end_frame();
    }
    R->shutdown();
    return 0;
}
