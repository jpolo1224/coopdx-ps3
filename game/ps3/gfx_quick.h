// Short paths for ordinary points and triangles, included into gfx_pc.c.
// The originals work out the whole drawing state again for every triangle and call out of line for every
// point, which is too much for a PS3 with a detailed model pack. These keep that work until a command
// changes it. Anything unusual (lighting engine, fresnel, light maps, LOD) still takes the original path.

#define QUICK_MAX_FLOATS 26

static struct {
    bool ready;
    bool world_geometry;        // all three points must agree with this, or the state differs
    bool half_z;
    uint8_t num_floats;         // per point
    uint8_t num_tex, num_shade;
    int8_t fog_at;              // where the fog amount goes, -1 for none
    uint8_t tex_at[2];
    struct { uint8_t at; bool rgb, alpha, grey; } shade[8];
    float u_sub[2], v_sub[2], u_mul[2], v_mul[2], tex_add, u_div[2], v_div[2];
    float base[QUICK_MAX_FLOATS]; // everything that is the same for each point
} sQuick;

static float sUnit[256];        // i / 255
static float sSigned[256];      // (signed char) i

static bool sGpuFast, sGpuNever; // see gfx_gpu.h

static inline void gfx_quick_forget(void) { sQuick.ready = sGpuFast = sGpuNever = false; }

static void gfx_quick_init(void) {
    if (sUnit[255] != 0) { return; }
    for (int i = 0; i < 256; i++) {
        sUnit[i] = i / 255.0f;
        sSigned[i] = (signed char) i;
    }
}

static float gfx_quick_shift(int shift) {
    if (shift == 0) { return 1.0f; }
    return shift <= 10 ? 1.0f / (1 << shift) : (float) (1 << (16 - shift));
}

static void gfx_gpu_remember(const struct ColorCombiner *comb, int num_inputs, const bool used_textures[2]);

// Called by the original once it has set everything up for a triangle
static void gfx_quick_remember(const struct ColorCombiner *comb, uint8_t num_inputs, const bool used_textures[2]) {
    const struct CombineMode *cm = &comb->cm;
    sQuick.ready = false;
    if (cm->light_map || num_inputs > 8) { return; }
    gfx_quick_init();

    int n = 4;
    sQuick.num_tex = 0;
    sQuick.tex_add = (rdp.other_mode_h & (3U << G_MDSFT_TEXTFILT)) != G_TF_POINT ? 0.5f : 0.0f;
    for (int j = 0; j < 2; j++) {
        if (!used_textures[j]) { continue; }
        const struct TextureTile *t = &rdp.texture_tile[j];
        int k = sQuick.num_tex++;
        sQuick.tex_at[k] = n;
        sQuick.u_sub[k] = t->uls * 8;
        sQuick.v_sub[k] = t->ult * 8;
        sQuick.u_mul[k] = gfx_quick_shift(t->shifts) / 32.0f;
        sQuick.v_mul[k] = gfx_quick_shift(t->shiftt) / 32.0f;
        sQuick.u_div[k] = 1.0f / (uint32_t) ((t->lrs - t->uls + 4) / 4);
        sQuick.v_div[k] = 1.0f / (uint32_t) ((t->lrt - t->ult + 4) / 4);
        n += 2;
    }

    sQuick.fog_at = -1;
    if (cm->use_fog) {
        sQuick.base[n++] = sUnit[rdp.fog_color.r] * sUnit[gFogColor[0]];
        sQuick.base[n++] = sUnit[rdp.fog_color.g] * sUnit[gFogColor[1]];
        sQuick.base[n++] = sUnit[rdp.fog_color.b] * sUnit[gFogColor[2]];
        sQuick.fog_at = n++;
    }

    sQuick.num_shade = 0;
    for (int j = 0; j < num_inputs; j++) {
        struct RGBA c = { 0 };
        bool shade = false, grey = false;
        switch (comb->shader_input_mapping[j]) {
            case CC_PRIM:   c = rdp.prim_color; break;
            case CC_ENV:    c = rdp.env_color; break;
            case CC_PRIMA:  memset(&c, rdp.prim_color.a, sizeof(c)); break;
            case CC_ENVA:   memset(&c, rdp.env_color.a, sizeof(c)); break;
            case CC_SHADE:  shade = true; break;
            case CC_SHADEA: shade = grey = true; break;
            case CC_LOD:    return; // depends on the triangle
            default: break;
        }
        int size = cm->use_alpha ? 4 : 3;
        if (n + size > QUICK_MAX_FLOATS) { return; }
        if (shade) {
            int k = sQuick.num_shade++;
            sQuick.shade[k].at = n;
            sQuick.shade[k].grey = grey;
            // the point's alpha holds the fog amount when there is fog
            sQuick.shade[k].alpha = cm->use_alpha && (grey || !cm->use_fog);
            if (cm->use_alpha) { sQuick.base[n + 3] = 1.0f; }
        } else {
            sQuick.base[n + 0] = sUnit[c.r];
            sQuick.base[n + 1] = sUnit[c.g];
            sQuick.base[n + 2] = sUnit[c.b];
            if (cm->use_alpha) { sQuick.base[n + 3] = sUnit[c.a]; }
        }
        n += size;
    }

    sQuick.num_floats = n;
    gfx_gpu_remember(comb, num_inputs, used_textures);
    sQuick.half_z = gfx_rapi->z_is_from_0_to_1();
    sQuick.world_geometry = cm->world_geometry;
    sQuick.ready = true;
}

