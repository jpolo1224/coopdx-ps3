// coopdx renderer for the PS3's RSX. Follows gfx_opengl.c call for call; the shaders come from
// rsx_fp.c instead of GLSL.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <rsx/nv40.h>
#include "slow_log.h"
#include "geo_jobs.h"
#include "tex_packs.h"
#include "rsx_video.h"
#include "rsx_fp.h"
#include "rsx_vp.h"
#include "packed_pixels.h"
#ifndef _LANGUAGE_C
#define _LANGUAGE_C
#endif
#include <PR/gbi.h>
#include "pc/configfile.h"
#include "pc/gfx/gfx_cc.h"
#include "pc/gfx/gfx_pc.h"
#include "pc/gfx/gfx_rendering_api.h"

#define FP_POOL_BYTES (2 * 1024 * 1024)
#define VARIANTS 4        // by which of the two textures use 3-point filtering
#define TEXTURE_STEP 512
#define OLD_TEXTURES 1024

// Vertex attribute slots of the vertex program below.
enum { ATTR_POS = 0, ATTR_INPUT1 = 1 /* .. 7 */, ATTR_TEX0 = 8, ATTR_TEX1 = 9, ATTR_FOG = 10, ATTR_INPUT8 = 11 };
enum { CONST_TEX_SIZE = 0, CONST_MISC = 1 };

struct Attr { uint8_t slot, size, offset; };

struct Variant {
    uint32_t generation, offset, control;
    int flags[SHADER_FLAG_MAX];
    float values[SHADER_FLAG_MAX];
};

struct ShaderProgram {
    struct ColorCombiner cc;
    struct CCFeatures features;
    struct Attr attrs[12];
    uint8_t num_attrs, stride; // stride in floats
    uint32_t attr_mask;
    struct Variant variants[VARIANTS];
};

struct Texture {
    void *data;
    gcmTexture tex;
    uint8_t wrap_s, wrap_t;
    bool linear;
    bool gone;            // its memory went to another one: load it again before drawing
    uint32_t bytes, used; // used: the last frame it was drawn in, or found no room
};

static struct ShaderProgram sPrograms[CC_MAX_SHADERS];
static int sNumPrograms, sNextProgram;
static struct ShaderProgram *sProgram;
static struct Texture *sTextures;
static uint32_t sNumTextures, sMaxTextures;
static int sBound[2] = { -1, -1 }, sTile;
static uint32_t sFrame, sDrawsSinceFlush;

static uint32_t *sFpPool;
static uint32_t sFpPoolOffset, sFpUsed, sFpGeneration = 1;

static struct { void *data; uint32_t frame; } sOld[OLD_TEXTURES];
static uint32_t sOldHead, sOldTail;

static struct {
    bool depth_test, depth_write, decal, blend;
    int vx, vy, vw, vh, sx, sy, sw, sh;
    bool dirty_program, dirty_textures;
    uint32_t attr_mask;
    bool points_program;
    int cull;
} sState;

// ---------------------------------------------------------------- raw commands

static uint32_t *begin(uint32_t words) {
    // the library makes room (and wraps the buffer) for its no-ops, which are then overwritten
    rsxSetNopCommand(gRsx, words);
    gRsx->current -= words;
    return gRsx->current;
}
#define METHOD(reg, count) ((uint32_t) (count) << 18 | (reg))

static void set_reg(uint32_t reg, uint32_t value) {
    uint32_t *p = begin(2);
    p[0] = METHOD(reg, 1);
    p[1] = value;
    gRsx->current = p + 2;
}

static void set_constant(uint32_t index, float x, float y, float z, float w) {
    float v[4] = { x, y, z, w };
    uint32_t *p = begin(6);
    p[0] = METHOD(NV40TCL_VP_UPLOAD_CONST_ID, 5);
    p[1] = index;
    memcpy(p + 2, v, 16);
    gRsx->current = p + 6;
}

// ---------------------------------------------------------------- vertex program

enum { V_XYZW = 15, V_XY = 12, V_ZW = 3 }; // x is the high bit here

