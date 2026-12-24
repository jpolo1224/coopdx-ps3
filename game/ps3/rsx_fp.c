#include <string.h>
#include <math.h>
#include "rsx_fp.h"
#include "fp_tidy.h"
#include "pc/gfx/gfx_pc.h"

enum { OP_MOV = 1, OP_MUL, OP_ADD, OP_MAD, OP_DP3, OP_DP4, OP_MIN = 8, OP_MAX, OP_SLT, OP_SGE,
       OP_SLE, OP_SGT, OP_SNE, OP_SEQ, OP_FRC, OP_FLR, OP_KIL, OP_TEX = 0x17, OP_RCP = 0x1A, OP_SIN = 0x23 };
enum { T_TEMP, T_INPUT, T_CONST };
enum { X = 1, Y = 2, Z = 4, W = 8, XY = 3, XYZ = 7, XYZW = 15 };
#define SWZ(x, y, z, w) ((x) | (y) << 2 | (z) << 4 | (w) << 6)
#define SWZ_ID SWZ(0, 1, 2, 3)
#define SWZ_ALL(c) SWZ(c, c, c, c)

struct Src { uint8_t type, index, swz; bool neg, abs; float c[4]; };

// Register use: R0 is the output color and "texel"; the rest are fixed for readability.
enum { R_OUT, R_TEX0, R_TEX1, R_NOISE, R_A, R_B, R_C, R_D, R_E, R_F, R_IN1 /* .. +7 */ };

struct Emit { struct RsxFp *fp; int last; bool ok; };

static struct Src reg(int i) { return (struct Src) { T_TEMP, i, SWZ_ID }; }
static struct Src in(int i) { return (struct Src) { T_INPUT, i, SWZ_ID }; }
static struct Src k4(float x, float y, float z, float w) { return (struct Src) { T_CONST, 0, SWZ_ID, false, false, { x, y, z, w } }; }
static struct Src k(float v) { return k4(v, v, v, v); }
static struct Src neg(struct Src s) { s.neg = !s.neg; return s; }
static struct Src sabs(struct Src s) { s.abs = true; s.neg = false; return s; }
static struct Src swz(struct Src s, int x, int y, int z, int w) {
    int c[4] = { x, y, z, w }, out = 0;
    for (int i = 0; i < 4; i++) out |= ((s.swz >> (c[i] * 2)) & 3) << (i * 2);
    s.swz = out;
    return s;
}
static struct Src all(struct Src s, int c) { return swz(s, c, c, c, c); }

// Memory holds each 32-bit word with its halves exchanged.
static uint32_t halves(uint32_t v) { return v << 16 | v >> 16; }

static uint32_t src_bits(const struct Src *s) {
    return s->type | (s->type == T_TEMP ? s->index : 0) << 2 | (uint32_t) s->swz << 9 | (uint32_t) s->neg << 17;
}

static void emit_full(struct Emit *e, int op, int dst, int mask, const struct Src *s, int n, int tex, bool set_cc, bool kill_le) {
    struct RsxFp *fp = e->fp;
    const struct Src *constant = NULL;
    struct Src none = { T_TEMP, 0, SWZ_ID }, v[3] = { none, none, none };
    int input = 0;
    for (int i = 0; i < n; i++) {
        v[i] = s[i];
        if (s[i].type == T_CONST) constant = &s[i];
        if (s[i].type == T_INPUT) { input = s[i].index; fp->inputs |= 1u << input; }
        if (s[i].type == T_TEMP && s[i].index >= fp->num_regs) fp->num_regs = s[i].index + 1;
    }
    int len = constant ? 8 : 4;
    if (fp->num_words + len > RSX_FP_MAX_WORDS) { e->ok = false; return; }
    if (dst >= fp->num_regs) fp->num_regs = dst + 1;

    uint32_t w[8];
    bool no_dest = dst < 0;
    w[0] = (no_dest ? 0 : (uint32_t) dst << 1) | (uint32_t) set_cc << 8 | (uint32_t) mask << 9 | (uint32_t) input << 13
         | (uint32_t) tex << 17 | (uint32_t) op << 24 | (uint32_t) no_dest << 30;
    // run always, or for KIL only where the condition code says "less or equal"
    uint32_t exec = kill_le ? 3u << 18 : 7u << 18;
    w[1] = src_bits(&v[0]) | exec | (uint32_t) SWZ_ID << 21 | (uint32_t) v[0].abs << 29;
    w[2] = src_bits(&v[1]) | (uint32_t) v[1].abs << 18;
    w[3] = src_bits(&v[2]) | (uint32_t) v[2].abs << 18;
    if (constant) memcpy(&w[4], constant->c, 16);
    e->last = fp->num_words;
    for (int i = 0; i < len; i++) fp->words[fp->num_words++] = halves(w[i]);
}

