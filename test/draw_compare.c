// Draws made-up scenes with gfx_pc.c and records everything it hands to the graphics chip.
// Built twice, with and without the short paths, to compare the two (run-draw-compare.sh).
#include GFX_PC
#include <time.h>

#include "draw_compare_gpu.h"

static FILE *sOut;
static bool sTiming;
// what a triangle is drawn with; ids are replaced by contents, as the two builds number them differently
static struct { uint64_t prog; struct { uint64_t hash; int v[3]; } tex[4096]; int bound[2], tile, v[4], view[4], sciss[4]; } st;
static struct ShaderProgram *cur;
struct ShaderProgram { struct ColorCombiner cc; uint8_t inputs; bool tex[2]; } progs[256]; static int nprogs;
static bool r_z(void) { return ZHALF; }
static void r_unload(struct ShaderProgram *p) { (void) p; }
static void r_load(struct ShaderProgram *p) { cur = p; }
static struct ShaderProgram *r_create(struct ColorCombiner *cc) {
    struct ShaderProgram *p = &progs[nprogs++]; p->cc = *cc;
    for (int i = 0; i < SHADER_CMD_LENGTH; i++) {
        int c = cc->shader_commands[i];
        if (c >= SHADER_INPUT_1 && c <= SHADER_INPUT_8 && c - SHADER_INPUT_1 + 1 > p->inputs) p->inputs = c - SHADER_INPUT_1 + 1;
        if (c == SHADER_TEXEL0 || c == SHADER_TEXEL0A) p->tex[0] = true;
        if (c == SHADER_TEXEL1 || c == SHADER_TEXEL1A) p->tex[1] = true;
    }
    cur = p; return p;
}
static struct ShaderProgram *r_lookup(struct ColorCombiner *cc) { for (int i = 0; i < nprogs; i++) if (progs[i].cc.hash == cc->hash) return &progs[i]; return NULL; }
static void r_info(struct ShaderProgram *p, uint8_t *n, bool t[2]) { *n = p->inputs; t[0] = p->tex[0]; t[1] = p->tex[1]; }
static uint32_t r_newtex(void) { static uint32_t n; return ++n; }
static void r_select(int t, uint32_t id) { st.tile = t; st.bound[t] = id; }
static void r_upload(const uint8_t *b, int w, int h) { uint64_t k = w * 31 + h; for (int i = 0; i < w * h * 4; i++) k = k * 1099511628211ULL ^ b[i]; st.tex[st.bound[st.tile]].hash = k; }
static void r_sampler(int t, bool l, uint32_t a, uint32_t b) { int *v = st.tex[st.bound[t]].v; v[0] = l; v[1] = a; v[2] = b; }
static void r_depth(bool v) { st.v[0] = v; }
static void r_mask(bool v) { st.v[1] = v; }
static void r_decal(bool v) { st.v[2] = v; }
static void r_alpha(bool v) { st.v[3] = v; }
static void r_view(int x, int y, int w, int h) { int v[4] = { x, y, w, h }; memcpy(st.view, v, 16); }
static void r_sciss(int x, int y, int w, int h) { int v[4] = { x, y, w, h }; memcpy(st.sciss, v, 16); }
static size_t sTris, sByGpu;
static void put(const float *tri, uint32_t n) {
    uint64_t h = cur->cc.hash;
    #define MIX(x) h = (h ^ (uint64_t) (x)) * 1099511628211ULL, h ^= h >> 29
    for (int i = 0; i < 2; i++) if (cur->tex[i]) { MIX(st.tex[st.bound[i]].hash); for (int k = 0; k < 3; k++) MIX(st.tex[st.bound[i]].v[k]); }
    for (int i = 0; i < 4; i++) { MIX(st.v[i]); MIX(st.view[i]); MIX(st.sciss[i]); }
    sTris++;
    fwrite(&h, 8, 1, sOut); fwrite(&n, 4, 1, sOut); fwrite(tri, 4, n, sOut);
}
static void r_draw(float *b, size_t n, size_t t) { if (sTiming || !t) return; for (size_t i = 0; i < t; i++) put(b + i * (n / t), n / t); }

