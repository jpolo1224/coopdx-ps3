#pragma once
// Builds RSX fragment programs on the console, one per coopdx material, from the same
// description gfx_opengl.c turns into GLSL. The PS3 has no run-time shader compiler.
#include <stdint.h>
#include <stdbool.h>
#include "pc/gfx/gfx_cc.h"

#define RSX_FP_MAX_WORDS 1024

// Where each value reaches the fragment program (register numbers of its f[] inputs).
enum {
    RSX_IN_WPOS = 0,
    RSX_IN_COL0 = 1,  // vInput7
    RSX_IN_COL1 = 2,  // vInput8
    RSX_IN_TC0 = 4,   // xy = vTexCoord0, zw = vTexCoord1 or vLightMap
    RSX_IN_TC1 = 5,   // vFog
    RSX_IN_TC2 = 6,   // vInput1 .. vInput6 in TC2 .. TC7
    RSX_IN_TC8 = 12,  // xy = size of texture 0, zw = size of texture 1
    RSX_IN_TC9 = 13,  // xyz = light map color, w = frame counter
};

struct RsxFpOptions {
    bool three_point[2];   // N64-style filtering for this texture
    const int *flags;      // gShaderFlags, or NULL when the material isn't world geometry
    const float *values;   // gShaderFlagValues
};

struct RsxFp {
    uint32_t words[RSX_FP_MAX_WORDS]; // as the RSX reads them from big-endian memory
    int num_words;
    int num_regs;
    uint32_t inputs;       // bit per RSX_IN_* that is read
    bool uses_kill;
};

// false if the program did not fit
bool rsx_fp_build(struct RsxFp *fp, const struct ColorCombiner *cc, const struct RsxFpOptions *opt);