static void op1(struct Emit *e, int op, int d, int m, struct Src a) { emit_full(e, op, d, m, &a, 1, 0, false, false); }
static void op2(struct Emit *e, int op, int d, int m, struct Src a, struct Src b) { struct Src s[] = { a, b }; emit_full(e, op, d, m, s, 2, 0, false, false); }
static void mad(struct Emit *e, int d, int m, struct Src a, struct Src b, struct Src c) { struct Src s[] = { a, b, c }; emit_full(e, OP_MAD, d, m, s, 3, 0, false, false); }
static void tex(struct Emit *e, int d, int unit, struct Src uv) { emit_full(e, OP_TEX, d, XYZW, &uv, 1, unit, false, false); }
// d = a + (b - a) * t, with t in a register or constant. Clobbers R_F.
static void mix(struct Emit *e, int d, int m, struct Src a, struct Src b, struct Src t) {
    op2(e, OP_ADD, R_F, m, b, neg(a));
    mad(e, d, m, reg(R_F), t, a);
}

static void sample(struct Emit *e, int d, int unit, struct Src uv, bool three_point) {
    if (!three_point) {
        op1(e, OP_MOV, R_A, XY, uv);
        tex(e, d, unit, reg(R_A));
        return;
    }
    // filter3point() from gfx_opengl.c
    struct Src size = unit ? swz(in(RSX_IN_TC8), 2, 3, 2, 3) : swz(in(RSX_IN_TC8), 0, 1, 0, 1);
    op1(e, OP_MOV, R_A, XY, uv);                                   // A = uv
    op1(e, OP_MOV, R_B, XY, size);
    op1(e, OP_RCP, R_C, X, all(reg(R_B), 0));
    op1(e, OP_RCP, R_C, Y, all(reg(R_B), 1));                      // C = 1 / size
    mad(e, R_B, XY, reg(R_A), reg(R_B), k(-0.5f));
    op1(e, OP_FRC, R_B, XY, reg(R_B));                             // B = offset
    op2(e, OP_ADD, R_D, X, all(reg(R_B), 0), all(reg(R_B), 1));
    op2(e, OP_SGE, R_D, X, reg(R_D), k(1.0f));
    op2(e, OP_ADD, R_B, XY, reg(R_B), neg(all(reg(R_D), 0)));
    op2(e, OP_SGT, R_D, XY, reg(R_B), k(0.0f));
    op2(e, OP_SLT, R_E, XY, reg(R_B), k(0.0f));
    op2(e, OP_ADD, R_D, XY, reg(R_D), neg(reg(R_E)));              // D = sign(offset)
    mad(e, R_A, XY, neg(reg(R_B)), reg(R_C), reg(R_A));            // A = uv - offset / size
    tex(e, d, unit, reg(R_A));                                     // c0
    mad(e, R_E, XY, swz(reg(R_D), 0, 0, 0, 0), swz(reg(R_C), 0, 0, 0, 0), reg(R_A));
    op1(e, OP_MOV, R_E, Y, reg(R_A));
    tex(e, R_E, unit, reg(R_E));                                   // c1
    mad(e, R_F, XY, reg(R_D), reg(R_C), reg(R_A));
    op1(e, OP_MOV, R_F, X, reg(R_A));
    tex(e, R_F, unit, reg(R_F));                                   // c2
    op2(e, OP_ADD, R_E, XYZW, reg(R_E), neg(reg(d)));
    op2(e, OP_ADD, R_F, XYZW, reg(R_F), neg(reg(d)));
    mad(e, d, XYZW, sabs(all(reg(R_B), 0)), reg(R_E), reg(d));
    mad(e, d, XYZW, sabs(all(reg(R_B), 1)), reg(R_F), reg(d));
}