static void vp_mov(uint32_t *w, int out, int mask, bool constant, int index, int sx, int sy, int sz, int sw, bool last) {
    uint32_t src = (constant ? 3 : 2) | sw << 8 | sz << 10 | sy << 12 | sx << 14;
    uint32_t none = 2 | 3 << 8 | 2 << 10 | 1 << 12;
    w[0] = 3 << 2 | 2 << 4 | 1 << 6 | 7 << 10 | 0x3F << 15 | 1 << 30;
    w[1] = src >> 9 | (constant ? 0 : index) << 8 | (constant ? index : 0) << 12 | 1 << 22;
    w[2] = none >> 11 | none << 6 | (src & 0x1FF) << 23;
    w[3] = last | out << 2 | 0x3F << 7 | mask << 13 | (none & 0x7FF) << 21;
}

#define PLAIN_PROGRAM 0
#define POINTS_PROGRAM 16
#define POINTS_ATTRS (1 << VP_ATTR_POS | 1 << VP_ATTR_COLOR | 1 << VP_ATTR_TEX)

static void set_constants(uint32_t index, const float (*v)[4], uint32_t count) {
    while (count) {
        uint32_t n = count > 8 ? 8 : count, *p = begin(2 + n * 4);
        p[0] = METHOD(NV40TCL_VP_UPLOAD_CONST_ID, 1 + n * 4);
        p[1] = index;
        memcpy(p + 2, v, n * 16);
        gRsx->current = p + 2 + n * 4;
        index += n; v += n; count -= n;
    }
}

static void use_points_program(bool on) {
    if (sState.points_program == on) return;
    sState.points_program = on;
    set_reg(NV40TCL_VP_START_FROM_ID, on ? POINTS_PROGRAM : PLAIN_PROGRAM);
    set_reg(NV40TCL_VP_ATTRIB_EN, on ? POINTS_ATTRS : 0xFFF);
}

static void set_cull(int cull) { // 1 leaves out the front, 2 the back
    if (sState.cull == cull) return;
    sState.cull = cull;
    rsxSetCullFaceEnable(gRsx, cull ? GCM_TRUE : GCM_FALSE);
    if (cull) rsxSetCullFace(gRsx, cull == 1 ? GCM_CULL_FRONT : GCM_CULL_BACK);
}

static void load_points_program(void) {
    static uint32_t code[128][4];
    static int n;
    if (!n) n = rsx_vp_build(code);
    uint32_t *p = begin(2 + n * 5);
    *p++ = METHOD(NV40TCL_VP_UPLOAD_FROM_ID, 1);
    *p++ = POINTS_PROGRAM;
    for (int i = 0; i < n; i++) {
        *p++ = METHOD(NV40TCL_VP_UPLOAD_INST(0), 4);
        memcpy(p, code[i], 16);
        p += 4;
    }
    gRsx->current = p;
    set_constants(VP_CONST_K, gVpK, 2);
}

static void load_vertex_program(void) {
    uint32_t code[16][4];
    int n = 0;
#define IN(out, mask, attr, a, b, c, d) vp_mov(code[n++], out, mask, false, attr, a, b, c, d, false)
    IN(0, V_XYZW, ATTR_POS, 0, 1, 2, 3);
    IN(7, V_XY, ATTR_TEX0, 0, 1, 0, 1);
    IN(7, V_ZW, ATTR_TEX1, 0, 1, 0, 1);
    IN(8, V_XYZW, ATTR_FOG, 0, 1, 2, 3);
    for (int i = 0; i < 6; i++) IN(9 + i, V_XYZW, ATTR_INPUT1 + i, 0, 1, 2, 3);
    IN(1, V_XYZW, ATTR_INPUT1 + 6, 0, 1, 2, 3);
    IN(2, V_XYZW, ATTR_INPUT8, 0, 1, 2, 3);
    vp_mov(code[n++], 15, V_XYZW, true, CONST_TEX_SIZE, 0, 1, 2, 3, false); // TEX8
    vp_mov(code[n++], 6, V_XYZW, true, CONST_MISC, 0, 1, 2, 3, true);       // TEX9
#undef IN
    uint32_t *p = begin(3 + n * 5);
    *p++ = METHOD(NV40TCL_VP_UPLOAD_FROM_ID, 2);
    *p++ = 0;
    *p++ = 0;
    for (int i = 0; i < n; i++) {
        *p++ = METHOD(NV40TCL_VP_UPLOAD_INST(0), 4);
        memcpy(p, code[i], 16);
        p += 4;
    }
    gRsx->current = p;
    set_reg(NV40TCL_VP_ATTRIB_EN, 0xFFF);
    // both colors, TEX8, TEX9 and TEX0 to TEX7
    set_reg(NV40TCL_VP_RESULT_EN, 0x3 | 0x3 << 12 | 0xFF << 14);
    set_reg(NV40TCL_TRANSFORM_TIMEOUT, 0x0020FFFF);
    for (int i = 0; i < 10; i++) set_reg(NV40TCL_TEX_COORD_CONTROL(i), 0); // all four components
}

