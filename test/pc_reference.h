#pragma once
// gfx_opengl.c's shader math in plain C: what every material has to look like. Used by the Mac
// test of the shader builder and by the test app that runs on the RSX.
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../game/ps3/rsx_fp.h"
#include "pc/gfx/gfx_pc.h"

typedef struct { float v[4]; } vec4;
static uint32_t seed = 12345;
static uint32_t rnd(void) { seed ^= seed << 13; seed ^= seed >> 17; seed ^= seed << 5; return seed; }
static float rf(void) { return (rnd() & 0xFFFFFF) / 16777215.0f; }

// A smooth-ish 8x8 "texture", nearest sampled like the GPU would for 3-point filtering.
static vec4 texel(int unit, float u, float v, int w, int h) {
    int x = (int) floorf(u * w), y = (int) floorf(v * h);
    x = ((x % w) + w) % w; y = ((y % h) + h) % h;
    uint32_t s = (x * 73856093u) ^ (y * 19349663u) ^ (unit * 83492791u);
    s ^= s >> 13; s *= 0x5bd1e995; s ^= s >> 15;
    return (vec4) {{ (s & 255) / 255.0f, (s >> 8 & 255) / 255.0f, (s >> 16 & 255) / 255.0f, (s >> 24) / 255.0f }};
}
static int texw[2] = { 8, 16 }, texh[2] = { 8, 4 };

// ---- gfx_opengl.c in C ----
static float fract(float x) { return x - floorf(x); }
static float sgn(float x) { return x > 0 ? 1 : x < 0 ? -1 : 0; }
static vec4 sampleTex(int unit, float u, float v, bool three) {
    float w = texw[unit], h = texh[unit];
    if (!three) return texel(unit, u, v, w, h);
    float ox = fract(u * w - 0.5f), oy = fract(v * h - 0.5f), st = (ox + oy >= 1.0f);
    ox -= st; oy -= st;
#define T(x, y) texel(unit, u - (x) / w, v - (y) / h, w, h)
    vec4 c0 = T(ox, oy), c1 = T(ox - sgn(ox), oy), c2 = T(ox, oy - sgn(oy)), o;
    for (int i = 0; i < 4; i++) o.v[i] = c0.v[i] + fabsf(ox) * (c1.v[i] - c0.v[i]) + fabsf(oy) * (c2.v[i] - c0.v[i]);
    return o;
}
static vec4 value(int cmd, const vec4 *inp, vec4 t0, vec4 t1, vec4 texel_, float noise) {
#define SPLAT(x) (vec4) {{ x, x, x, x }}
    switch (cmd) {
        case SHADER_1: return SPLAT(1);
        case SHADER_TEXEL0: return t0;
        case SHADER_TEXEL0A: return SPLAT(t0.v[3]);
        case SHADER_TEXEL1: return t1;
        case SHADER_TEXEL1A: return SPLAT(t1.v[3]);
        case SHADER_COMBINED: return texel_;
        case SHADER_COMBINEDA: return SPLAT(texel_.v[3]);
        case SHADER_NOISE: return SPLAT(noise);
    }
    return cmd >= SHADER_INPUT_1 && cmd <= SHADER_INPUT_8 ? inp[cmd - SHADER_INPUT_1] : (vec4) SPLAT(0);
}
static void rgb2hsv(const float *c, float *o) {
    float s = c[1] >= c[2], p[4] = { c[2] + (c[1]-c[2])*s, c[1] + (c[2]-c[1])*s, -1 + s, 2/3.f + (-1/3.f-2/3.f)*s };
    float t = c[0] >= p[0], q[4] = { p[0] + (c[0]-p[0])*t, p[1], p[3] + (p[2]-p[3])*t, c[0] + (p[0]-c[0])*t };
    float d = q[0] - fminf(q[3], q[1]), e = 1e-10f;
    o[0] = fabsf(q[2] + (q[3]-q[1]) / (6*d + e)); o[1] = d / (q[0] + e); o[2] = q[0];
}
static vec4 reference(const struct ColorCombiner *cc, const struct RsxFpOptions *opt, const vec4 *in) {
    struct CCFeatures f; gfx_cc_get_features((struct ColorCombiner *) cc, &f);
    vec4 inp[8], t0 = { 0 }, t1 = { 0 }, t = { 0 };
    for (int i = 0; i < 8; i++) inp[i] = in[i < 6 ? 6 + i : i - 5];
    const float *pos = in[0].v, *tc = in[4].v, *fog = in[5].v, *misc = in[13].v;
    float ns = sinf(sinf(floorf(pos[0]))*12.9898f + sinf(floorf(pos[1]))*78.233f + sinf(floorf(misc[3]))*37.719f);
    float noise = floorf(fract(ns * 143758.5453f) + 0.5f);
    if (f.used_textures[0]) t0 = sampleTex(0, tc[0], tc[1], opt->three_point[0]);
    if (f.used_textures[1]) {
        t1 = sampleTex(1, tc[2], tc[3], opt->three_point[1]);
        if (cc->cm.light_map) for (int i = 0; i < 3; i++) { t0.v[i] *= misc[i]; t1.v[i] = t1.v[i]*t1.v[i] + t1.v[i]; }
    }
    for (int cyc = 0; cyc < 1 + cc->cm.use_2cycle; cyc++) {
        vec4 n = t;
        for (int ch = 0; ch < 4; ch++) {
            // when color and alpha share a formula the GLSL is one vec4 expression
            bool al = ch == 3;
            const uint8_t *c = &cc->shader_commands[cyc * 8 + (al ? 4 : 0)];
            float A = value(c[0], inp, t0, t1, t, noise).v[ch], B = value(c[1], inp, t0, t1, t, noise).v[ch];
            float C = value(c[2], inp, t0, t1, t, noise).v[ch], D = value(c[3], inp, t0, t1, t, noise).v[ch];
            n.v[ch] = c[2] == 0 ? D : (c[1] == 0 && c[3] == 0) ? A * C : (A - B) * C + D;
        }
        t = n;
    }
    if (cc->cm.texture_edge && cc->cm.use_alpha) { if (t.v[3] > 0.3f) t.v[3] = 1; else return (vec4) SPLAT(-99); }
    if (opt->flags) {
        const int *on = opt->flags; const float *v = opt->values; float *c = t.v;
        if (on[0]) { float h[3]; rgb2hsv(c, h); h[0] = fract(h[0] + v[0]);
            const float add[3] = { 0, 2/3.f, 1/3.f };
            for (int i = 0; i < 3; i++) { float p = fabsf(fract(h[0] + add[i]) * 6 - 3) - 1; p = fminf(fmaxf(p, 0), 1); c[i] = h[2] * (1 + (p - 1) * h[1]); } }
        if (on[1]) { float g = c[0]*.2125f + c[1]*.7154f + c[2]*.0721f; for (int i = 0; i < 3; i++) c[i] = g + (c[i]-g)*v[1]; }
        if (on[2]) for (int i = 0; i < 3; i++) c[i] *= v[2];
        if (on[3]) for (int i = 0; i < 3; i++) c[i] = 0.5f + v[3]*(c[i]-0.5f);
        if (on[4]) for (int i = 0; i < 3; i++) c[i] = c[i] + (v[4]-2)*c[i] + c[i];
        if (on[5]) { static const float lim[16] = { .0625f,.5625f,.1875f,.6875f,.8125f,.3125f,.9375f,.4375f,.25f,.75f,.125f,.625f,1,.5f,.875f,.375f };
            int x = (int) fmodf(pos[0], 4), y = (int) fmodf(pos[1], 4); float br = c[0]*.299f + c[1]*.587f + c[2]*.114f;
            for (int i = 0; i < 3; i++) c[i] *= br < lim[x + y*4] ? 0 : 1; }
        if (on[6]) { int l = (int) fmaxf(1, v[6]); for (int i = 0; i < 3; i++) c[i] = floorf(c[i]*l)/l; }
        if (on[7]) { float s = sinf(pos[1]*1.5f)*.04f; for (int i = 0; i < 3; i++) c[i] -= s*v[7]; }
    }
    if (cc->cm.use_fog) for (int i = 0; i < 3; i++) t.v[i] += (fog[i]-t.v[i])*fog[3];
    if (cc->cm.use_dither && cc->cm.use_alpha) t.v[3] *= noise;
    if (!cc->cm.use_alpha) t.v[3] = 1;
    return t;
}