// ------------------------------------------------ the graphics chip's side of gfx_gpu.h
static uint32_t sPoints[90000][6], sUsed, sGen = 1, sCode[512][4]; static int sCodeLen; static float sConst[512][4];
uint32_t rsx_points_generation(void) { return sGen; }
uint32_t rsx_points_used(void) { return sUsed; }
bool rsx_points_fit(uint32_t n) { return sUsed + n <= (sTiming ? 90000 : 9000); } // small, so running out is tested too
void rsx_points_restart(void) { sUsed = 0; sGen++; if (!sTiming) memset(sPoints, 0x7F, sizeof(sPoints)); }
uint32_t rsx_points_write(const void *v, uint32_t n, uint32_t number) { geo_convert((GeoEight *) sPoints[sUsed], v, n, number); sUsed += n; return sUsed - n; }
void rsx_points_block(uint32_t n, const float b[VP_BLOCK_VECTORS][4]) { memcpy(sConst[VP_CONST_BLOCKS + n * VP_BLOCK_VECTORS], b, VP_BLOCK_VECTORS * 16); }
void rsx_points_draw(const float d[VP_DRAW_VECTORS][4], uint32_t base, const uint16_t *ix, uint32_t count, int cull) {
    if (sTiming) return;
    if (!sCodeLen) { sCodeLen = rsx_vp_build(sCode); memcpy(sConst[VP_CONST_K], gVpK, sizeof(gVpK)); }
    memcpy(sConst[VP_CONST_DRAW], d, VP_DRAW_VECTORS * 16);
    for (uint32_t t = 0; t < count; t += 3) {
        float o[3][16][4], in[16][4], tri[3 * 26]; int n = 0;
        for (int c = 0; c < 3; c++) {
            const uint32_t *p = sPoints[base + ix[t + c]]; const int16_t *s = (const int16_t *) (p + 3); const uint8_t *k = (const uint8_t *) (p + 5);
            memset(in, 0, sizeof(in));
            memcpy(in[VP_ATTR_POS], p, 12); in[VP_ATTR_POS][3] = 1;
            for (int i = 0; i < 3; i++) in[VP_ATTR_TEX][i] = s[i];
            in[VP_ATTR_TEX][3] = 1;
            for (int i = 0; i < 4; i++) in[VP_ATTR_COLOR][i] = k[i];
            vp_run(sCode, sConst, in, o[c]);
        }
        int rej = 63;
        for (int c = 0; c < 3; c++) { const float *p = o[c][0]; float w = p[3], z = ZHALF ? p[2] * 2 - w : p[2]; rej &= (p[0] < -w) | (p[0] > w) << 1 | (p[1] < -w) << 2 | (p[1] > w) << 3 | (z < -w) << 4 | (z > w) << 5; }
        if (rej) continue;
        if (cull) {
            const float *a = o[0][0], *b = o[1][0], *e = o[2][0];
            float cross = (a[0] / a[3] - b[0] / b[3]) * (e[1] / e[3] - b[1] / b[3]) - (a[1] / a[3] - b[1] / b[3]) * (e[0] / e[3] - b[0] / b[3]);
            if ((a[3] < 0) ^ (b[3] < 0) ^ (e[3] < 0)) cross = -cross;
            if (cull == 1 ? cross <= 0 : cross >= 0) continue;
        }
        for (int c = 0; c < 3; c++) { // in the order the plain path writes them
            memcpy(tri + n, o[c][0], 16); n += 4;
            for (int i = 0; i < 2; i++) if (cur->tex[i]) { memcpy(tri + n, o[c][7] + i * 2, 8); n += 2; }
            if (cur->cc.cm.use_fog) { memcpy(tri + n, o[c][8], 16); n += 4; }
            int size = cur->cc.cm.use_alpha ? 4 : 3;
            for (int i = 0; i < cur->inputs; i++) { memcpy(tri + n, o[c][9 + i], size * 4); n += size; }
        }
        sByGpu++; put(tri, n);
    }
}

s32 dynos_tex_import(void **o, void *p, s32 t, void *g, void **h, void *q, s32 *pp, s32 ps) { return 0; }

static uint64_t seed = 12345;
static uint32_t rnd(uint32_t n) { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; return (uint32_t) (seed >> 33) % n; }