static struct Src item(int cmd, bool alpha) {
    struct Src s;
    switch (cmd) {
        case SHADER_1: return k(1.0f);
        case SHADER_TEXEL0: s = reg(R_TEX0); break;
        case SHADER_TEXEL0A: return all(reg(R_TEX0), 3);
        case SHADER_TEXEL1: s = reg(R_TEX1); break;
        case SHADER_TEXEL1A: return all(reg(R_TEX1), 3);
        case SHADER_COMBINED: s = reg(R_OUT); break;
        case SHADER_COMBINEDA: return all(reg(R_OUT), 3);
        case SHADER_NOISE: return all(reg(R_NOISE), 0);
        default:
            if (cmd < SHADER_INPUT_1 || cmd > SHADER_INPUT_8) return k(0.0f);
            s = reg(R_IN1 + cmd - SHADER_INPUT_1);
    }
    return alpha ? all(s, 3) : s;
}

// (a - b) * c + d into R_B, one constant per instruction at most
static void formula(struct Emit *e, const uint8_t *c, bool single, bool multiply, int mask, bool alpha) {
    if (single) { op1(e, OP_MOV, R_B, mask, item(c[3], alpha)); return; }
    op1(e, OP_MOV, R_A, mask, item(c[0], alpha));
    if (!multiply) op2(e, OP_ADD, R_A, mask, reg(R_A), neg(item(c[1], alpha)));
    op2(e, OP_MUL, R_B, mask, reg(R_A), item(c[2], alpha));
    if (!multiply) op2(e, OP_ADD, R_B, mask, reg(R_B), item(c[3], alpha));
}

