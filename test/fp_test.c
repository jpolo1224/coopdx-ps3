// Runs every shader rsx_fp.c builds through a small RSX interpreter and compares it with
// gfx_opengl.c's GLSL, written out below as plain C. Decoding follows the field layout in
// RPCS3's RSXFragmentProgram.h, kept separate from the encoder on purpose.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#include "pc_reference.h"

static bool run(const struct RsxFp *fp, const vec4 *in, vec4 *out, char *why) {
    vec4 r[48] = { 0 }; float cc[4] = { 0 };
    for (int pc = 0;;) {
        if (pc + 4 > fp->num_words) { strcpy(why, "ran off the end"); return false; }
        uint32_t w[8];
        for (int i = 0; i < 8 && pc + i < fp->num_words; i++) w[i] = fp->words[pc + i] >> 16 | fp->words[pc + i] << 16;
        uint32_t d = w[0], op = (d >> 24 & 63) | (w[2] >> 31 & 1) << 6;
        int dst = d >> 1 & 63, mask = d >> 9 & 15, attr = d >> 13 & 15, unit = d >> 17 & 15;
        bool constant = false; vec4 s[3];
        for (int i = 0; i < 3; i++) {
            uint32_t q = w[1 + i]; vec4 b = { 0 };
            switch (q & 3) {
                case 0: b = r[q >> 2 & 63]; if (q >> 8 & 1) { strcpy(why, "half register"); return false; } break;
                case 1: b = in[attr]; break;
                case 2: memcpy(&b, &w[4], 16); constant = true; break;
                default: strcpy(why, "bad register type"); return false;
            }
            bool ab = i == 0 ? q >> 29 & 1 : q >> 18 & 1;
            for (int c = 0; c < 4; c++) {
                float x = b.v[q >> (9 + c * 2) & 3];
                if (ab) x = fabsf(x);
                s[i].v[c] = (q >> 17 & 1) ? -x : x;
            }
        }
        vec4 o = { 0 };
        float *a = s[0].v, *b = s[1].v, *c = s[2].v;
#define EACH(expr) for (int i = 0; i < 4; i++) o.v[i] = (expr); break
        switch (op) {
            case 0x01: EACH(a[i]);
            case 0x02: EACH(a[i] * b[i]);
            case 0x03: EACH(a[i] + b[i]);
            case 0x04: EACH(a[i] * b[i] + c[i]);
            case 0x05: { float t = a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; EACH(t); }
            case 0x06: { float t = a[0]*b[0]+a[1]*b[1]+a[2]*b[2]+a[3]*b[3]; EACH(t); }
            case 0x08: EACH(fminf(a[i], b[i]));
            case 0x09: EACH(fmaxf(a[i], b[i]));
            case 0x0A: EACH(a[i] < b[i]);
            case 0x0B: EACH(a[i] >= b[i]);
            case 0x0C: EACH(a[i] <= b[i]);
            case 0x0D: EACH(a[i] > b[i]);
            case 0x0E: EACH(a[i] != b[i]);
            case 0x0F: EACH(a[i] == b[i]);
            case 0x10: EACH(a[i] - floorf(a[i]));
            case 0x11: EACH(floorf(a[i]));
            case 0x12: {
                uint32_t e = w[1] >> 18 & 7; bool kill = false;
                for (int i = 0; i < 4; i++) { float x = cc[w[1] >> (21 + i * 2) & 3]; kill |= (x < 0 && (e & 1)) || (x == 0 && (e & 2)) || (x > 0 && (e & 4)); }
                if (kill) { *out = (vec4) {{ -99, -99, -99, -99 }}; return true; }
                break;
            }
            case 0x17: o = texel(unit, a[0], a[1], texw[unit], texh[unit]); break;
            case 0x1A: EACH(1.0f / a[0]);
            case 0x23: EACH(sinf(a[0]));
            default: sprintf(why, "opcode %02x", op); return false;
        }
        if (op != 0x12 && (w[1] >> 18 & 7) != 7) { strcpy(why, "conditional"); return false; }
        for (int i = 0; i < 4; i++) if (mask >> i & 1) {
            if (!(d >> 30 & 1)) r[dst].v[i] = o.v[i];
            if (d >> 8 & 1) cc[i] = o.v[i];
        }
        pc += constant ? 8 : 4;
        if (d & 1) { if (pc != fp->num_words) { strcpy(why, "ended early"); return false; } *out = r[0]; return true; }
    }
}