// ---------------------------------------------------------------- shaders

static void on_fp_pool_full(void) {
    rsx_video_finish();
    sFpUsed = 0;
    sFpGeneration++;
}

static bool build_variant(struct ShaderProgram *prg, struct Variant *v, const struct RsxFpOptions *opt) {
    static struct RsxFp fp;
    if (!rsx_fp_build(&fp, &prg->cc, opt)) {
        printf("rsx: shader %016llx does not fit\n", (unsigned long long) prg->cc.hash);
        return false;
    }
    uint32_t bytes = (fp.num_words * 4 + 127) & ~127;
    if (sFpUsed + bytes > FP_POOL_BYTES) on_fp_pool_full();
    memcpy((uint8_t *) sFpPool + sFpUsed, fp.words, fp.num_words * 4);
    __asm__ volatile("sync");
    v->offset = sFpPoolOffset + sFpUsed;
    v->control = (uint32_t) fp.num_regs << 24 | 1 << 10 | 0x40 | (fp.uses_kill ? NV40TCL_FP_CONTROL_KIL : 0);
    v->generation = sFpGeneration;
    if (opt->flags) {
        memcpy(v->flags, opt->flags, sizeof(v->flags));
        memcpy(v->values, opt->values, sizeof(v->values));
    }
    sFpUsed += bytes;
    return true;
}

static void apply_program(void) {
    struct ShaderProgram *prg = sProgram;
    struct RsxFpOptions opt = { { false, false }, NULL, NULL };
    int which = 0;
    for (int i = 0; i < 2; i++) {
        if (!prg->features.used_textures[i] || sBound[i] < 0) continue;
        opt.three_point[i] = configFiltering == 2 && sTextures[sBound[i]].linear;
        which |= opt.three_point[i] << i;
    }
    bool world = prg->cc.cm.world_geometry;
    if (world) { opt.flags = gShaderFlags; opt.values = gShaderFlagValues; }

    struct Variant *v = &prg->variants[which];
    bool current = v->generation == sFpGeneration;
    if (current && world)
        current = !memcmp(v->flags, gShaderFlags, sizeof(v->flags)) && !memcmp(v->values, gShaderFlagValues, sizeof(v->values));
    if (!current && !build_variant(prg, v, &opt)) return;
    set_reg(NV40TCL_FP_ADDRESS, v->offset | NV40TCL_FP_ADDRESS_DMA0);
    set_reg(NV40TCL_FP_CONTROL, v->control);
}

static void gfx_rsx_load_shader(struct ShaderProgram *prg) {
    sProgram = prg;
    sState.dirty_program = sState.dirty_textures = true;
}

static void gfx_rsx_unload_shader(struct ShaderProgram *prg) {
    if (!prg || prg == sProgram) sProgram = NULL;
}

static void add_attr(struct ShaderProgram *prg, int slot, int size) {
    prg->attrs[prg->num_attrs++] = (struct Attr) { slot, size, prg->stride };
    prg->stride += size;
    prg->attr_mask |= 1u << slot;
}

static struct ShaderProgram *gfx_rsx_create_and_load_new_shader(struct ColorCombiner *cc) {
    struct ShaderProgram *prg = &sPrograms[sNextProgram];
    sNextProgram = (sNextProgram + 1) % CC_MAX_SHADERS;
    if (sNumPrograms < CC_MAX_SHADERS) sNumPrograms++;

    memset(prg, 0, sizeof(*prg));
    prg->cc = *cc;
    gfx_cc_get_features(&prg->cc, &prg->features);
    // the order gfx_pc.c writes them in
    add_attr(prg, ATTR_POS, 4);
    if (prg->features.used_textures[0]) add_attr(prg, ATTR_TEX0, 2);
    if (prg->features.used_textures[1]) add_attr(prg, ATTR_TEX1, 2);
    if (cc->cm.use_fog) add_attr(prg, ATTR_FOG, 4);
    if (cc->cm.light_map) {
        // the light map's coordinates take the place of the second texture's
        if (prg->features.used_textures[1]) prg->num_attrs -= cc->cm.use_fog ? 2 : 1;
        if (prg->features.used_textures[1] && cc->cm.use_fog) prg->attrs[prg->num_attrs++] = (struct Attr) { ATTR_FOG, 4, prg->stride - 4 };
        add_attr(prg, ATTR_TEX1, 2);
    }
    for (int i = 0; i < prg->features.num_inputs; i++)
        add_attr(prg, i < 7 ? ATTR_INPUT1 + i : ATTR_INPUT8, cc->cm.use_alpha ? 4 : 3);
    gfx_rsx_load_shader(prg);
    return prg;
}

