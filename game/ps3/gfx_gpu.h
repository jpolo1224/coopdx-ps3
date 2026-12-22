// Lets the graphics chip move and light points, included into gfx_pc.c after gfx_quick.h.
// Points go to graphics memory as they are, with the number of a block of constants that holds the matrix,
// lights and fog that were set when they were loaded. Triangles become three numbers each.
// rsx_vp.c does with them what gfx_quick_vertex and gfx_quick_tri1 do on the processor.
#include "rsx_vp.h"

// in gfx_rsx.c
uint32_t rsx_points_generation(void);  // changes when points written earlier are gone
uint32_t rsx_points_used(void);
bool rsx_points_fit(uint32_t count);
void rsx_points_restart(void);
uint32_t *rsx_points_alloc(uint32_t count);
void rsx_points_block(uint32_t number, const float block[VP_BLOCK_VECTORS][4]);
void rsx_points_draw(const float draw[VP_DRAW_VECTORS][4], uint32_t base, const uint16_t *indices, uint32_t count, int cull);

#define GPU_ARCHIVE 64      // blocks remembered here
#define GPU_REUSE 12        // a point's block may be this old; what is older gets a new one
#define GPU_BATCH 20        // new blocks before a draw has to go out. These two together fill VP_BLOCKS
#define GPU_INDICES (3 * 2048)

// two shorts as they lie in memory
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define POINT_SHORTS(a, b) ((uint32_t) (a) << 16 | (b))
#else
#define POINT_SHORTS(a, b) ((uint32_t) (b) << 16 | (a))
#endif

struct GpuSlot {
    const Vtx *source;
    uint32_t at, generation, epoch;
    bool gpu, cpu; // where it can be drawn from
};

// Points that were written, but are not in the slots yet. Most are only ever used through their links.
struct GpuLoad {
    const Vtx *source;
    uint32_t at, generation, epoch;
    uint8_t dest, count;
};
#define GPU_LOADS 32

static struct {
    float block[GPU_ARCHIVE][VP_BLOCK_VECTORS][4], draw[VP_DRAW_VECTORS][4], next_draw[VP_DRAW_VECTORS][4];
    struct GpuSlot slot[MAX_VERTICES + 4];
    uint32_t epoch, batch_epoch, base, count;
    uint16_t index[GPU_INDICES];
    bool dirty, eligible, draw_ok, next_ok, setup_only, setup_used;
    int cull;
    // Each point's number in the current draw, or NO_LINK if gfx_gpu_add has to look at it first.
    // While sGpuFast is set, triangles made of linked points need no other checks.
    uint16_t link[128];
    bool linked;
    struct GpuLoad load[GPU_LOADS];
    int loads;
} sGpu;
#define NO_LINK 0xFFFF

static inline bool gfx_gpu_pending(void) { return sGpu.count != 0; }

static void gfx_gpu_flush(void) {
    sGpuFast = false;
    if (sGpu.count == 0) { return; }
    uint32_t count = sGpu.count;
    sGpu.count = 0;
    rsx_points_draw(sGpu.draw, sGpu.base, sGpu.index, count, sGpu.cull);
}

static void gfx_gpu_new_block(const float block[VP_BLOCK_VECTORS][4]) {
    if (sGpu.count && sGpu.epoch + 1 - sGpu.batch_epoch >= GPU_BATCH) { gfx_flush(); }
    sGpu.epoch++;
    sGpu.linked = sGpuFast = false;
    float (*to)[4] = sGpu.block[sGpu.epoch % GPU_ARCHIVE];
    if (to != block) { memcpy(to, block, sizeof(sGpu.block[0])); }
    rsx_points_block(sGpu.epoch % VP_BLOCKS, to);
}