static Gfx dl[400000], *g; static Vtx vtx[4096]; static Mtx mtx[64]; static uint8_t tex[8][8192];
static Lights1 lig[8]; static Lights3 lig3;

static void material(void) {
    switch (rnd(14)) {
        case 0: gDPSetCombineMode(g++, G_CC_MODULATERGB, G_CC_MODULATERGB); break;
        case 1: gDPSetCombineMode(g++, G_CC_SHADE, G_CC_SHADE); break;
        case 2: gDPSetCombineMode(g++, G_CC_MODULATEIFADEA, G_CC_MODULATEIFADEA); break;
        case 3: gDPSetCombineMode(g++, G_CC_BLENDRGBFADEA, G_CC_BLENDRGBFADEA); break;
        case 4: gDPSetCombineLERP(g++, TEXEL1, TEXEL0, LOD_FRACTION, TEXEL0, TEXEL1, TEXEL0, LOD_FRACTION, TEXEL0, COMBINED, 0, SHADE, 0, 0, 0, 0, SHADE); break;
        case 5: gDPSetCombineMode(g++, G_CC_MODULATERGBA_PRIM, G_CC_MODULATERGBA_PRIM); break;
        case 6: gDPSetPrimColor(g++, 0, 0, rnd(256), rnd(256), rnd(256), rnd(256)); break;
        case 7: gDPSetEnvColor(g++, rnd(256), rnd(256), rnd(256), rnd(256)); break;
        case 8: gDPSetCycleType(g++, rnd(2) ? G_CYC_2CYCLE : G_CYC_1CYCLE); break;
        case 9: { static const uint32_t rm[][2] = { { G_RM_AA_ZB_OPA_SURF, G_RM_AA_ZB_OPA_SURF2 }, { G_RM_AA_ZB_XLU_SURF, G_RM_AA_ZB_XLU_SURF2 }, { G_RM_FOG_SHADE_A, G_RM_AA_ZB_OPA_SURF2 }, { G_RM_AA_ZB_TEX_EDGE, G_RM_AA_ZB_TEX_EDGE2 }, { G_RM_AA_ZB_OPA_DECAL, G_RM_AA_ZB_OPA_DECAL2 }, { G_RM_FOG_SHADE_A, G_RM_AA_ZB_XLU_SURF2 } };
                  int i = rnd(6); gDPSetRenderMode(g++, rm[i][0], rm[i][1]); } break;
        case 10: gDPSetTextureFilter(g++, rnd(2) ? G_TF_BILERP : G_TF_POINT); break;
        case 11: { int w = 8 << rnd(3), h = 8 << rnd(3);
                   gDPSetTextureImage(g++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 1, tex[rnd(8)]);
                   gDPSetTile(g++, G_IM_FMT_RGBA, G_IM_SIZ_16b, 0, 0, G_TX_LOADTILE, 0, 0, 0, 0, 0, 0, 0);
                   gDPLoadBlock(g++, G_TX_LOADTILE, 0, 0, w * h - 1, 0);
                   gDPSetTile(g++, G_IM_FMT_RGBA, G_IM_SIZ_16b, w / 4, 0, 0, 0, rnd(3), 5, rnd(16), rnd(3), 5, rnd(16));
                   gDPSetTileSize(g++, 0, rnd(3) * 4, rnd(3) * 4, (w - 1) * 4 + rnd(2) * 8, (h - 1) * 4); break; }
        case 12: gDPSetFogColor(g++, rnd(256), rnd(256), rnd(256), 255); break;
        case 13: gDPSetFillColor(g++, rnd(65536)); gDPSetCycleType(g++, G_CYC_FILL); gDPFillRectangle(g++, rnd(100), rnd(100), 100 + rnd(200), 100 + rnd(100)); gDPSetCycleType(g++, G_CYC_1CYCLE); break;
    }
}
static void geometry(void) {
    switch (rnd(8)) {
        case 0: gSPClearGeometryMode(g++, G_CULL_BOTH | G_LIGHTING | G_TEXTURE_GEN | G_CULL_INVERT_EXT); break;
        case 1: gSPSetGeometryMode(g++, G_LIGHTING | (rnd(3) ? 0 : G_TEXTURE_GEN)); { int l = rnd(8); gSPSetLights1(g++, lig[l]); } break;
        case 2: gSPSetGeometryMode(g++, G_ZBUFFER | (rnd(2) ? G_CULL_BACK : G_CULL_FRONT)); break;
        case 3: gSPSetGeometryMode(g++, G_FOG); { int near = 900 + rnd(80); gSPFogPosition(g++, near, 1000); }; break;
        case 4: gSPSetGeometryMode(g++, rnd(4) ? 0 : G_CULL_INVERT_EXT); break;
        case 5: gSPTexture(g++, rnd(65536), rnd(65536), 0, 0, G_ON); break;
        case 7: gSPSetGeometryMode(g++, G_LIGHTING); gSPSetLights3(g++, lig3); break; // too many for the graphics chip
        case 6: gSPMatrix(g++, &mtx[rnd(64)], G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH); break;
    }
}
static void scene(int batches, int tris) {
    g = dl;
    gSPSetGeometryMode(g++, G_FOG); gSPFogPosition(g++, 950, 1000); // without it the amount is whatever was there
    for (int b = 0; b < batches; b++) {
        for (int i = rnd(4); i > 0; i--) material();
        for (int i = rnd(3); i > 0; i--) geometry();
        switch (b ? rnd(5) : 4) {
            case 0: gSPVertex(g++, &vtx[rnd(4000)], 16, rnd(17)); break; // the others keep an older matrix
            case 1: gSPVertex(g++, &vtx[rnd(4000)], 16, 0); geometry(); gSPVertex(g++, &vtx[rnd(4000)], 16, 16); break;
            case 2: break;
            default: gSPVertex(g++, &vtx[rnd(4000)], 32, 0);
        }
        for (int t = 0; t < tris; t++) {
            // three different corners each: one used twice has no area, and rounds either way
            int c[6]; for (int k = 0; k < 6; k += 3) { c[k] = rnd(32); c[k + 1] = (c[k] + 1 + rnd(15)) % 32; c[k + 2] = (c[k] + 16 + rnd(16)) % 32; }
            if (rnd(2)) { gSP1Triangle(g++, c[0], c[1], c[2], 0); }
            else gSP2Triangles(g++, c[0], c[1], c[2], 0, c[3], c[4], c[5], 0);
            if (!rnd(40)) material();
        }
    }
    gSPEndDisplayList(g++);
}

