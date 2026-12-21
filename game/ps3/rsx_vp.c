#include <string.h>
#include "rsx_vp.h"

const float gVpK[2][4] = { { 0.0f, 1.0f, 1.0f / 255.0f, 256.0f }, { 128.0f, 0.001f, 32767.0f, 255.0f } };

enum { MOV = 1, MUL, ADD, MAD, DP3, DP4 = 7, MIN = 9, MAX, SLT, SGE, ARL, FLR = 15 };
enum { T = 1, IN = 2, C = 3, REL = 4 }; // temporary, attribute, constant, constant in the point's block
enum { M_X = 8, M_Y = 4, M_Z = 2, M_W = 1, M_XY = 12, M_ZW = 3, M_XYZ = 14, M_ALL = 15 };
#define SWZ(x, y, z, w) ((x) << 6 | (y) << 4 | (z) << 2 | (w))
#define ALL SWZ(0, 1, 2, 3)
#define XXXX SWZ(0, 0, 0, 0)
#define YYYY SWZ(1, 1, 1, 1)
#define ZZZZ SWZ(2, 2, 2, 2)
#define WWWW SWZ(3, 3, 3, 3)

struct Src { uint8_t type, index, swizzle, negative; };
#define S(type, index, swizzle) ((struct Src) { type, index, swizzle, 0 })
#define NEG(type, index, swizzle) ((struct Src) { type, index, swizzle, 1 })
#define NONE S(IN, 0, ALL)

static uint32_t (*sCode)[4];
static int sCount;

static uint32_t source(struct Src s) {
    uint32_t swz = (s.swizzle & 3) << 8 | (s.swizzle >> 2 & 3) << 10 | (s.swizzle >> 4 & 3) << 12 | (s.swizzle >> 6 & 3) << 14;
    return (s.type == REL ? C : s.type) | (s.type == T ? s.index << 2 : 0) | swz | s.negative << 16;
}

static void emit(int vec, int sca, int temp, int out, int mask, struct Src a, struct Src b, struct Src c) {
    uint32_t *w = sCode[sCount++], s[3] = { source(a), source(b), source(c) };
    struct Src all[3] = { a, b, c };
    int input = 0, constant = 0, rel = 0;
    for (int i = 0; i < 3; i++) {
        if (all[i].type == IN && all[i].index) input = all[i].index;
        if (all[i].type == C) constant = all[i].index;
        if (all[i].type == REL) { constant = VP_CONST_BLOCKS + all[i].index; rel = 1; }
    }
    w[0] = 3 << 2 | 2 << 4 | 1 << 6 | 7 << 10 | (vec && out < 0 ? temp : 0x3F) << 15 | (uint32_t) (vec && out >= 0) << 30;
    w[1] = s[0] >> 9 | input << 8 | constant << 12 | vec << 22 | (uint32_t) sca << 27;
    w[2] = s[2] >> 11 | s[1] << 6 | (s[0] & 0x1FF) << 23;
    w[3] = rel << 1 | (out >= 0 ? out : 0x1F) << 2 | (sca ? temp : 0x3F) << 7 | mask << (sca ? 17 : 13) | (s[2] & 0x7FF) << 21;
}
#define OP(vec, temp, mask, a, b, c) emit(vec, 0, temp, -1, mask, a, b, c)
#define OUT(vec, out, mask, a, b, c) emit(vec, 0, 0, out, mask, a, b, c)