static void gfx_gpu_refresh(void) {
    sGpu.dirty = false;
    sGpu.eligible = false;
#ifdef NO_GPU // for test/draw_compare.c
    return;
#endif
    const uint32_t mode = rsp.geometry_mode;
    if (mode & (G_FRESNEL_COLOR_EXT | G_FRESNEL_ALPHA_EXT | G_PACKED_NORMALS_EXT | G_LIGHT_MAP_EXT)) { return; }
    if (sOnlyTextureChangeOnAddrChange || rsp.P_matrix[3][3] > 0.5f) { return; } // 2D, placed on exact pixels
    if (gFullbright || le_is_enabled()) { return; }
    const bool lit = mode & G_LIGHTING, gen = lit && (mode & G_TEXTURE_GEN);
    const int lights = lit ? rsp.current_num_lights - 1 : 0;
    if (lights < 0 || lights > 2) { return; }
    if (!lit && (gVertexColor[0] & gVertexColor[1] & gVertexColor[2]) != 255) { return; }
    sGpu.eligible = true;

    float b[VP_BLOCK_VECTORS][4];
    memset(b, 0, sizeof(b));
    const bool half_z = gfx_rapi->z_is_from_0_to_1();
    for (int i = 0; i < 4; i++) {
        const float *m = rsp.MP_matrix[i];
        b[VP_X][i] = m[0] * gfx_current_dimensions.x_adjust_ratio;
        b[VP_Y][i] = m[1];
        b[VP_Z][i] = half_z ? (m[2] + m[3]) * 0.5f : m[2];
        b[VP_W][i] = m[3];
    }
    if (mode & G_FOG) {
        const float k = rsp.fog_mul * gFogIntensity;
        for (int i = 0; i < 3; i++) { b[VP_FOG][i] = rsp.MP_matrix[i][2] * sDepthZMult * k; }
        b[VP_FOG][3] = ((rsp.MP_matrix[3][2] - sDepthZSub) * sDepthZMult + sDepthZAdd) * k;
        b[VP_MISC][2] = rsp.fog_offset;
    }
    b[VP_MISC][0] = rsp.texture_scaling_factor.s / 65536.0f;
    b[VP_MISC][1] = rsp.texture_scaling_factor.t / 65536.0f;
    b[VP_MISC][3] = lit;
    if (lit) {
        if (rsp.lights_changed) { gfx_quick_lights(lights, gen); }
        for (int c = 0; c < 3; c++) {
            for (int i = 0; i < lights; i++) {
                b[VP_DIR0 + i][c] = rsp.current_lights_coeffs[i][c] / 127.0f;
                b[VP_COL0 + i][c] = rsp.current_lights[i].col[c] * gLightingColor[0][c] / (255.0f * 255.0f);
            }
            b[VP_AMBIENT][c] = rsp.current_lights[lights].col[c] * gLightingColor[1][c] / (255.0f * 255.0f);
            if (gen) {
                b[VP_LOOKX][c] = rsp.current_lookat_coeffs[0][c] * rsp.texture_scaling_factor.s / 508.0f;
                b[VP_LOOKY][c] = rsp.current_lookat_coeffs[1][c] * rsp.texture_scaling_factor.t / 508.0f;
            }
        }
        if (gen) {
            b[VP_DIR0][3] = 1;
            b[VP_LOOKX][3] = rsp.texture_scaling_factor.s / 4.0f;
            b[VP_LOOKY][3] = rsp.texture_scaling_factor.t / 4.0f;
        }
    }
    if (sGpu.epoch && !memcmp(sGpu.block[sGpu.epoch % GPU_ARCHIVE], b, sizeof(b))) { return; }
    gfx_gpu_new_block(b);
}

// Puts the last loads into the slots, newest first: what a later one replaced is skipped
static void OPTIMIZE_O3 gfx_gpu_settle_loads(void) {
    bool seen[MAX_VERTICES + 4] = { false };
    while (sGpu.loads > 0) {
        const struct GpuLoad *l = &sGpu.load[--sGpu.loads];
        for (uint32_t i = 0; i < l->count; i++) {
            const uint32_t k = l->dest + i;
            if (seen[k]) { continue; }
            seen[k] = true;
            struct GpuSlot *slot = &sGpu.slot[k];
            slot->source = &l->source[i];
            slot->at = l->at + i;
            slot->generation = l->generation;
            slot->epoch = l->epoch;
            slot->gpu = true;
            slot->cpu = false;
            rsp.loaded_vertices[k].world_geometry = true;
        }
    }
}
static inline void gfx_gpu_settle(void) { if (sGpu.loads) { gfx_gpu_settle_loads(); } }