// gfx_generate_cc() without the renderer
static void generate(struct ColorCombiner *cc) {
    uint8_t next = 0, num[CC_ENUM_MAX] = { 0 };
    for (int i = 0; i < 16; i++) {
        uint8_t c = cc->cm.all_values[CM_VALUE(i)], s = SHADER_0;
        switch (c) {
            case CC_1: s = SHADER_1; break;
            case CC_TEXEL0: s = SHADER_TEXEL0; break; case CC_TEXEL1: s = SHADER_TEXEL1; break;
            case CC_TEXEL0A: s = SHADER_TEXEL0A; break; case CC_TEXEL1A: s = SHADER_TEXEL1A; break;
            case CC_COMBINED: s = cc->cm.use_2cycle ? SHADER_COMBINED : SHADER_0; break;
            case CC_COMBINEDA: s = cc->cm.use_2cycle ? SHADER_COMBINEDA : SHADER_0; break;
            case CC_NOISE: s = SHADER_NOISE; break;
            case CC_PRIM: case CC_PRIMA: case CC_SHADE: case CC_SHADEA: case CC_ENV: case CC_ENVA: case CC_LOD:
                if (!num[c]) num[c] = SHADER_INPUT_1 + next++;
                s = num[c]; break;
        }
        cc->shader_commands[i] = s;
    }
}

static struct ColorCombiner game[64]; static int ngame;
void gfx_pc_precomp_shader(uint32_t a, uint32_t b, uint32_t c, uint32_t d, uint32_t fl) {
    struct ColorCombiner *cc = &game[ngame++]; memset(cc, 0, sizeof(*cc));
    cc->cm.rgb1 = a; cc->cm.alpha1 = b; cc->cm.rgb2 = c; cc->cm.alpha2 = d; cc->cm.flags = fl;
}