static void world_effects(struct Emit *e, const int *on, const float *v) {
    struct Src t = reg(R_OUT);
    if (on[SHADER_FLAG_HUE] == 1) {
        // rgb2hsv: p = C, q = D
        op2(e, OP_SGE, R_A, X, all(t, 1), all(t, 2));                                   // step(b, g)
        op1(e, OP_MOV, R_B, XY, swz(t, 2, 1, 2, 1));
        op1(e, OP_MOV, R_B, Z | W, k4(0, 0, -1.0f, 2.0f / 3.0f));                       // (b, g, K.w, K.z)
        op1(e, OP_MOV, R_C, XY, swz(t, 1, 2, 1, 2));
        op1(e, OP_MOV, R_C, Z | W, k4(0, 0, 0.0f, -1.0f / 3.0f));                       // (g, b, K.x, K.y)
        mix(e, R_C, XYZW, reg(R_B), reg(R_C), all(reg(R_A), 0));
        op2(e, OP_SGE, R_A, X, all(t, 0), all(reg(R_C), 0));                            // step(p.x, r)
        op1(e, OP_MOV, R_B, XYZ, swz(reg(R_C), 0, 1, 3, 3));
        op1(e, OP_MOV, R_B, W, all(t, 0));                                              // (p.x, p.y, p.w, r)
        op1(e, OP_MOV, R_D, X, all(t, 0));
        op1(e, OP_MOV, R_D, Y | Z | W, swz(reg(R_C), 0, 1, 2, 0));                      // (r, p.y, p.z, p.x)
        mix(e, R_D, XYZW, reg(R_B), reg(R_D), all(reg(R_A), 0));
        op2(e, OP_MIN, R_A, X, all(reg(R_D), 3), all(reg(R_D), 1));
        op2(e, OP_ADD, R_A, X, all(reg(R_D), 0), neg(all(reg(R_A), 0)));                // d
        op2(e, OP_MUL, R_A, Y, all(reg(R_A), 0), k(6.0f));
        op2(e, OP_ADD, R_A, Y, all(reg(R_A), 1), k(1.0e-10f));
        op1(e, OP_RCP, R_A, Y, all(reg(R_A), 1));
        op2(e, OP_ADD, R_A, Z, all(reg(R_D), 3), neg(all(reg(R_D), 1)));
        mad(e, R_B, X, all(reg(R_A), 2), all(reg(R_A), 1), all(reg(R_D), 2));
        op2(e, OP_ADD, R_B, X, sabs(all(reg(R_B), 0)), k(v[SHADER_FLAG_HUE]));          // hue, shifted
        op2(e, OP_ADD, R_A, Y, all(reg(R_D), 0), k(1.0e-10f));
        op1(e, OP_RCP, R_A, Y, all(reg(R_A), 1));
        op2(e, OP_MUL, R_B, Y, all(reg(R_A), 0), all(reg(R_A), 1));                     // saturation
        // hsv2rgb
        op2(e, OP_ADD, R_C, XYZ, all(reg(R_B), 0), k4(0.0f, 2.0f / 3.0f, 1.0f / 3.0f, 0));
        op1(e, OP_FRC, R_C, XYZ, reg(R_C));
        op2(e, OP_MUL, R_C, XYZ, reg(R_C), k(6.0f));
        op2(e, OP_ADD, R_C, XYZ, reg(R_C), k(-3.0f));
        op2(e, OP_ADD, R_C, XYZ, sabs(reg(R_C)), k(-1.0f));
        op2(e, OP_MAX, R_C, XYZ, reg(R_C), k(0.0f));
        op2(e, OP_MIN, R_C, XYZ, reg(R_C), k(1.0f));
        op2(e, OP_ADD, R_C, XYZ, reg(R_C), k(-1.0f));
        mad(e, R_C, XYZ, reg(R_C), all(reg(R_B), 1), k(1.0f));
        op2(e, OP_MUL, R_OUT, XYZ, reg(R_C), all(reg(R_D), 0));
    }
    if (on[SHADER_FLAG_SATURATION] == 1) {
        op2(e, OP_DP3, R_A, XYZ, t, k4(0.2125f, 0.7154f, 0.0721f, 0));
        mix(e, R_OUT, XYZ, reg(R_A), t, k(v[SHADER_FLAG_SATURATION]));
    }
    if (on[SHADER_FLAG_BRIGHTNESS] == 1) op2(e, OP_MUL, R_OUT, XYZ, t, k(v[SHADER_FLAG_BRIGHTNESS]));
    if (on[SHADER_FLAG_CONTRAST] == 1) {
        op2(e, OP_ADD, R_A, XYZ, t, k(-0.5f));
        op2(e, OP_MUL, R_A, XYZ, reg(R_A), k(v[SHADER_FLAG_CONTRAST]));
        op2(e, OP_ADD, R_OUT, XYZ, reg(R_A), k(0.5f));
    }
    // t + (v - 2) * t + t
    if (on[SHADER_FLAG_EXPOSURE] == 1) op2(e, OP_MUL, R_OUT, XYZ, t, k(v[SHADER_FLAG_EXPOSURE]));
    if (on[SHADER_FLAG_DITHERING] == 1) {
        static const float limit[4][4] = { // [x][y]
            { 0.0625f, 0.8125f, 0.25f, 1.0f }, { 0.5625f, 0.3125f, 0.75f, 0.5f },
            { 0.1875f, 0.9375f, 0.125f, 0.875f }, { 0.6875f, 0.4375f, 0.625f, 0.375f } };
        op2(e, OP_MUL, R_A, XY, in(RSX_IN_WPOS), k(0.25f));
        op1(e, OP_FRC, R_A, XY, reg(R_A));
        op2(e, OP_MUL, R_A, XY, reg(R_A), k(4.0f));
        op1(e, OP_FLR, R_A, XY, reg(R_A));
        op2(e, OP_SEQ, R_B, XYZW, all(reg(R_A), 0), k4(0, 1, 2, 3)); // which column
        op2(e, OP_SEQ, R_C, XYZW, all(reg(R_A), 1), k4(0, 1, 2, 3)); // which row
        for (int x = 0; x < 4; x++) op2(e, OP_DP4, R_D, 1 << x, reg(R_C), k4(limit[x][0], limit[x][1], limit[x][2], limit[x][3]));
        op2(e, OP_DP4, R_D, X, reg(R_D), reg(R_B));
        op2(e, OP_DP3, R_A, X, t, k4(0.299f, 0.587f, 0.114f, 0));
        op2(e, OP_SGE, R_A, X, reg(R_A), all(reg(R_D), 0));
        op2(e, OP_MUL, R_OUT, XYZ, t, all(reg(R_A), 0));
    }
    if (on[SHADER_FLAG_POSTERIZATION] == 1) {
        float levels = floorf(fmaxf(1.0f, v[SHADER_FLAG_POSTERIZATION]));
        op2(e, OP_MUL, R_A, XYZ, t, k(levels));
        op1(e, OP_FLR, R_A, XYZ, reg(R_A));
        op2(e, OP_MUL, R_OUT, XYZ, reg(R_A), k(1.0f / levels));
    }
    if (on[SHADER_FLAG_SCANLINES] == 1) {
        op2(e, OP_MUL, R_A, X, all(in(RSX_IN_WPOS), 1), k(1.5f));
        op1(e, OP_SIN, R_A, X, all(reg(R_A), 0));
        mad(e, R_OUT, XYZ, all(reg(R_A), 0), k(-0.04f * v[SHADER_FLAG_SCANLINES]), t);
    }
}