// Writes points for the graphics chip and returns the number of the first
static uint32_t OPTIMIZE_O3 gfx_gpu_write(const Vtx *vertices, size_t count, uint32_t epoch) {
    if (!rsx_points_fit(count)) {
        gfx_flush();
        rsx_points_restart();
        sGpu.linked = false;
    }
    const uint32_t at = rsx_points_used();
    // A point is a Vtx with its flag replaced by the block's number, and its color two bytes further on
    _Static_assert(sizeof(Vtx) == 24, "a Vtx is three times eight bytes");
    typedef uint64_t __attribute__((may_alias)) Eight;
    const uint64_t number = epoch % VP_BLOCKS * VP_BLOCK_VECTORS;
    const Eight *from = (const Eight *) vertices, *end = from + count * 3;
    Eight *to = (Eight *) rsx_points_alloc(count);
    for (; from < end; from += 3, to += 3) {
        __builtin_prefetch(from + 48); // three lines ahead
        const uint64_t a = from[0], b = from[1], c = from[2];
        to[0] = a;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
        to[1] = (b & ~0xFFFF0000ull) | number << 16;
        to[2] = (c & 0xFFFFull << 48) | (c >> 16 & 0xFFFFFFFFull);
#else
        to[1] = (b & ~(0xFFFFull << 32)) | number << 32;
        to[2] = (c & 0xFFFFull) | (c >> 16 & 0xFFFFFFFFull) << 32;
#endif
    }
    return at;
}

static void gfx_gpu_begin(void) { // points from the last list are not to be read again
    sGpu.loads = 0;
    for (int i = 0; i < MAX_VERTICES + 4; i++) { sGpu.slot[i].gpu = false; }
    sGpu.dirty = true;
    gfx_quick_forget();
}

static bool OPTIMIZE_O3 gfx_gpu_vertex(size_t count, size_t dest, const Vtx *vertices, bool luaVertexColor) {
    if (count == 0 || dest + count > MAX_VERTICES + 4) { return false; }
    if (luaVertexColor && sGpu.dirty) { gfx_gpu_refresh(); }
    struct GpuSlot *slot = &sGpu.slot[dest];
    if (!luaVertexColor || !sGpu.eligible) {
        gfx_gpu_settle();
        for (size_t i = 0; i < count; i++) { slot[i].gpu = false; sGpu.link[dest + i] = NO_LINK; }
        return false;
    }
    const uint32_t at = gfx_gpu_write(vertices, count, sGpu.epoch);
    if (sGpu.linked) {
        uint16_t *link = &sGpu.link[dest];
        const uint32_t first = at - sGpu.base;
        if (first + count <= NO_LINK) { for (size_t i = 0; i < count; i++) { link[i] = first + i; } }
        else { for (size_t i = 0; i < count; i++) { link[i] = NO_LINK; } }
    }
    if (sGpu.loads == GPU_LOADS) { gfx_gpu_settle_loads(); }
    sGpu.load[sGpu.loads++] = (struct GpuLoad) { vertices, at, rsx_points_generation(), sGpu.epoch, dest, count };
    return true;
}