static struct ShaderProgram *gfx_rsx_lookup_shader(struct ColorCombiner *cc) {
    for (int i = 0; i < sNumPrograms; i++) if (sPrograms[i].cc.hash == cc->hash) return &sPrograms[i];
    return NULL;
}

static void gfx_rsx_shader_get_info(struct ShaderProgram *prg, uint8_t *num_inputs, bool used_textures[2]) {
    *num_inputs = prg->features.num_inputs;
    used_textures[0] = prg->features.used_textures[0];
    used_textures[1] = prg->features.used_textures[1];
}

// ---------------------------------------------------------------- textures

static void free_old_textures(bool all) {
    while (sOldTail != sOldHead && (all || sFrame - sOld[sOldTail].frame > 2)) {
        rsxFree(sOld[sOldTail].data);
        sOldTail = (sOldTail + 1) % OLD_TEXTURES;
    }
}

static void retire_texture(void *data) { // the GPU may not have drawn with it yet
    uint32_t next = (sOldHead + 1) % OLD_TEXTURES;
    if (next == sOldTail) { rsx_video_finish(); free_old_textures(true); next = (sOldHead + 1) % OLD_TEXTURES; }
    sOld[sOldHead].data = data;
    sOld[sOldHead].frame = sFrame;
    sOldHead = next;
}

static uint32_t sTextureBytes, sTextureLimit; // a limit is only set to test what happens without room

static void drop_texture_data(struct Texture *t) {
    retire_texture(t->data);
    t->data = NULL;
    sTextureBytes -= t->bytes;
}

// Frees at least this much, starting with what has not been drawn for longest; false if nothing is left
static bool drop_oldest(uint32_t bytes) {
    uint32_t freed = 0, count = 0;
    while (freed < bytes) {
        struct Texture *oldest = NULL;
        for (uint32_t i = 0; i < sNumTextures; i++) {
            struct Texture *t = &sTextures[i];
            if (!t->data || (int) i == sBound[0] || (int) i == sBound[1]) continue;
            if (!oldest || sFrame - t->used > sFrame - oldest->used) oldest = t;
        }
        if (!oldest) break;
        drop_texture_data(oldest);
        oldest->gone = true;
        freed += oldest->bytes;
        count++;
    }
    if (count) printf("rsx: dropped %u textures, %u KB, %u KB in use\n", count, freed >> 10, sTextureBytes >> 10);
    rsx_video_finish();
    free_old_textures(true);
    return count > 0;
}

// Memory for a texture's new contents, at the cost of older ones when there is no more
static bool texture_room(struct Texture *t, uint32_t bytes) {
    gSlowTextures++;
    if (t->data) drop_texture_data(t);
    t->gone = false;
    t->used = sFrame;
    while (sTextureLimit && sTextureBytes + bytes > sTextureLimit && drop_oldest(bytes)) {}
    t->data = rsxMemalign(128, bytes);
    if (!t->data) { rsx_video_finish(); free_old_textures(true); t->data = rsxMemalign(128, bytes); }
    // some more than needed, so that the next few do not have to wait for the graphics chip again
    while (!t->data && drop_oldest(bytes > 4 << 20 ? bytes : 4 << 20)) t->data = rsxMemalign(128, bytes);
    if (!t->data) { printf("rsx: no room for a texture of %u KB\n", bytes >> 10); t->bytes = 0; t->gone = true; return false; }
    t->bytes = bytes;
    sTextureBytes += bytes;
    return true;
}

// Whether a texture that was loaded has to be loaded again. One that found no room waits two seconds.
bool gfx_rsx_texture_gone(uint32_t id) {
    struct Texture *t = &sTextures[id];
    return id < sNumTextures && t->gone && (t->bytes || sFrame - t->used > 120);
}