static inline bool gfx_gpu_pending(void);

// Draws the triangle if the last one's setup still holds; false means the original has to do it
static inline bool OPTIMIZE_O3 gfx_quick_tri1(uint8_t i1, uint8_t i2, uint8_t i3) {
#ifdef NO_QUICK // for test/draw_compare.c
    return false;
#endif
    if (!sQuick.ready) { return false; }
    const struct GfxVertex *p[3] = { &rsp.loaded_vertices[i1], &rsp.loaded_vertices[i2], &rsp.loaded_vertices[i3] };
    if (p[0]->clip_rej & p[1]->clip_rej & p[2]->clip_rej) { return true; }

    bool world = gShaderFlagsEnabled && p[0]->world_geometry && p[1]->world_geometry && p[2]->world_geometry;
    if (world != sQuick.world_geometry) { return false; }

    uint32_t cull = rsp.geometry_mode & G_CULL_BOTH;
    if (cull == G_CULL_FRONT || cull == G_CULL_BACK) {
        // The original's test multiplied through by the three w, which saves six divisions
        float x2 = p[1]->x, y2 = p[1]->y, w1 = p[0]->w, w2 = p[1]->w, w3 = p[2]->w;
        if (w1 == 0 || w2 == 0 || w3 == 0) { return false; }
        float side = (p[0]->x * w2 - x2 * w1) * (p[2]->y * w2 - y2 * w3)
                   - (p[0]->y * w2 - y2 * w1) * (p[2]->x * w2 - x2 * w3);
        if (w2 < 0) { side = -side; }
        if (rsp.geometry_mode & G_CULL_INVERT_EXT) { side = -side; }
        if (cull == G_CULL_FRONT ? side <= 0 : side >= 0) { return true; }
    }

    if (gfx_gpu_pending()) { gfx_flush(); }
    const int n = sQuick.num_floats;
    float *out = &buf_vbo[buf_vbo_len];
    for (int i = 0; i < 3; i++, out += n) {
        const struct GfxVertex *v = p[i];
        for (int k = 4; k < n; k++) { out[k] = sQuick.base[k]; }
        float w = v->w;
        out[0] = v->x;
        out[1] = v->y;
        out[2] = sQuick.half_z ? (v->z + w) * 0.5f : v->z;
        out[3] = w;
        for (int k = 0; k < sQuick.num_tex; k++) {
            float *t = out + sQuick.tex_at[k];
            t[0] = ((v->u - sQuick.u_sub[k]) * sQuick.u_mul[k] + sQuick.tex_add) * sQuick.u_div[k];
            t[1] = ((v->v - sQuick.v_sub[k]) * sQuick.v_mul[k] + sQuick.tex_add) * sQuick.v_div[k];
        }
        if (sQuick.fog_at >= 0) { out[sQuick.fog_at] = sUnit[v->fog_z]; }
        for (int k = 0; k < sQuick.num_shade; k++) {
            float *c = out + sQuick.shade[k].at;
            if (sQuick.shade[k].grey) {
                c[0] = c[1] = c[2] = sUnit[v->color.a];
            } else {
                c[0] = sUnit[v->color.r];
                c[1] = sUnit[v->color.g];
                c[2] = sUnit[v->color.b];
            }
            if (sQuick.shade[k].alpha) { c[3] = sUnit[v->color.a]; }
        }
    }
    buf_vbo_len += 3 * n;
    if (++buf_vbo_num_tris == MAX_BUFFERED) { gfx_flush(); }
    return true;
}