// What the graphics chip does with a point, for a triangle that has to be drawn the other way
static void gfx_gpu_to_cpu(uint8_t i) { // the slots are settled
    struct GpuSlot *s = &sGpu.slot[i];
    if (!s->gpu || s->cpu) { return; }
    struct GfxVertex *d = &rsp.loaded_vertices[i];
    s->cpu = true;
    d->world_geometry = true;
    if (sGpu.epoch - s->epoch >= GPU_ARCHIVE) { d->clip_rej = 0xFF; return; } // its matrix is long gone
    const float (*b)[4] = (const float (*)[4]) sGpu.block[s->epoch % GPU_ARCHIVE];
    const Vtx_t *v = &s->source->v;
    float p[VP_FOG + 1];
    for (int k = VP_X; k <= VP_FOG; k++) { p[k] = v->ob[0] * b[k][0] + v->ob[1] * b[k][1] + v->ob[2] * b[k][2] + b[k][3]; }
    const float w = p[VP_W], z = gfx_rapi->z_is_from_0_to_1() ? p[VP_Z] * 2.0f - w : p[VP_Z];
    d->x = p[VP_X];
    d->y = p[VP_Y];
    d->z = z;
    d->w = w;
    d->clip_rej = (d->x < -w) | (d->x > w) << 1 | (d->y < -w) << 2 | (d->y > w) << 3 | (z < -w) << 4 | (z > w) << 5;
    float winv = 1.0f / (fabsf(w) < 0.001f ? 0.001f : w);
    if (winv < 0.0f) { winv = 32767.0f; }
    float f = p[VP_FOG] * winv + b[VP_MISC][2];
    d->fog_z = f < 0 ? 0 : f > 255 ? 255 : (uint8_t) f;
    d->u = floorf(v->tc[0] * b[VP_MISC][0]);
    d->v = floorf(v->tc[1] * b[VP_MISC][1]);
    d->color.r = v->cn[0];
    d->color.g = v->cn[1];
    d->color.b = v->cn[2];
    d->color.a = v->cn[3];
    if (b[VP_MISC][3] != 0) {
        const float n[3] = { (signed char) v->cn[0], (signed char) v->cn[1], (signed char) v->cn[2] };
        float l0 = n[0] * b[VP_DIR0][0] + n[1] * b[VP_DIR0][1] + n[2] * b[VP_DIR0][2];
        float l1 = n[0] * b[VP_DIR1][0] + n[1] * b[VP_DIR1][1] + n[2] * b[VP_DIR1][2];
        float c[3];
        for (int k = 0; k < 3; k++) {
            c[k] = (b[VP_AMBIENT][k] + (l0 > 0 ? l0 * b[VP_COL0][k] : 0) + (l1 > 0 ? l1 * b[VP_COL1][k] : 0)) * 255.0f + 0.001f;
            if (c[k] > 255.0f) { c[k] = 255.0f; }
        }
        d->color.r = c[0];
        d->color.g = c[1];
        d->color.b = c[2];
        if (b[VP_DIR0][3] != 0) {
            d->u = floorf(n[0] * b[VP_LOOKX][0] + n[1] * b[VP_LOOKX][1] + n[2] * b[VP_LOOKX][2] + b[VP_LOOKX][3]);
            d->v = floorf(n[0] * b[VP_LOOKY][0] + n[1] * b[VP_LOOKY][1] + n[2] * b[VP_LOOKY][2] + b[VP_LOOKY][3]);
        }
    }
}

// The rest of gfx_quick_remember: the same setup, for the graphics chip
static void gfx_gpu_remember(const struct ColorCombiner *comb, int num_inputs, const bool used_textures[2]) {
    const struct CombineMode *cm = &comb->cm;
    sGpu.next_ok = sGpu.setup_used = false;
    if (num_inputs > 4) { return; }
    float (*d)[4] = sGpu.next_draw;
    memset(d, 0, sizeof(sGpu.next_draw));
    for (int j = 0, k = 0; j < 2; j++) {
        if (!used_textures[j]) { continue; }
        d[VP_DRAW_TEX0 + j][0] = sQuick.u_mul[k] * sQuick.u_div[k];
        d[VP_DRAW_TEX0 + j][1] = sQuick.v_mul[k] * sQuick.v_div[k];
        d[VP_DRAW_TEX0 + j][2] = (sQuick.tex_add - sQuick.u_sub[k] * sQuick.u_mul[k]) * sQuick.u_div[k];
        d[VP_DRAW_TEX0 + j][3] = (sQuick.tex_add - sQuick.v_sub[k] * sQuick.v_mul[k]) * sQuick.v_div[k];
        k++;
    }
    int n = 4 + 2 * sQuick.num_tex;
    if (cm->use_fog) {
        memcpy(d[VP_DRAW_FOG], &sQuick.base[n], 12);
        n += 4;
    }
    for (int j = 0; j < num_inputs; j++) {
        float *color = d[VP_DRAW_INPUT + j * 3], *alpha = color + 4, *fixed = color + 8;
        const uint8_t map = comb->shader_input_mapping[j];
        const bool from_alpha = cm->use_alpha && (map == CC_SHADEA || !cm->use_fog);
        if (map == CC_SHADE) {
            color[0] = color[1] = color[2] = 1;
            color[3] = from_alpha;
            fixed[3] = !from_alpha;
        } else if (map == CC_SHADEA) {
            alpha[0] = alpha[1] = alpha[2] = 1;
            alpha[3] = from_alpha;
            fixed[3] = !from_alpha;
        } else {
            memcpy(fixed, &sQuick.base[n], 12);
            fixed[3] = cm->use_alpha ? sQuick.base[n + 3] : 1;
        }
        n += cm->use_alpha ? 4 : 3;
    }
    sGpu.next_ok = true;
}