static uint32_t gfx_rsx_new_texture(void) {
    if (sNumTextures == sMaxTextures) {
        struct Texture *grown = realloc(sTextures, (sMaxTextures + TEXTURE_STEP) * sizeof(*grown));
        if (!grown) { printf("rsx: out of memory for textures\n"); return 0; }
        memset(grown + sMaxTextures, 0, TEXTURE_STEP * sizeof(*grown));
        sTextures = grown;
        sMaxTextures += TEXTURE_STEP;
    }
    sTextures[sNumTextures].wrap_s = sTextures[sNumTextures].wrap_t = GCM_TEXTURE_REPEAT;
    return sNumTextures++;
}

static void gfx_rsx_select_texture(int tile, uint32_t id) {
    sTile = tile;
    sBound[tile] = id;
    sState.dirty_textures = true;
}

static void gfx_rsx_upload_texture(const uint8_t *rgba, int width, int height) {
    if (sBound[sTile] < 0 || width <= 0 || height <= 0) return;
    struct Texture *t = &sTextures[sBound[sTile]];
    uint32_t bytes = width * height * 4;
    if (!texture_room(t, bytes)) return;
    if (!unpack_pixels(t->data, rgba, bytes)) memcpy(t->data, rgba, bytes);
    __asm__ volatile("sync");

    memset(&t->tex, 0, sizeof(t->tex));
    t->tex.format = GCM_TEXTURE_FORMAT_A8R8G8B8 | GCM_TEXTURE_FORMAT_LIN;
    t->tex.mipmap = 1;
    t->tex.dimension = GCM_TEXTURE_DIMS_2D;
    t->tex.cubemap = GCM_FALSE;
    // memory holds R G B A where the format expects A R G B
    t->tex.remap = GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT
                 | GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_R_SHIFT
                 | GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_G_SHIFT
                 | GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_B_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_A_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_A << GCM_TEXTURE_REMAP_COLOR_R_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_R << GCM_TEXTURE_REMAP_COLOR_G_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_G << GCM_TEXTURE_REMAP_COLOR_B_SHIFT;
    t->tex.width = width;
    t->tex.height = height;
    t->tex.depth = 1;
    t->tex.pitch = width * 4;
    t->tex.location = GCM_LOCATION_RSX;
    u32 offset;
    rsxAddressToOffset(t->data, &offset);
    t->tex.offset = offset;
    rsxInvalidateTextureCache(gRsx, GCM_INVALIDATE_TEXTURE);
    sState.dirty_textures = true;
}

// A picture from a converted pack file (tex_packs.h): all its levels, already as the RSX reads them
bool gfx_rsx_upload_ps3(const uint8_t *d, uint32_t size) {
    if (sBound[sTile] < 0 || !tex_ps3_is(d, size)) return false;
    struct Texture *t = &sTextures[sBound[sTile]];
    uint32_t bytes = size - TEX_PS3_HEAD;
    if (!texture_room(t, bytes)) return false;
    memcpy(t->data, d + TEX_PS3_HEAD, bytes);
    __asm__ volatile("sync");

    memset(&t->tex, 0, sizeof(t->tex));
    t->tex.format = d[5] ? GCM_TEXTURE_FORMAT_DXT45 : GCM_TEXTURE_FORMAT_DXT1;
    t->tex.format |= 0x80; // the bit every texture format carries
    t->tex.mipmap = d[6];
    t->tex.dimension = GCM_TEXTURE_DIMS_2D;
    t->tex.cubemap = GCM_FALSE;
    t->tex.remap = GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_A_SHIFT
                 | GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_R_SHIFT
                 | GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_G_SHIFT
                 | GCM_TEXTURE_REMAP_TYPE_REMAP << GCM_TEXTURE_REMAP_TYPE_B_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_A << GCM_TEXTURE_REMAP_COLOR_A_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_R << GCM_TEXTURE_REMAP_COLOR_R_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_G << GCM_TEXTURE_REMAP_COLOR_G_SHIFT
                 | GCM_TEXTURE_REMAP_COLOR_B << GCM_TEXTURE_REMAP_COLOR_B_SHIFT;
    t->tex.width = d[8] << 8 | d[9];
    t->tex.height = d[10] << 8 | d[11];
    t->tex.depth = 1;
    t->tex.pitch = 0; // blocks lie one after the other
    t->tex.location = GCM_LOCATION_RSX;
    u32 offset;
    rsxAddressToOffset(t->data, &offset);
    t->tex.offset = offset;
    rsxInvalidateTextureCache(gRsx, GCM_INVALIDATE_TEXTURE);
    sState.dirty_textures = true;
    return true;
}

