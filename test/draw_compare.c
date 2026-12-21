// Draws made-up scenes with gfx_pc.c and records everything it hands to the graphics chip.
// Built twice, with and without the short paths, to compare the two (run-draw-compare.sh).
#include GFX_PC
#include <time.h>

static FILE *sOut;
static bool sTiming;
static void rec(int tag, const void *p, size_t n) { if (sTiming) return; uint32_t h[2] = { tag, n }; fwrite(h, 4, 2, sOut); fwrite(p, 1, n, sOut); }
static void r_int(int tag, int v) { rec(tag, &v, 4); }
struct ShaderProgram { struct ColorCombiner cc; uint8_t inputs; bool tex[2]; } progs[256]; static int nprogs;
static bool r_z(void) { return ZHALF; }
static void r_unload(struct ShaderProgram *p) { (void) p; }
static void r_load(struct ShaderProgram *p) { r_int(1, p - progs); }
static struct ShaderProgram *r_create(struct ColorCombiner *cc) {
    struct ShaderProgram *p = &progs[nprogs++]; p->cc = *cc;
    for (int i = 0; i < SHADER_CMD_LENGTH; i++) {
        int c = cc->shader_commands[i];
        if (c >= SHADER_INPUT_1 && c <= SHADER_INPUT_8 && c - SHADER_INPUT_1 + 1 > p->inputs) p->inputs = c - SHADER_INPUT_1 + 1;
        if (c == SHADER_TEXEL0 || c == SHADER_TEXEL0A) p->tex[0] = true;
        if (c == SHADER_TEXEL1 || c == SHADER_TEXEL1A) p->tex[1] = true;
    }
    r_int(2, nprogs); return p;
}
static struct ShaderProgram *r_lookup(struct ColorCombiner *cc) { for (int i = 0; i < nprogs; i++) if (progs[i].cc.hash == cc->hash) return &progs[i]; return NULL; }
static void r_info(struct ShaderProgram *p, uint8_t *n, bool t[2]) { *n = p->inputs; t[0] = p->tex[0]; t[1] = p->tex[1]; }
static uint32_t r_newtex(void) { static uint32_t n; return ++n; }
static void r_select(int t, uint32_t id) { int v[2] = { t, id }; rec(3, v, 8); }
static void r_upload(const uint8_t *b, int w, int h) { int v[2] = { w, h }; (void) b; rec(4, v, 8); }
static void r_sampler(int t, bool l, uint32_t a, uint32_t b) { int v[4] = { t, l, a, b }; rec(5, v, 16); }
static void r_depth(bool v) { r_int(6, v); }
static void r_mask(bool v) { r_int(7, v); }
static void r_decal(bool v) { r_int(8, v); }
static void r_view(int x, int y, int w, int h) { int v[4] = { x, y, w, h }; rec(9, v, 16); }
static void r_sciss(int x, int y, int w, int h) { int v[4] = { x, y, w, h }; rec(10, v, 16); }
static void r_alpha(bool v) { r_int(11, v); }
static size_t sTris;
static void r_draw(float *b, size_t n, size_t t) { sTris += t; rec(100 + t, b, n * 4); }

s32 dynos_tex_import(void **o, void *p, s32 t, void *g, void **h, void *q, s32 *pp, s32 ps) { return 0; }

static uint64_t seed = 12345;
static uint32_t rnd(uint32_t n) { seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; return (uint32_t) (seed >> 33) % n; }

static Gfx dl[400000], *g; static Vtx vtx[4096]; static Mtx mtx[64]; static uint8_t tex[8][8192];
static Lights1 lig[8];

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
    switch (rnd(7)) {
        case 0: gSPClearGeometryMode(g++, G_CULL_BOTH | G_LIGHTING | G_FOG | G_TEXTURE_GEN | G_CULL_INVERT_EXT); break;
        case 1: gSPSetGeometryMode(g++, G_LIGHTING | (rnd(3) ? 0 : G_TEXTURE_GEN)); { int l = rnd(8); gSPSetLights1(g++, lig[l]); } break;
        case 2: gSPSetGeometryMode(g++, G_ZBUFFER | (rnd(2) ? G_CULL_BACK : G_CULL_FRONT)); break;
        case 3: gSPSetGeometryMode(g++, G_FOG); gSPFogPosition(g++, 900 + rnd(80), 1000); break;
        case 4: gSPSetGeometryMode(g++, rnd(4) ? 0 : G_CULL_INVERT_EXT); break;
        case 5: gSPTexture(g++, rnd(65536), rnd(65536), 0, 0, G_ON); break;
        case 6: gSPMatrix(g++, &mtx[rnd(64)], G_MTX_MODELVIEW | G_MTX_LOAD | G_MTX_NOPUSH); break;
    }
}
static void scene(int batches, int tris) {
    g = dl;
    for (int b = 0; b < batches; b++) {
        for (int i = rnd(4); i > 0; i--) material();
        for (int i = rnd(3); i > 0; i--) geometry();
        gSPVertex(g++, &vtx[rnd(4000)], 32, 0);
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
    }
    for (int i = 0; i < 64; i++) { float *m = (float *) &mtx[i]; for (int k = 0; k < 12; k++) m[k] = (k & 3) == 3 ? 0 : (int) (rnd(2000) - 1000) / 1000.0f; m[12] = (int) rnd(800) - 400; m[13] = (int) rnd(800) - 400; m[14] = -(float) rnd(4000); m[15] = 1; }
    for (int i = 0; i < 8; i++) { for (int k = 0; k < 3; k++) { lig[i].a.l.col[k] = rnd(128); lig[i].l[0].l.col[k] = rnd(256); lig[i].l[0].l.dir[k] = rnd(256) - 128; } }
    static Mtx proj; float *p = (float *) &proj; p[0] = 1.3f; p[5] = 1.7f; p[10] = -1.01f; p[11] = -1; p[14] = -200; p[15] = 0;
    gfx_sp_reset(); rsp.modelview_matrix_stack_size = 1;
    for (int f = 0; f < 120; f++) {
        gGfxPcResetTex1 = 0; if (f % 7 == 3) { gVertexColor[1] = 200; gLightingColor[0][0] = 100; } else { gVertexColor[1] = 255; gLightingColor[0][0] = 255; }
        gShaderFlagsEnabled = f % 3 != 0;
        scene(120, 24);
#ifdef QUICK_MAX_FLOATS
        gfx_quick_forget();
#endif
        gfx_sp_reset(); gfx_sp_matrix(G_MTX_PROJECTION | G_MTX_LOAD, (int32_t *) &proj); gfx_sp_matrix(G_MTX_LOAD, (int32_t *) &mtx[f % 64]);
        gfx_run_dl(dl); gfx_flush();
    }
    fclose(sOut); size_t compared = sTris;
    sTiming = true; seed = 7; scene(700, 40); clock_t a = clock(); for (int i = 0; i < 200; i++) gfx_run_dl(dl); gfx_flush();
    printf("%zu triangles recorded; speed test %.2f ms a frame\n", compared, (clock() - a) * 1000.0 / CLOCKS_PER_SEC / 200);
}