int rsx_vp_build(uint32_t code[][4]) {
    sCode = code;
    sCount = 0;
    const int K0 = VP_CONST_K, K1 = VP_CONST_K + 1, D = VP_CONST_DRAW;

    // position; attribute 0 must be the only one read, as "none" reads it too
    OP(ARL, 0, M_X, S(IN, VP_ATTR_TEX, XXXX), NONE, NONE);
    OP(MOV, 0, M_ALL, S(IN, VP_ATTR_POS, ALL), NONE, NONE);
    for (int i = 0; i < 4; i++) OP(DP4, 1, 8 >> i, S(T, 0, ALL), S(REL, VP_X + i, ALL), NONE);
    OUT(MOV, 0, M_ALL, S(T, 1, ALL), NONE, NONE);

    // fog: 0.001 at least for w, and 32767 for 1/w behind the eye
    OP(DP4, 2, M_X, S(T, 0, ALL), S(REL, VP_FOG, ALL), NONE);
    OP(MAX, 2, M_Z, S(T, 1, WWWW), S(C, K1, YYYY), NONE);
    emit(0, 2, 2, -1, M_Y, NONE, NONE, S(T, 2, ZZZZ));
    OP(SLT, 2, M_W, S(T, 1, WWWW), S(C, K0, XXXX), NONE);
    OP(MAD, 2, M_Y, S(T, 2, WWWW), S(C, K1, ZZZZ), S(T, 2, YYYY));
    OP(MUL, 2, M_X, S(T, 2, XXXX), S(T, 2, YYYY), NONE);
    OP(ADD, 2, M_X, S(T, 2, XXXX), NONE, S(REL, VP_MISC, ZZZZ));
    OP(MUL, 2, M_X, S(T, 2, XXXX), S(C, K0, ZZZZ), NONE);
    OP(MAX, 2, M_X, S(T, 2, XXXX), S(C, K0, XXXX), NONE);
    OP(MIN, 2, M_X, S(T, 2, XXXX), S(C, K0, YYYY), NONE);
    OUT(MOV, 8, M_XYZ, S(C, D + VP_DRAW_FOG, ALL), NONE, NONE);
    OUT(MOV, 8, M_W, S(T, 2, XXXX), NONE, NONE);

    // color, or two lights and ambient on the normal
    OP(SGE, 3, M_XYZ, S(IN, VP_ATTR_COLOR, ALL), S(C, K1, XXXX), NONE);
    OP(MAD, 3, M_XYZ, NEG(T, 3, ALL), S(C, K0, WWWW), S(IN, VP_ATTR_COLOR, ALL));
    OP(MOV, 3, M_W, S(C, K0, YYYY), NONE, NONE);
    OP(DP3, 4, M_X, S(T, 3, ALL), S(REL, VP_DIR0, ALL), NONE);
    OP(DP3, 4, M_Y, S(T, 3, ALL), S(REL, VP_DIR1, ALL), NONE);
    OP(MAX, 4, M_XY, S(T, 4, ALL), S(C, K0, XXXX), NONE);
    OP(MOV, 5, M_XYZ, S(REL, VP_AMBIENT, ALL), NONE, NONE);
    OP(MAD, 5, M_XYZ, S(T, 4, XXXX), S(REL, VP_COL0, ALL), S(T, 5, ALL));
    OP(MAD, 5, M_XYZ, S(T, 4, YYYY), S(REL, VP_COL1, ALL), S(T, 5, ALL));
    OP(MIN, 5, M_XYZ, S(T, 5, ALL), S(C, K0, YYYY), NONE);
    OP(MUL, 6, M_ALL, S(IN, VP_ATTR_COLOR, ALL), S(C, K0, ZZZZ), NONE);
    OP(ADD, 5, M_XYZ, S(T, 5, ALL), NONE, NEG(T, 6, ALL));
    OP(MAD, 6, M_XYZ, S(T, 5, ALL), S(REL, VP_MISC, WWWW), S(T, 6, ALL));

    // texture coordinates, or a reflection made from the normal
    OP(MUL, 7, M_XY, S(IN, VP_ATTR_TEX, SWZ(1, 2, 2, 2)), S(REL, VP_MISC, ALL), NONE);
    OP(DP4, 8, M_X, S(T, 3, ALL), S(REL, VP_LOOKX, ALL), NONE);
    OP(DP4, 8, M_Y, S(T, 3, ALL), S(REL, VP_LOOKY, ALL), NONE);
    OP(ADD, 8, M_XY, S(T, 8, ALL), NONE, NEG(T, 7, ALL));
    OP(MAD, 7, M_XY, S(T, 8, ALL), S(REL, VP_DIR0, WWWW), S(T, 7, ALL));
    OP(FLR, 7, M_XY, S(T, 7, ALL), NONE, NONE);
    OUT(MAD, 7, M_XY, S(T, 7, ALL), S(C, D + VP_DRAW_TEX0, SWZ(0, 1, 1, 1)), S(C, D + VP_DRAW_TEX0, SWZ(2, 3, 3, 3)));
    OUT(MAD, 7, M_ZW, S(T, 7, SWZ(0, 0, 0, 1)), S(C, D + VP_DRAW_TEX1, SWZ(0, 0, 0, 1)), S(C, D + VP_DRAW_TEX1, SWZ(2, 2, 2, 3)));

    for (int i = 0; i < 4; i++) {
        int in = D + VP_DRAW_INPUT + i * 3;
        OP(MUL, 9, M_ALL, S(T, 6, ALL), S(C, in, ALL), NONE);
        OP(MAD, 9, M_ALL, S(T, 6, WWWW), S(C, in + 1, ALL), S(T, 9, ALL));
        OUT(ADD, 9 + i, M_ALL, S(T, 9, ALL), NONE, S(C, in + 2, ALL));
    }
    OUT(MOV, 15, M_ALL, S(C, 0, ALL), NONE, NONE);
    OUT(MOV, 6, M_ALL, S(C, 1, ALL), NONE, NONE);
    sCode[sCount - 1][3] |= 1; // the end
    return sCount;
}