int main(int argc, char **argv) {
    sOut = fopen(argv[1], "wb");
    static struct GfxRenderingAPI api; api.z_is_from_0_to_1 = r_z; api.unload_shader = r_unload; api.load_shader = r_load;
    api.create_and_load_new_shader = r_create; api.lookup_shader = r_lookup; api.shader_get_info = r_info; api.new_texture = r_newtex;
    api.select_texture = r_select; api.upload_texture = r_upload; api.set_sampler_parameters = r_sampler; api.set_depth_test = r_depth;
    api.set_depth_mask = r_mask; api.set_zmode_decal = r_decal; api.set_viewport = r_view; api.set_scissor = r_sciss; api.set_use_alpha = r_alpha; api.draw_triangles = r_draw;
    gfx_rapi = &api; gfx_cc_precomp();
    gfx_current_dimensions = (struct GfxDimensions) { 1280, 720, 16.0f / 9.0f, 0.75f, 0 };
    configFiltering = 1;
    for (int i = 0; i < 4096; i++) {
        Vtx_t *v = &vtx[i].v; for (int k = 0; k < 3; k++) v->ob[k] = (int) rnd(2000) - 1000;
        v->tc[0] = rnd(4096) - 1024; v->tc[1] = rnd(4096) - 1024; for (int k = 0; k < 4; k++) v->cn[k] = rnd(256);
        // as normals no longer than 1, as in real models
        float n[3], l = 0; for (int k = 0; k < 3; k++) { n[k] = (signed char) v->cn[k]; l += n[k] * n[k]; }
        if (l > 126 * 126) for (int k = 0; k < 3; k++) v->cn[k] = (signed char) (n[k] * 126 / sqrtf(l));
    }
    for (int i = 0; i < 64; i++) { float *m = (float *) &mtx[i]; for (int k = 0; k < 12; k++) m[k] = (k & 3) == 3 ? 0 : (int) (rnd(2000) - 1000) / 1000.0f; m[12] = (int) rnd(800) - 400; m[13] = (int) rnd(800) - 400; m[14] = -(float) rnd(4000); m[15] = 1; }
    for (int i = 0; i < 8; i++) { for (int k = 0; k < 3; k++) { lig[i].a.l.col[k] = rnd(128); lig[i].l[0].l.col[k] = rnd(256); lig[i].l[0].l.dir[k] = rnd(256) - 128; } }
    for (int l = 0; l < 3; l++) for (int k = 0; k < 3; k++) { lig3.l[l].l.col[k] = rnd(256); lig3.l[l].l.dir[k] = rnd(256) - 128; }
    for (int i = 0; i < 8; i++) for (int k = 0; k < 8192; k++) tex[i][k] = rnd(256);
    static Mtx proj; float *p = (float *) &proj; p[0] = 1.3f; p[5] = 1.7f; p[10] = -1.01f; p[11] = -1; p[14] = -200; p[15] = 0;
    gfx_sp_reset(); rsp.modelview_matrix_stack_size = 1;
    for (int f = 0; f < 120; f++) {
        gGfxPcResetTex1 = 0; if (f % 7 == 3) { gVertexColor[1] = 200; gLightingColor[0][0] = 100; } else { gVertexColor[1] = 255; gLightingColor[0][0] = 255; }
        gShaderFlagsEnabled = f % 3 != 0;
        scene(120, 24);
        gfx_gpu_begin(); rsx_points_restart();
        gfx_sp_reset(); gfx_sp_matrix(G_MTX_PROJECTION | G_MTX_LOAD, (int32_t *) &proj); gfx_sp_matrix(G_MTX_LOAD, (int32_t *) &mtx[f % 64]);
        gfx_run_dl(dl); gfx_flush();
    }
    fclose(sOut); size_t compared = sTris;
    sTiming = true; seed = 7; scene(700, 40); clock_t a = clock(); for (int i = 0; i < 200; i++) { gfx_gpu_begin(); rsx_points_restart(); gfx_run_dl(dl); gfx_flush(); }
    double messy = (clock() - a) * 1000.0 / CLOCKS_PER_SEC / 200;
    double level[2];
    // like a detailed level: a few materials and matrices, many triangles; then with a blend only the original can do
    for (int odd = 0; odd < 2; odd++) {
    g = dl; if (odd) { gDPSetCombineLERP(g++, TEXEL1, TEXEL0, LOD_FRACTION, TEXEL0, TEXEL1, TEXEL0, LOD_FRACTION, TEXEL0, COMBINED, 0, SHADE, 0, 0, 0, 0, SHADE); } else { gDPSetCombineMode(g++, G_CC_MODULATERGB, G_CC_MODULATERGB); }
    gDPSetCycleType(g++, odd ? G_CYC_2CYCLE : G_CYC_1CYCLE); gSPClearGeometryMode(g++, 0xFFFFFF); gSPSetGeometryMode(g++, G_LIGHTING | G_CULL_BACK | G_ZBUFFER); gSPSetLights1(g++, lig[0]);
    for (int b = 0; b < 2500; b++) {
        if (b % 40 == 0) gSPMatrix(g++, &mtx[rnd(64)], G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH);
        if (b % 16 == 0) gDPSetPrimColor(g++, 0, 0, rnd(256), rnd(256), rnd(256), 255);
        gSPVertex(g++, &vtx[rnd(4000)], 32, 0);
        for (int t = 0; t < 17; t++) gSP2Triangles(g++, rnd(32), rnd(32), rnd(32), 0, rnd(32), rnd(32), rnd(32), 0);
    }
    gSPEndDisplayList(g++);
    a = clock(); for (int i = 0; i < 100; i++) { gfx_gpu_begin(); rsx_points_restart(); gfx_run_dl(dl); gfx_flush(); }
    level[odd] = (clock() - a) * 1000.0 / CLOCKS_PER_SEC / 100; }
    printf("%zu triangles recorded, %zu from the graphics chip; speed: %.2f ms a messy frame, %.2f ms a detailed level, %.2f ms with an odd blend\n", compared, sByGpu, messy, level[0], level[1]);
}