bool rsx_fp_build(struct RsxFp *fp, const struct ColorCombiner *cc, const struct RsxFpOptions *opt) {
    struct Emit em = { fp, 0, true }, *e = &em;
    struct CCFeatures f = { 0 };
    gfx_cc_get_features((struct ColorCombiner *) cc, &f);
    fp->num_words = 0; fp->num_regs = 2; fp->inputs = 0; fp->uses_kill = false;
    bool alpha = cc->cm.use_alpha, dither = alpha && cc->cm.use_dither;

    for (int i = 0; i < f.num_inputs; i++)
        op1(e, OP_MOV, R_IN1 + i, XYZW, in(i < 6 ? RSX_IN_TC2 + i : RSX_IN_COL0 + i - 6));

    if (dither || f.do_noise) {
        // floor(random(floor(vec3(gl_FragCoord.xy, uFrameCount))) + 0.5)
        op1(e, OP_MOV, R_A, XY, in(RSX_IN_WPOS));
        op1(e, OP_MOV, R_A, Z, all(in(RSX_IN_TC9), 3));
        op1(e, OP_FLR, R_A, XYZ, reg(R_A));
        for (int i = 0; i < 3; i++) op1(e, OP_SIN, R_B, 1 << i, all(reg(R_A), i));
        op2(e, OP_DP3, R_A, X, reg(R_B), k4(12.9898f, 78.233f, 37.719f, 0));
        op1(e, OP_SIN, R_A, X, all(reg(R_A), 0));
        op2(e, OP_MUL, R_A, X, reg(R_A), k(143758.5453f));
        op1(e, OP_FRC, R_A, X, reg(R_A));
        op2(e, OP_ADD, R_A, X, reg(R_A), k(0.5f));
        op1(e, OP_FLR, R_NOISE, X, reg(R_A));
    }
    if (f.used_textures[0]) sample(e, R_TEX0, 0, swz(in(RSX_IN_TC0), 0, 1, 0, 1), opt->three_point[0]);
    if (f.used_textures[1]) {
        sample(e, R_TEX1, 1, swz(in(RSX_IN_TC0), 2, 3, 2, 3), opt->three_point[1]);
        if (cc->cm.light_map) {
            if (f.used_textures[0]) op2(e, OP_MUL, R_TEX0, XYZ, reg(R_TEX0), in(RSX_IN_TC9));
            mad(e, R_TEX1, XYZ, reg(R_TEX1), reg(R_TEX1), reg(R_TEX1));
        }
    }
    for (int i = 0; i < 1 + cc->cm.use_2cycle; i++) {
        const uint8_t *c = &cc->shader_commands[i * 8];
        if (!f.color_alpha_same[i] && alpha) {
            formula(e, c, f.do_single[i * 2], f.do_multiply[i * 2], XYZ, false);
            formula(e, c + 4, f.do_single[i * 2 + 1], f.do_multiply[i * 2 + 1], W, true);
        } else {
            formula(e, c, f.do_single[i * 2], f.do_multiply[i * 2], alpha ? XYZW : XYZ, false);
        }
        op1(e, OP_MOV, R_OUT, alpha ? XYZW : XYZ, reg(R_B));
    }
    if (alpha && cc->cm.texture_edge) {
        struct Src s[] = { all(reg(R_OUT), 3), k(-0.3f) };
        emit_full(e, OP_ADD, R_A, XYZW, s, 2, 0, true, false);
        emit_full(e, OP_KIL, -1, 0, NULL, 0, 0, false, true);
        op1(e, OP_MOV, R_OUT, W, k(1.0f));
        fp->uses_kill = true;
    }
    if (opt->flags) world_effects(e, opt->flags, opt->values);
    if (cc->cm.use_fog) {
        op1(e, OP_MOV, R_A, XYZW, in(RSX_IN_TC1));
        mix(e, R_OUT, XYZ, reg(R_OUT), reg(R_A), all(reg(R_A), 3));
    }
    if (dither) op2(e, OP_MUL, R_OUT, W, reg(R_OUT), all(reg(R_NOISE), 0));
    if (!alpha) op1(e, OP_MOV, R_OUT, W, k(1.0f));
    fp->words[e->last] |= halves(1); // end of program
    int regs = fp->num_regs, left = em.ok ? fp_tidy(fp->words, fp->num_words, NULL, NULL, 0, &regs) : 0;
    if (left) { fp->num_words = left; fp->num_regs = regs; } else fp->num_regs = (fp->num_regs + 1) & ~1;
    return em.ok;
}