static uint8_t wrap_mode(uint32_t cm) {
    if (cm & G_TX_CLAMP) return GCM_TEXTURE_CLAMP_TO_EDGE;
    return (cm & G_TX_MIRROR) ? GCM_TEXTURE_MIRRORED_REPEAT : GCM_TEXTURE_REPEAT;
}

static void gfx_rsx_set_sampler_parameters(int tile, bool linear, uint32_t cms, uint32_t cmt) {
    sTile = tile;
    if (sBound[tile] < 0) return;
    struct Texture *t = &sTextures[sBound[tile]];
    t->linear = linear;
    t->wrap_s = wrap_mode(cms);
    t->wrap_t = wrap_mode(cmt);
    sState.dirty_textures = true;
}

static void apply_textures(void) {
    float size[4] = { 1, 1, 1, 1 };
    for (int i = 0; i < 2; i++) {
        struct Texture *t = sBound[i] >= 0 ? &sTextures[sBound[i]] : NULL;
        if (!sProgram->features.used_textures[i] || !t || !t->data) {
            rsxTextureControl(gRsx, i, GCM_FALSE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);
            continue;
        }
        t->used = sFrame;
        // 3-point filtering takes exact texels and blends them in the shader
        uint8_t filter = t->linear && configFiltering != 2 ? GCM_TEXTURE_LINEAR : GCM_TEXTURE_NEAREST;
        rsxLoadTexture(gRsx, i, &t->tex);
        int levels = t->tex.mipmap;
        uint8_t far = levels < 2 ? filter : filter == GCM_TEXTURE_LINEAR ? GCM_TEXTURE_LINEAR_MIPMAP_LINEAR : GCM_TEXTURE_NEAREST_MIPMAP_NEAREST;
        rsxTextureControl(gRsx, i, GCM_TRUE, 0, (levels - 1) << 8, GCM_TEXTURE_MAX_ANISO_1);
        rsxTextureFilter(gRsx, i, 0, far, filter, GCM_TEXTURE_CONVOLUTION_QUINCUNX);
        rsxTextureWrapMode(gRsx, i, t->wrap_s, t->wrap_t, GCM_TEXTURE_CLAMP_TO_EDGE, 0, GCM_TEXTURE_ZFUNC_LESS, 0);
        size[i * 2] = t->tex.width;
        size[i * 2 + 1] = t->tex.height;
    }
    set_constant(CONST_TEX_SIZE, size[0], size[1], size[2], size[3]);
}

// ---------------------------------------------------------------- state

static bool gfx_rsx_z_is_from_0_to_1(void) { return false; }

static void gfx_rsx_set_depth_test(bool on) { sState.depth_test = on; rsxSetDepthTestEnable(gRsx, on); }
static void gfx_rsx_set_depth_mask(bool on) { sState.depth_write = on; rsxSetDepthWriteEnable(gRsx, on); }
static void gfx_rsx_set_use_alpha(bool on) { sState.blend = on; rsxSetBlendEnable(gRsx, on); }

static void gfx_rsx_set_zmode_decal(bool on) {
    sState.decal = on;
    rsxSetPolygonOffsetFillEnable(gRsx, on);
    rsxSetPolygonOffset(gRsx, on ? -2.0f : 0.0f, on ? -2.0f : 0.0f);
}

static void gfx_rsx_set_viewport(int x, int y, int w, int h) {
    sState.vx = x; sState.vy = y; sState.vw = w; sState.vh = h;
    float top = (float) gRsxHeight - y - h;
    float scale[4] = { w * 0.5f, h * -0.5f, 0.5f, 0.0f };
    float offset[4] = { x + w * 0.5f, top + h * 0.5f, 0.5f, 0.0f };
    // The clip rectangle can't go negative; the scale and offset above still place it exactly.
    int cx = x < 0 ? 0 : x, cy = top < 0 ? 0 : (int) top;
    int cw = x + w - cx, ch = (int) top + h - cy;
    rsxSetViewport(gRsx, cx, cy, cw < 0 ? 0 : cw, ch < 0 ? 0 : ch, 0.0f, 1.0f, scale, offset);
}

static void gfx_rsx_set_scissor(int x, int y, int w, int h) {
    sState.sx = x; sState.sy = y; sState.sw = w; sState.sh = h;
    int x0 = x, y0 = (int) gRsxHeight - y - h, x1 = x + w, y1 = y0 + h;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int) gRsxWidth) x1 = gRsxWidth;
    if (y1 > (int) gRsxHeight) y1 = gRsxHeight;
    rsxSetScissor(gRsx, x0, y0, x1 > x0 ? x1 - x0 : 0, y1 > y0 ? y1 - y0 : 0);
}