// Makes the setup just worked out the one to draw with
static void gfx_gpu_use_setup(void) {
    sGpu.draw_ok = sGpu.next_ok;
    sGpu.setup_used = true;
    if (!sGpu.draw_ok) { return; }
    int cull = 0; // 1 leaves out the front, 2 the back
    switch (rsp.geometry_mode & G_CULL_BOTH) {
        case G_CULL_FRONT: cull = 1; break;
        case G_CULL_BACK:  cull = 2; break;
    }
    if (cull && (rsp.geometry_mode & G_CULL_INVERT_EXT)) { cull = 3 - cull; }
    if (cull != sGpu.cull || memcmp(sGpu.draw, sGpu.next_draw, sizeof(sGpu.draw))) {
        gfx_flush();
        sGpu.cull = cull;
        memcpy(sGpu.draw, sGpu.next_draw, sizeof(sGpu.draw));
    }
}

static inline bool gfx_gpu_usable(const struct GpuSlot *s) {
    return s->generation == rsx_points_generation() && sGpu.epoch - s->epoch < GPU_REUSE && s->at >= sGpu.base;
}

static void OPTIMIZE_O3 gfx_gpu_add(uint8_t i1, uint8_t i2, uint8_t i3) {
    struct GpuSlot *s[3] = { &sGpu.slot[i1], &sGpu.slot[i2], &sGpu.slot[i3] };
    if (buf_vbo_len > 0) { gfx_flush(); }
    for (int tries = 0; ; tries++) {
        if (sGpu.count == 0) {
            uint32_t used = rsx_points_used();
            sGpu.base = used > 4096 ? used - 4096 : 0;
            sGpu.batch_epoch = sGpu.epoch;
            sGpu.linked = false;
        }
        bool good = true;
        for (int k = 0; k < 3; k++) {
            if (gfx_gpu_usable(s[k])) { continue; }
            good = false;
            if (sGpu.epoch - s[k]->epoch >= GPU_REUSE) {
                if (sGpu.epoch - s[k]->epoch >= GPU_ARCHIVE - 1) { return; } // its matrix is long gone
                float block[VP_BLOCK_VECTORS][4];
                memcpy(block, sGpu.block[s[k]->epoch % GPU_ARCHIVE], sizeof(block));
                uint32_t old = s[k]->epoch;
                gfx_gpu_new_block(block);
                sGpu.dirty = true; // the newest block is no longer the one for the next points
                for (int l = 0; l < MAX_VERTICES; l++) { // its neighbours are likely to follow
                    if (sGpu.slot[l].gpu && sGpu.slot[l].epoch == old) { sGpu.slot[l].epoch = sGpu.epoch; sGpu.slot[l].generation = 0; }
                }
            }
            const uint32_t epoch = s[k]->epoch;
            s[k]->at = gfx_gpu_write(s[k]->source, 1, epoch);
            s[k]->generation = rsx_points_generation();
            if (sGpu.linked) { sGpu.link[s[k] - sGpu.slot] = s[k]->at - sGpu.base < NO_LINK ? s[k]->at - sGpu.base : NO_LINK; }
        }
        if (good && s[0]->at - sGpu.base < 65535 && s[1]->at - sGpu.base < 65535 && s[2]->at - sGpu.base < 65535) { break; }
        if (good) { gfx_flush(); }
        if (tries > 8) { return; }
    }
    uint16_t *to = &sGpu.index[sGpu.count];
    to[0] = s[0]->at - sGpu.base;
    to[1] = s[1]->at - sGpu.base;
    to[2] = s[2]->at - sGpu.base;
    sGpu.count += 3;
    if (sGpu.count == GPU_INDICES) { gfx_flush(); return; }
    if (!sGpu.linked) {
        for (int i = 0; i < 128; i++) {
            const struct GpuSlot *p = &sGpu.slot[i];
            sGpu.link[i] = i < MAX_VERTICES + 4 && p->gpu && gfx_gpu_usable(p) && p->at - sGpu.base < NO_LINK ? p->at - sGpu.base : NO_LINK;
        }
        sGpu.linked = true;
    }
    sGpuFast = true;
}

