// Runs a vertex program from its raw instructions, for the few operations rsx_vp.c uses
#include <math.h>
#include "rsx_vp.h"
static void vp_run(uint32_t code[][4], float con[512][4], float in[16][4], float out[16][4]) {
    float r[64][4] = { 0 }; int a0[4] = { 0 };
    for (int o = 0; o < 16; o++) { out[o][0] = out[o][1] = out[o][2] = 0; out[o][3] = 1; }
    for (int pc = 0; ; pc++) {
        const uint32_t *w = code[pc];
        uint32_t src[3] = { (w[1] & 0xFF) << 9 | w[2] >> 23, w[2] >> 6 & 0x1FFFF, (w[2] & 0x3F) << 11 | w[3] >> 21 };
        int input = w[1] >> 8 & 15, constant = w[1] >> 12 & 1023, vec = w[1] >> 22 & 31, sca = w[1] >> 27;
        if (w[3] >> 1 & 1) constant = (constant + a0[w[0] & 3]) & 511;
        float s[3][4], d[4] = { 0 };
        for (int i = 0; i < 3; i++) for (int c = 0; c < 4; c++) {
            const float *f = (src[i] & 3) == 1 ? r[src[i] >> 2 & 63] : (src[i] & 3) == 2 ? in[input] : con[constant];
            s[i][c] = f[src[i] >> (14 - 2 * c) & 3]; if (src[i] >> 16 & 1) s[i][c] = -s[i][c];
        }
        float dot = s[0][0] * s[1][0] + s[0][1] * s[1][1] + s[0][2] * s[1][2];
        for (int c = 0; c < 4; c++) switch (vec) {
            case 0: break;
            case 1: d[c] = s[0][c]; break;
            case 2: d[c] = s[0][c] * s[1][c]; break;
            case 3: d[c] = s[0][c] + s[2][c]; break;
            case 4: d[c] = fmaf(s[0][c], s[1][c], s[2][c]); break;
            case 5: d[c] = dot; break;
            case 7: d[c] = dot + s[0][3] * s[1][3]; break;
            case 9: d[c] = fminf(s[0][c], s[1][c]); break;
            case 10: d[c] = fmaxf(s[0][c], s[1][c]); break;
            case 11: d[c] = s[0][c] < s[1][c]; break;
            case 12: d[c] = s[0][c] >= s[1][c]; break;
            case 13: case 15: d[c] = floorf(s[0][c]); break;
            default: printf("operation %d is not known\n", vec); exit(1);
        }
        if (sca && sca != 2) { printf("scalar operation %d is not known\n", sca); exit(1); }
        float q = sca ? 1.0f / s[2][0] : 0;
        int to_out = w[0] >> 30 & 1, temp = w[0] >> 15 & 63, stemp = w[3] >> 7 & 63, o = w[3] >> 2 & 31;
        for (int c = 0; c < 4; c++) {
            if (vec && w[3] >> (16 - c) & 1) {
                if (vec == 13) a0[c] = d[c];
                else { if (temp != 63) r[temp][c] = d[c]; if (to_out && o < 16) out[o][c] = d[c]; }
            }
            if (sca && w[3] >> (20 - c) & 1 && stemp != 63) r[stemp][c] = q;
        }
        if (w[3] & 1) return;
    }
}