static int maxwords, maxregs; static double worst; static long pixels, edgeskips;
static bool check(struct ColorCombiner *cc, const struct RsxFpOptions *opt, const char *what, int id) {
    static struct RsxFp fp;
    if (!rsx_fp_build(&fp, cc, opt)) { printf("%s %d: did not fit\n", what, id); return false; }
    if (fp.num_words > maxwords) maxwords = fp.num_words;
    if (fp.num_regs > maxregs) maxregs = fp.num_regs;
    for (int px = 0; px < 40; px++) {
        vec4 in[16], got, want; char why[64] = "";
        for (int i = 0; i < 16; i++) for (int j = 0; j < 4; j++) in[i].v[j] = rf();
        in[0].v[0] = (rnd() % 1280) + 0.5f; in[0].v[1] = (rnd() % 720) + 0.5f;
        for (int j = 0; j < 4; j++) in[4].v[j] = in[4].v[j] * 6 - 3;
        in[12] = (vec4) {{ texw[0], texh[0], texw[1], texh[1] }}; in[13].v[3] = rnd() % 5000;
        if (!run(&fp, in, &got, why)) { printf("%s %d: %s\n", what, id, why); return false; }
        want = reference(cc, opt, in);
        pixels++;
        for (int j = 0; j < 4; j++) {
            double diff = fabs(got.v[j] - want.v[j]);
            if (diff > 0.004 || isnan(diff)) {
                // a value sitting on a threshold (posterize, edge) can fall either way: try next to it
                bool edge = false;
                if (opt->flags && (opt->flags[0] || opt->flags[5] || opt->flags[6]) || cc->cm.texture_edge) {
                    for (int s = -1; s <= 1 && !edge; s += 2) { vec4 near[16]; memcpy(near, in, sizeof(near));
                        for (int i = 1; i < 12; i++) for (int q = 0; q < 4; q++) if (i != 4) near[i].v[q] += s * 2e-5f;
                        vec4 w2 = reference(cc, opt, near); edge = fabs(got.v[j] - w2.v[j]) < 0.004; }
                }
                if (edge) { edgeskips++; continue; }
                printf("%s %d ch %d: got %f want %f  cmds", what, id, j, got.v[j], want.v[j]);
                for (int q = 0; q < 16; q++) printf(" %d", cc->shader_commands[q]);
                printf(" flags %x 3pt %d%d\n", cc->cm.flags, opt->three_point[0], opt->three_point[1]);
                return false;
            }
            if (diff > worst) worst = diff;
        }
    }
    return true;
}

int main(void) {
    int bad = 0, n = 0;
    gfx_cc_precomp();
    for (int i = 0; i < ngame; i++) { generate(&game[i]);
        for (int tp = 0; tp < 2; tp++) { struct RsxFpOptions o = { { tp, tp }, NULL, NULL }; n++; bad += !check(&game[i], &o, "game material", i); } }
    printf("game's own materials: %d shaders, %d wrong\n", n, bad);
    int rb = 0, rn = 0, skipped = 0;
    for (int i = 0; i < 20000 && rb < 8; i++) {
        struct ColorCombiner cc; memset(&cc, 0, sizeof(cc));
        for (int j = 0; j < 16; j++) cc.cm.all_values[j] = rnd() % CC_ENUM_MAX;
        cc.cm.flags = rnd() & 0x3F;
        if (cc.cm.texture_edge) cc.cm.use_alpha = true;
        generate(&cc);
        // "texel.a" on a vec3: gfx_opengl.c's shader would not compile, so there is nothing to match
        bool invalid = false;
        if (!cc.cm.use_alpha && cc.cm.use_2cycle) for (int j = 8; j < 12; j++) invalid |= cc.shader_commands[j] == SHADER_COMBINEDA;
        if (invalid) { skipped++; continue; }
        struct RsxFpOptions o = { { rnd() & 1, rnd() & 1 }, NULL, NULL };
        rn++; rb += !check(&cc, &o, "random material", i);
    }
    printf("random materials: %d shaders, %d wrong (%d skipped: not valid on PC either)\n", rn, rb, skipped);
    int fb = 0, fn = 0;
    for (int i = 0; i < 4000 && fb < 8; i++) {
        struct ColorCombiner cc = game[rnd() % ngame]; int fl[8]; float v[8];
        for (int j = 0; j < 8; j++) { fl[j] = i < 800 ? j == i % 8 : rnd() & 1; v[j] = rf() * 2; }
        v[6] = 1 + rnd() % 12;
        struct RsxFpOptions o = { { rnd() & 1, 0 }, fl, v };
        fn++; fb += !check(&cc, &o, "effects", i);
    }
    printf("built-in effects: %d shaders, %d wrong\n", fn, fb);
    printf("%ld pixels, largest difference %.6f, %ld on a threshold; biggest shader %d words, %d registers\n", pixels, worst, edgeskips, maxwords, maxregs);
    return bad || rb || fb;
}