// Takes the triangle commands from here on, as long as they are easy. Returns the first one it left.
static Gfx *OPTIMIZE_O3 gfx_gpu_triangles(Gfx *cmd) {
    const uint16_t *link = sGpu.link;
    uint16_t *to = &sGpu.index[sGpu.count], *end = &sGpu.index[GPU_INDICES - 6];
    for (; to < end; cmd++) {
        const uint32_t w0 = cmd->words.w0, opcode = w0 >> 24;
        if (opcode != (uint8_t) G_TRI2 && opcode != (uint8_t) G_TRI1) { break; }
        const uint32_t a = link[w0 >> 17 & 127], b = link[w0 >> 9 & 127], c = link[w0 >> 1 & 127];
        if (a == NO_LINK || b == NO_LINK || c == NO_LINK) { break; }
        if (opcode == (uint8_t) G_TRI2) {
            const uint32_t w1 = cmd->words.w1;
            const uint32_t d = link[w1 >> 17 & 127], e = link[w1 >> 9 & 127], f = link[w1 >> 1 & 127];
            if (d == NO_LINK || e == NO_LINK || f == NO_LINK) { break; }
            to[3] = d;
            to[4] = e;
            to[5] = f;
        }
        to[0] = a;
        to[1] = b;
        to[2] = c;
        to += opcode == (uint8_t) G_TRI2 ? 6 : 3;
    }
    sGpu.count = to - sGpu.index;
    return cmd;
}

static void gfx_sp_tri1(uint8_t vtx1_idx, uint8_t vtx2_idx, uint8_t vtx3_idx);

static inline void OPTIMIZE_O3 gfx_any_tri1(uint8_t i1, uint8_t i2, uint8_t i3) {
    gfx_gpu_settle();
    const struct GpuSlot *s1 = &sGpu.slot[i1], *s2 = &sGpu.slot[i2], *s3 = &sGpu.slot[i3];
    if ((s1->gpu & s2->gpu & s3->gpu) && !sGpuNever) {
        if (!sQuick.ready || sQuick.world_geometry != gShaderFlagsEnabled) {
            gfx_quick_forget();
            sGpu.setup_only = true;
            gfx_sp_tri1(i1, i2, i3);
            sGpu.setup_only = false;
            sGpuNever = !sQuick.ready; // until the material changes
        }
        if (sQuick.ready && !sGpu.setup_used) { gfx_gpu_use_setup(); }
        if (sQuick.ready && sGpu.draw_ok) {
            gfx_gpu_add(i1, i2, i3);
            return;
        }
    }
    if (s1->gpu | s2->gpu | s3->gpu) {
        gfx_gpu_to_cpu(i1);
        gfx_gpu_to_cpu(i2);
        gfx_gpu_to_cpu(i3);
    }
    if (!gfx_quick_tri1(i1, i2, i3)) { gfx_sp_tri1(i1, i2, i3); }
}

// Commands that change nothing about points
static inline bool gfx_gpu_keeps(uint32_t opcode) {
    switch (opcode) {
        case G_VTX: case (uint8_t) G_TRI1: case (uint8_t) G_TRI2: case G_DL: case (uint8_t) G_ENDDL:
        case (uint8_t) G_SETOTHERMODE_L: case (uint8_t) G_SETOTHERMODE_H:
        case G_SETTIMG: case G_LOADBLOCK: case G_LOADTILE: case G_SETTILE: case G_SETTILESIZE: case G_LOADTLUT:
        case G_SETENVCOLOR: case G_SETENVRGB: case G_SETPRIMCOLOR: case G_SETFOGCOLOR: case G_SETFILLCOLOR: case G_SETCOMBINE:
        case G_RDPPIPESYNC: case G_RDPLOADSYNC: case G_RDPTILESYNC: case G_RDPFULLSYNC:
            return true;
        default:
            return false;
    }
}