static void prepare_draw(void) {
    if (sState.dirty_textures) apply_textures();
    if (sState.dirty_program || sState.dirty_textures || sProgram->cc.cm.world_geometry) apply_program();
    if (sProgram->cc.cm.light_map || sState.dirty_program)
        set_constant(CONST_MISC, gVertexColor[0] / 255.0f, gVertexColor[1] / 255.0f, gVertexColor[2] / 255.0f, (float) sFrame);
    sState.dirty_program = sState.dirty_textures = false;
}

static void unbind_attrs(uint32_t used) {
    for (uint32_t off = sState.attr_mask & ~used, i = 0; off; off >>= 1, i++)
        if (off & 1) rsxBindVertexArrayAttrib(gRsx, i, 0, 0, 0, 0, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    sState.attr_mask = used;
}

static void draw_done(void) { // let the GPU start on it while the rest of the frame is being written
    if (++sDrawsSinceFlush >= 16) { rsx_video_submit(); sDrawsSinceFlush = 0; }
}

// The other half of gfx_gpu.h
void rsx_points_block(uint32_t number, const float block[VP_BLOCK_VECTORS][4]) {
    rsx_video_make_room();
    set_constants(VP_CONST_BLOCKS + number * VP_BLOCK_VECTORS, block, VP_BLOCK_VECTORS);
}

void rsx_points_draw(const float draw[VP_DRAW_VECTORS][4], uint32_t base, const uint16_t *indices, uint32_t count, int cull) {
    if (!sProgram || !count) return;
    rsx_video_make_room();
    uint32_t offset, points = rsx_points_offset(base);
    void *dst = rsx_vertex_alloc(count * 2, &offset);
    if (!dst) return;
    memcpy(dst, indices, count * 2);
    __asm__ volatile("sync");

    prepare_draw();
    use_points_program(true);
    set_cull(cull);
    set_constants(VP_CONST_DRAW, draw, VP_DRAW_VECTORS);
    const int stride = RSX_POINT_WORDS * 4;
    unbind_attrs(POINTS_ATTRS);
    rsxBindVertexArrayAttrib(gRsx, VP_ATTR_POS, 0, points, stride, 3, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(gRsx, VP_ATTR_TEX, 0, points + 12, stride, 3, 5 /* shorts as they are */, GCM_LOCATION_RSX);
    rsxBindVertexArrayAttrib(gRsx, VP_ATTR_COLOR, 0, points + 20, stride, 4, 7 /* bytes as they are */, GCM_LOCATION_RSX);
    rsxInvalidateVertexCache(gRsx);
    rsxDrawIndexArray(gRsx, GCM_TYPE_TRIANGLES, offset, count, GCM_INDEX_TYPE_16B, GCM_LOCATION_RSX);
    draw_done();
}

static void gfx_rsx_draw_triangles(float vbo[], size_t len, size_t tris) {
    if (!sProgram || !tris) return;
    rsx_video_make_room();
    uint32_t offset;
    float *dst = rsx_vertex_alloc(len * sizeof(float), &offset);
    if (!dst) return;
    memcpy(dst, vbo, len * sizeof(float));
    __asm__ volatile("sync");

    prepare_draw();
    use_points_program(false);
    set_cull(0);
    for (int i = 0; i < sProgram->num_attrs; i++) {
        const struct Attr *a = &sProgram->attrs[i];
        rsxBindVertexArrayAttrib(gRsx, a->slot, 0, offset + a->offset * 4, sProgram->stride * 4, a->size, GCM_VERTEX_DATA_TYPE_F32, GCM_LOCATION_RSX);
    }
    unbind_attrs(sProgram->attr_mask);
    rsxInvalidateVertexCache(gRsx);
    rsxDrawVertexArray(gRsx, GCM_TYPE_TRIANGLES, 0, tris * 3);
    draw_done();
}

static void gfx_rsx_init(void) {
    FILE *f = fopen("/dev_hdd0/game/COOPDX001/USRDIR/user/texture_limit.txt", "r"); // in MB, for tests
    unsigned limit = 0;
    if (f) { if (fscanf(f, "%u", &limit) == 1) sTextureLimit = limit << 20; fclose(f); }
    sFpPool = rsxMemalign(128, FP_POOL_BYTES);
    if (!sFpPool) { printf("rsx: no memory for shaders\n"); exit(1); }
    u32 offset;
    rsxAddressToOffset(sFpPool, &offset);
    sFpPoolOffset = offset;
}

static void gfx_rsx_on_resize(void) {}

static void gfx_rsx_start_frame(void) {
    sFrame++;
    geo_jobs_frame(false);
    free_old_textures(false);
    rsx_video_begin_frame();
    load_vertex_program();
    load_points_program();
    sState.points_program = false;
    sState.cull = 0;
    rsxSetFrontFace(gRsx, GCM_FRONTFACE_CCW);
    rsxSetColorMask(gRsx, GCM_COLOR_MASK_R | GCM_COLOR_MASK_G | GCM_COLOR_MASK_B | GCM_COLOR_MASK_A);
    rsxSetColorMaskMrt(gRsx, 0);
    rsxSetDepthFunc(gRsx, GCM_LEQUAL);
    rsxSetCullFaceEnable(gRsx, GCM_FALSE);
    rsxSetShadeModel(gRsx, GCM_SHADE_MODEL_SMOOTH);
    rsxSetBlendFunc(gRsx, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA, GCM_SRC_ALPHA, GCM_ONE_MINUS_SRC_ALPHA);
    rsxSetBlendEquation(gRsx, GCM_FUNC_ADD, GCM_FUNC_ADD);
    rsxSetZMinMaxControl(gRsx, 1, 0, 0); // clip at the near and far planes, as OpenGL does
    for (int i = 0; i < 8; i++) rsxSetViewportClip(gRsx, i, gRsxWidth, gRsxHeight);
    for (int i = 2; i < 16; i++) rsxTextureControl(gRsx, i, GCM_FALSE, 0, 0, GCM_TEXTURE_MAX_ANISO_1);

    rsxSetScissor(gRsx, 0, 0, gRsxWidth, gRsxHeight);
    rsxSetDepthWriteEnable(gRsx, GCM_TRUE);
    rsxSetClearColor(gRsx, 0xFF000000);
    rsxSetClearDepthStencil(gRsx, 0xFFFFFF00);
    rsxClearSurface(gRsx, GCM_CLEAR_R | GCM_CLEAR_G | GCM_CLEAR_B | GCM_CLEAR_A | GCM_CLEAR_Z | GCM_CLEAR_S);

    // gfx_pc.c only sends changes, so put back what the last frame left behind
    gfx_rsx_set_depth_test(sState.depth_test);
    gfx_rsx_set_depth_mask(sState.depth_write);
    gfx_rsx_set_zmode_decal(sState.decal);
    gfx_rsx_set_use_alpha(sState.blend);
    if (sState.vw) gfx_rsx_set_viewport(sState.vx, sState.vy, sState.vw, sState.vh);
    if (sState.sw) gfx_rsx_set_scissor(sState.sx, sState.sy, sState.sw, sState.sh);
    sState.dirty_program = sState.dirty_textures = true;
    sState.attr_mask = 0xFFFF;
}

static void gfx_rsx_end_frame(void) {
    geo_jobs_wait(); // the game may change its points after this
    geo_jobs_frame(true);
}
static void gfx_rsx_finish_render(void) {}
static const char *gfx_rsx_get_name(void) { return "RSX"; }
static void gfx_rsx_shutdown(void) { rsx_video_finish(); geo_jobs_stop(); }

struct GfxRenderingAPI gfx_rsx_api = {
    gfx_rsx_z_is_from_0_to_1,
    gfx_rsx_unload_shader,
    gfx_rsx_load_shader,
    gfx_rsx_create_and_load_new_shader,
    gfx_rsx_lookup_shader,
    gfx_rsx_shader_get_info,
    gfx_rsx_new_texture,
    gfx_rsx_select_texture,
    gfx_rsx_upload_texture,
    gfx_rsx_set_sampler_parameters,
    gfx_rsx_set_depth_test,
    gfx_rsx_set_depth_mask,
    gfx_rsx_set_zmode_decal,
    gfx_rsx_set_viewport,
    gfx_rsx_set_scissor,
    gfx_rsx_set_use_alpha,
    gfx_rsx_draw_triangles,
    gfx_rsx_init,
    gfx_rsx_on_resize,
    gfx_rsx_start_frame,
    gfx_rsx_end_frame,
    gfx_rsx_finish_render,
    gfx_rsx_get_name,
    gfx_rsx_shutdown
};