static void gfx_quick_lights(int num_lights, bool gen) {
    static const Light_t lookat_x = {{0, 0, 0}, 0, {0, 0, 0}, 0, {0, 127, 0}, 0};
    static const Light_t lookat_y = {{0, 0, 0}, 0, {0, 0, 0}, 0, {127, 0, 0}, 0};
    for (int i = 0; i < num_lights; i++) {
        calculate_normal_dir(&rsp.current_lights[i], rsp.current_lights_coeffs[i], !gen);
    }
    calculate_normal_dir(&lookat_x, rsp.current_lookat_coeffs[0], !gen);
    calculate_normal_dir(&lookat_y, rsp.current_lookat_coeffs[1], !gen);
    rsp.lights_changed = false;
}

// Loads ordinary points; false means the original has to do it
static bool OPTIMIZE_O3 gfx_quick_vertex(size_t count, size_t dest, const Vtx *vertices, bool luaVertexColor) {
#ifdef NO_QUICK
    return false;
#endif
    const uint32_t mode = rsp.geometry_mode;
    if (mode & (G_FRESNEL_COLOR_EXT | G_FRESNEL_ALPHA_EXT | G_PACKED_NORMALS_EXT | G_LIGHT_MAP_EXT)) { return false; }
    if (count == 0 || gFullbright || le_is_enabled()) { return false; }
    const bool lit = mode & G_LIGHTING, gen = lit && (mode & G_TEXTURE_GEN), fog = mode & G_FOG;
    if (!lit && luaVertexColor && (gVertexColor[0] & gVertexColor[1] & gVertexColor[2]) != 255) { return false; }
    gfx_quick_init();

    const int num_lights = lit ? rsp.current_num_lights - 1 : 0;
    float ambient[3] = { 0 }, light[MAX_LIGHTS][3], dir[MAX_LIGHTS][3], look[2][3] = { { 0 } };
    if (lit) {
        if (num_lights < 0 || num_lights > MAX_LIGHTS) { return false; }
        if (rsp.lights_changed) {
            gfx_quick_lights(num_lights, gen);
        }
        for (int c = 0; c < 3; c++) {
            ambient[c] = rsp.current_lights[num_lights].col[c] * sUnit[gLightingColor[1][c]];
            for (int i = 0; i < num_lights; i++) {
                light[i][c] = rsp.current_lights[i].col[c] * sUnit[gLightingColor[0][c]];
                dir[i][c] = rsp.current_lights_coeffs[i][c];
            }
            look[0][c] = rsp.current_lookat_coeffs[0][c];
            look[1][c] = rsp.current_lookat_coeffs[1][c];
        }
    }

    // copies, so the compiler need not read them again after every store
    const float m00 = rsp.MP_matrix[0][0], m01 = rsp.MP_matrix[0][1], m02 = rsp.MP_matrix[0][2], m03 = rsp.MP_matrix[0][3];
    const float m10 = rsp.MP_matrix[1][0], m11 = rsp.MP_matrix[1][1], m12 = rsp.MP_matrix[1][2], m13 = rsp.MP_matrix[1][3];
    const float m20 = rsp.MP_matrix[2][0], m21 = rsp.MP_matrix[2][1], m22 = rsp.MP_matrix[2][2], m23 = rsp.MP_matrix[2][3];
    const float m30 = rsp.MP_matrix[3][0], m31 = rsp.MP_matrix[3][1], m32 = rsp.MP_matrix[3][2], m33 = rsp.MP_matrix[3][3];
    const int scale_s = rsp.texture_scaling_factor.s, scale_t = rsp.texture_scaling_factor.t;
    const float fog_mul = rsp.fog_mul, fog_offset = rsp.fog_offset;
    const float z_sub = sDepthZSub, z_mult = sDepthZMult, z_add = sDepthZAdd, fog_intensity = gFogIntensity;

    struct GfxVertex *d = &rsp.loaded_vertices[dest];
    for (size_t i = 0; i < count; i++, d++) {
        const Vtx_t *v = &vertices[i].v;
        const float ox = v->ob[0], oy = v->ob[1], oz = v->ob[2];
        const float x = gfx_adjust_x_for_aspect_ratio(ox * m00 + oy * m10 + oz * m20 + m30);
        const float y = ox * m01 + oy * m11 + oz * m21 + m31;
        const float z = ox * m02 + oy * m12 + oz * m22 + m32;
        const float w = ox * m03 + oy * m13 + oz * m23 + m33;
        d->x = x;
        d->y = y;
        d->z = z;
        d->w = w;

        short U = v->tc[0] * scale_s >> 16, V = v->tc[1] * scale_t >> 16;
        if (lit) {
            const Vtx_tn *vn = &vertices[i].n;
            const float nx = sSigned[(uint8_t) vn->n[0]], ny = sSigned[(uint8_t) vn->n[1]], nz = sSigned[(uint8_t) vn->n[2]];
            float r = ambient[0], g = ambient[1], b = ambient[2];
            for (int l = 0; l < num_lights; l++) {
                float amount = (nx * dir[l][0] + ny * dir[l][1] + nz * dir[l][2]) / 127.0f;
                if (amount > 0.0f) {
                    r += amount * light[l][0];
                    g += amount * light[l][1];
                    b += amount * light[l][2];
                }
            }
            d->color.r = r > 255.0f ? 255 : (uint8_t) r;
            d->color.g = g > 255.0f ? 255 : (uint8_t) g;
            d->color.b = b > 255.0f ? 255 : (uint8_t) b;
            if (gen) {
                U = (int32_t) (((nx * look[0][0] + ny * look[0][1] + nz * look[0][2]) / 127.0f + 1.0f) / 4.0f * scale_s);
                V = (int32_t) (((nx * look[1][0] + ny * look[1][1] + nz * look[1][2]) / 127.0f + 1.0f) / 4.0f * scale_t);
            }
        } else {
            d->color.r = v->cn[0];
            d->color.g = v->cn[1];
            d->color.b = v->cn[2];
        }
        d->color.a = v->cn[3];
        d->u = U;
        d->v = V;
        d->clip_rej = (x < -w) | (x > w) << 1 | (y < -w) << 2 | (y > w) << 3 | (z < -w) << 4 | (z > w) << 5;
        d->world_geometry = luaVertexColor;

        if (fog) {
            float winv = 1.0f / (fabsf(w) < 0.001f ? 0.001f : w);
            if (winv < 0.0f) { winv = 32767.0f; }
            float f = ((z - z_sub) * z_mult + z_add) * winv * fog_mul * fog_intensity + fog_offset;
            d->fog_z = f < 0 ? 0 : f > 255 ? 255 : (uint8_t) f;
        }
    }
    return true;
}

// Commands that leave the triangle setup alone
static inline bool gfx_quick_keeps(uint32_t opcode) {
    switch (opcode) {
        case G_VTX: case (uint8_t) G_TRI1: case (uint8_t) G_TRI2: case G_MTX: case (uint8_t) G_POPMTX: case G_DL: case (uint8_t) G_ENDDL:
            return true;
        default:
            return false;
    }
}
