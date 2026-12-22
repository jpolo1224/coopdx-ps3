// Turns a PNG picture into the PS3's own compressed format (DXT) with its smaller copies, a few rows
// at a time. Everything it needs is in struct TexCodec, which fits an SPU's 256 KB with room for the
// code; the same file is built for the SPUs, for the PPU (pictures an SPU does not take) and for the
// test on a computer.
//
// Pictures with odd sizes are stretched to the next power of two, which the smaller copies need.
// Not taken: interlaced pictures, less than 8 bits a channel, a colour key, wider or taller than 2048,
// and tiny ones, which look best as they are and take no room.
#ifndef TEX_CODEC_H
#define TEX_CODEC_H

#include <stdint.h>
#include <string.h>

#define TC_MAX_SIDE 2048
#define TC_KEEP_SIDE 1024 // larger pictures start from their first copy that is no larger than this
#define TC_TINY 4096      // pixels: up to 64 by 64
#define TC_LEVELS 12
#define TC_WINDOW 32768
#define TC_IN 16384

enum { TC_OK, TC_UNSUPPORTED, TC_DAMAGED };

struct TexCodecInfo {
    uint16_t width, height;     // of the first level kept
    uint8_t levels, alpha;      // alpha: some pixel is not solid
    uint16_t pad;
    uint32_t bytes;             // all levels, 16 bytes a block
    uint32_t offset[TC_LEVELS]; // of each level
};

struct TexCodecLevel {
    uint8_t *rows; // four rows of RGBA
    int w, h, have, done;
};

struct TexCodec {
    // the caller fills these in: read gives up to n more bytes of the file, write takes finished blocks
    int (*read)(void *user, uint8_t *to, int n);
    void (*write)(void *user, uint32_t offset, const void *from, uint32_t n);
    void *user;
    struct TexCodecInfo info;

    int in_pos, in_len, chunk_left, status, idat, ended;
    uint32_t bits; int nbits;
    int from_width, from_height; // the picture's own size; width and height are the stretched one
    int width, height, depth, type, channels, bpp, row_bytes, y, row_have, skip;
    uint32_t out, used, adler_a, adler_b;
    uint32_t time_rows, time_blocks; // in TC_CLOCK() units: all of tc_row(), and what the levels take of it
    int num_levels; // counting the ones left out
    struct TexCodecLevel level[TC_LEVELS + 2];
    uint8_t *row, *prev;
    uint8_t palette[256][4];
    uint16_t lfast[1024], dfast[1024];
    uint16_t lcount[16], dcount[16], lsym[288], dsym[32];
    uint8_t in[TC_IN] __attribute__((aligned(128)));
    uint8_t window[TC_WINDOW] __attribute__((aligned(128)));
    uint8_t row_mem[2][TC_MAX_SIDE * 8 + 32] __attribute__((aligned(16)));
    uint8_t pixels[TC_MAX_SIDE * 4 * 4 * 2 + 1024] __attribute__((aligned(128)));
    uint8_t wide[3][TC_MAX_SIDE * 4 + 16] __attribute__((aligned(16))); // for stretching: a row as read, and the last two
    uint8_t blocks[TC_KEEP_SIDE / 4 * 16] __attribute__((aligned(128)));
};

// ---------------------------------------------------------------- DXT blocks

static inline int tc_565(const int *c) {
    int r = (c[0] * 31 + 127) / 255, g = (c[1] * 63 + 127) / 255, b = (c[2] * 31 + 127) / 255;
    return r << 11 | g << 5 | b;
}

static inline void tc_unpack_565(int v, int *c) {
    int r = v >> 11, g = v >> 5 & 63, b = v & 31;
    c[0] = r << 3 | r >> 2; c[1] = g << 2 | g >> 4; c[2] = b << 3 | b >> 2;
}

// Four pixels at a time, in a way every compiler here understands; the SPU has nothing smaller anyway.
typedef float tc_f4 __attribute__((vector_size(16)));
typedef int32_t tc_i4 __attribute__((vector_size(16)));
typedef uint32_t tc_u4 __attribute__((vector_size(16)));
typedef uint8_t tc_b16 __attribute__((vector_size(16)));
#define TC_ALL(v) ((tc_f4) { (v), (v), (v), (v) })
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
#define TC_CHANNEL(v, k) ((v) >> (24 - 8 * (k)) & 255) // of pixels read as whole words
#else
#define TC_CHANNEL(v, k) ((v) >> (8 * (k)) & 255)
#endif
#ifdef __SPU__
#include <spu_intrinsics.h>
#define TC_FLOAT(v) ((tc_f4) spu_convtf((vec_uint4) (v), 0))
#else
#define TC_FLOAT(v) __builtin_convertvector((tc_i4) (v), tc_f4)
#endif

#ifdef __clang__
#define TC_EVEN(a, b) __builtin_shufflevector(a, b, 0, 2, 4, 6)
#define TC_ODD(a, b) __builtin_shufflevector(a, b, 1, 3, 5, 7)
#else
#define TC_EVEN(a, b) __builtin_shuffle(a, b, (tc_u4) { 0, 2, 4, 6 })
#define TC_ODD(a, b) __builtin_shuffle(a, b, (tc_u4) { 1, 3, 5, 7 })
#endif

struct TcBlock {
    tc_f4 c[4][4];  // [channel][row]
    tc_i4 seen[4];  // all ones where the pixel is not fully clear
    int px[16][4];
};

#ifndef TC_CLOCK
#define TC_CLOCK() 0 // the SPU program and its test time the parts with it
#endif

static inline tc_f4 tc_pick(tc_i4 mask, tc_f4 yes, tc_f4 no) { return (tc_f4) ((mask & (tc_i4) yes) | (~mask & (tc_i4) no)); }
static inline float tc_sum(tc_f4 v) { return v[0] + v[1] + v[2] + v[3]; }

// picks the nearest of the four colours for every pixel; returns the error
static float tc_match(const struct TcBlock *k, int c0, int c1, tc_i4 which[4]) {
    int p[4][3];
    tc_unpack_565(c0, p[0]); tc_unpack_565(c1, p[1]);
    for (int i = 0; i < 3; i++) {
        p[2][i] = (2 * p[0][i] + p[1][i]) / 3;
        p[3][i] = (p[0][i] + 2 * p[1][i]) / 3;
    }
    tc_f4 best[4], error = TC_ALL(0.0f);
    for (int j = 0; j < 4; j++) {
        tc_f4 r = TC_ALL((float) p[j][0]), g = TC_ALL((float) p[j][1]), b = TC_ALL((float) p[j][2]);
        tc_i4 at = { j, j, j, j };
        for (int y = 0; y < 4; y++) {
            tc_f4 dr = k->c[0][y] - r, dg = k->c[1][y] - g, db = k->c[2][y] - b;
            tc_f4 e = dr * dr * TC_ALL(3.0f) + dg * dg * TC_ALL(6.0f) + db * db;
            if (!j) { best[y] = e; which[y] = at; continue; }
            tc_i4 nearer = (tc_i4) (e < best[y]);
            best[y] = tc_pick(nearer, e, best[y]);
            which[y] = (nearer & at) | (~nearer & which[y]);
        }
    }
    for (int y = 0; y < 4; y++) error += (tc_f4) ((tc_i4) best[y] & k->seen[y]); // nobody sees the colour of a clear pixel
    return tc_sum(error);
}

static inline int tc_clamp(float v) { int i = (int) (v + 0.5f); return v < 0 ? 0 : i > 255 ? 255 : i; }

// the two end colours that suit the chosen indices best (least squares)
static int tc_refit(const struct TcBlock *k, const tc_i4 which[4], int *c0, int *c1) {
    tc_f4 vaa = TC_ALL(0.0f), vab = vaa, vbb = vaa, vx[3] = { vaa, vaa, vaa }, vy[3] = { vaa, vaa, vaa };
    for (int y = 0; y < 4; y++) {
        // index 0, 1, 2, 3 is 3, 0, 2, 1 thirds of the first colour
        tc_i4 w = which[y], one = { 1, 1, 1, 1 }, two = one + one;
        tc_i4 thirds = ((tc_i4) (w == one - one) & (one + two)) | ((tc_i4) (w == two) & two) | ((tc_i4) (w == one + two) & one);
        tc_f4 a = TC_FLOAT(thirds) * TC_ALL(1.0f / 3.0f), b = TC_ALL(1.0f) - a;
        a = (tc_f4) ((tc_i4) a & k->seen[y]); b = (tc_f4) ((tc_i4) b & k->seen[y]);
        vaa += a * a; vab += a * b; vbb += b * b;
        for (int i = 0; i < 3; i++) { vx[i] += a * k->c[i][y]; vy[i] += b * k->c[i][y]; }
    }
    float aa = tc_sum(vaa), ab = tc_sum(vab), bb = tc_sum(vbb), det = aa * bb - ab * ab;
    if (det < 0.01f) return 0;
    det = 1.0f / det;
    int e0[3], e1[3];
    for (int i = 0; i < 3; i++) {
        float x = tc_sum(vx[i]), y = tc_sum(vy[i]);
        e0[i] = tc_clamp((x * bb - y * ab) * det);
        e1[i] = tc_clamp((y * aa - x * ab) * det);
    }
    *c0 = tc_565(e0); *c1 = tc_565(e1);
    return 1;
}

static void tc_color_block(const struct TcBlock *k, uint8_t *out) {
    tc_f4 lo[3], hi[3], total[3], count = TC_ALL(0.0f);
    for (int i = 0; i < 3; i++) { lo[i] = TC_ALL(255.0f); hi[i] = total[i] = TC_ALL(0.0f); }
    for (int y = 0; y < 4; y++) {
        tc_i4 seen = k->seen[y];
        count += (tc_f4) ((tc_i4) TC_ALL(1.0f) & seen);
        for (int i = 0; i < 3; i++) {
            tc_f4 v = k->c[i][y];
            total[i] += (tc_f4) ((tc_i4) v & seen);
            lo[i] = tc_pick(seen & (tc_i4) (v < lo[i]), v, lo[i]);
            hi[i] = tc_pick(seen & (tc_i4) (v > hi[i]), v, hi[i]);
        }
    }
    int c0 = 0, c1 = 0;
    uint32_t indices = 0;
    float n = tc_sum(count);
    if (n > 0) {
        float axis[3];
        tc_f4 mean[3];
        for (int i = 0; i < 3; i++) {
            float l = lo[i][0], h = hi[i][0];
            for (int j = 1; j < 4; j++) { if (lo[i][j] < l) l = lo[i][j]; if (hi[i][j] > h) h = hi[i][j]; }
            axis[i] = h - l;
            float m = tc_sum(total[i]) / n;
            mean[i] = TC_ALL(m);
        }
        int first = 0, last = 0;
        if (axis[0] + axis[1] + axis[2] > 0) {
            tc_f4 v[6];
            for (int i = 0; i < 6; i++) v[i] = TC_ALL(0.0f);
            for (int y = 0; y < 4; y++) {
                tc_f4 r = (tc_f4) ((tc_i4) (k->c[0][y] - mean[0]) & k->seen[y]);
                tc_f4 g = (tc_f4) ((tc_i4) (k->c[1][y] - mean[1]) & k->seen[y]);
                tc_f4 b = (tc_f4) ((tc_i4) (k->c[2][y] - mean[2]) & k->seen[y]);
                v[0] += r * r; v[1] += r * g; v[2] += r * b; v[3] += g * g; v[4] += g * b; v[5] += b * b;
            }
            float cov[6];
            for (int i = 0; i < 6; i++) cov[i] = tc_sum(v[i]);
            // start on the side of the box the colours really follow
            if (cov[1] < 0 && cov[0] >= cov[3]) axis[1] = -axis[1];
            else if (cov[1] < 0) axis[0] = -axis[0];
            if ((cov[3] >= cov[0] ? cov[4] * axis[1] : cov[2] * axis[0]) < 0) axis[2] = -axis[2];
            for (int step = 0; step < 4; step++) {
                float a = axis[0] * cov[0] + axis[1] * cov[1] + axis[2] * cov[2];
                float b = axis[0] * cov[1] + axis[1] * cov[3] + axis[2] * cov[4];
                float c = axis[0] * cov[2] + axis[1] * cov[4] + axis[2] * cov[5];
                float s = (a < 0 ? -a : a) + (b < 0 ? -b : b) + (c < 0 ? -c : c);
                if (s < 1e-3f) break;
                s = 1.0f / s;
                axis[0] = a * s; axis[1] = b * s; axis[2] = c * s;
            }
            float least = 1e30f, most = -1e30f;
            for (int y = 0; y < 4; y++) {
                tc_f4 d = k->c[0][y] * TC_ALL(axis[0]) + k->c[1][y] * TC_ALL(axis[1]) + k->c[2][y] * TC_ALL(axis[2]);
                for (int x = 0; x < 4; x++) {
                    if (!k->seen[y][x]) continue;
                    if (d[x] < least) { least = d[x]; first = y * 4 + x; }
                    if (d[x] > most) { most = d[x]; last = y * 4 + x; }
                }
            }
        } else {
            while (!k->px[first][3]) first++; // one colour all over
            last = first;
        }
        c0 = tc_565(k->px[last]); c1 = tc_565(k->px[first]);
        if (c0 != c1) {
            tc_i4 which[4], with[4];
            float error = tc_match(k, c0, c1, which);
            for (int step = 0; step < 2 && error > 0; step++) {
                int a, b;
                if (!tc_refit(k, which, &a, &b)) break;
                float e = tc_match(k, a, b, with);
                if (e >= error) break;
                error = e; c0 = a; c1 = b;
                for (int y = 0; y < 4; y++) which[y] = with[y];
            }
            for (int y = 0; y < 4; y++) {
                tc_i4 w = which[y];
                indices |= (uint32_t) (w[0] | w[1] << 2 | w[2] << 4 | w[3] << 6) << (y * 8);
            }
        }
    }
    // The first colour is always the larger, so that the block means the same with and without alpha
    if (c0 < c1) { int t = c0; c0 = c1; c1 = t; indices ^= 0x55555555u; }
    if (c0 == c1) indices = 0;
    out[0] = c0; out[1] = c0 >> 8; out[2] = c1; out[3] = c1 >> 8;
    out[4] = indices; out[5] = indices >> 8; out[6] = indices >> 16; out[7] = indices >> 24;
}

static void tc_alpha_block(const int px[16][4], uint8_t *out) {
    int lo = 255, hi = 0, lo_in = 255, hi_in = 0; // _in: without fully clear and fully solid pixels
    for (int i = 0; i < 16; i++) {
        int a = px[i][3];
        if (a < lo) lo = a;
        if (a > hi) hi = a;
        if (a > 0 && a < lo_in) lo_in = a;
        if (a < 255 && a > hi_in) hi_in = a;
    }
    int best_error = 0x7FFFFFFF;
    for (int mode = 0; mode < 2; mode++) {
        int p[8], a0 = hi, a1 = lo;
        if (mode) {
            if (lo > 0 && hi < 255) break;
            if (lo_in > hi_in) { lo_in = 0; hi_in = 255; }
            a0 = lo_in; a1 = hi_in;
        }
        p[0] = a0; p[1] = a1;
        if (a0 > a1) for (int j = 1; j < 7; j++) p[j + 1] = ((7 - j) * a0 + j * a1) / 7;
        else { for (int j = 1; j < 5; j++) p[j + 1] = ((5 - j) * a0 + j * a1) / 5; p[6] = 0; p[7] = 255; }
        int error = 0;
        uint64_t bits = 0;
        for (int i = 0; i < 16; i++) {
            int best = 0x7FFFFFFF, which = 0;
            for (int j = 0; j < 8; j++) {
                int d = px[i][3] - p[j];
                if (d * d < best) { best = d * d; which = j; }
            }
            error += best;
            bits |= (uint64_t) which << (i * 3);
        }
        if (error < best_error) {
            best_error = error;
            out[0] = a0; out[1] = a1;
            for (int j = 0; j < 6; j++) out[2 + j] = bits >> (j * 8);
        }
        if (!error) break;
    }
}

// ---------------------------------------------------------------- the smaller copies

static void tc_level_rows(struct TexCodec *c, int l);

// room for the next row of level l
static inline uint8_t *tc_level_row(struct TexCodec *c, int l) {
    return c->level[l].rows + c->level[l].have * c->level[l].w * 4;
}

static inline void tc_level_added(struct TexCodec *c, int l) {
    struct TexCodecLevel *v = &c->level[l];
    v->have++; v->done++;
    if (v->have != 4) return;
    uint32_t began = l ? 0 : TC_CLOCK(); // the smaller ones run inside the first
    tc_level_rows(c, l);
    if (!l) c->time_blocks += TC_CLOCK() - began;
}

// Two rows make one row of the next copy. Colours count by how solid they are, so that the hidden
// colour of clear pixels does not bleed into edges.
static void tc_halve(const uint8_t *a, const uint8_t *b, int w, uint8_t *to) {
    int x = 0;
    for (; x + 8 <= w; x += 8, a += 32, b += 32, to += 16) {
        const tc_u4 *p = (const tc_u4 *) a, *q = (const tc_u4 *) b;
        const tc_u4 low = { 0xFF00FF, 0xFF00FF, 0xFF00FF, 0xFF00FF }, half = { 0x20002, 0x20002, 0x20002, 0x20002 };
        tc_u4 every = p[0] & p[1] & q[0] & q[1];
        if (TC_CHANNEL(every[0] & every[1] & every[2] & every[3], 3) != 255) break;
        tc_u4 l0 = (p[0] & low) + (q[0] & low), l1 = (p[1] & low) + (q[1] & low);
        tc_u4 h0 = (p[0] >> 8 & low) + (q[0] >> 8 & low), h1 = (p[1] >> 8 & low) + (q[1] >> 8 & low);
        tc_u4 l = TC_EVEN(l0, l1) + TC_ODD(l0, l1) + half, h = TC_EVEN(h0, h1) + TC_ODD(h0, h1) + half;
        *(tc_u4 *) to = (l >> 2 & low) | (h >> 2 & low) << 8;
    }
    for (; x < w; x += 2, a += 8, b += 8, to += 4) {
        int a0 = a[3], a1 = a[7], a2 = b[3], a3 = b[7], sum = a0 + a1 + a2 + a3;
        if (sum == 1020 || sum == 0) {
            for (int k = 0; k < 3; k++) to[k] = (a[k] + a[k + 4] + b[k] + b[k + 4] + 2) >> 2;
        } else {
            for (int k = 0; k < 3; k++) to[k] = (a[k] * a0 + a[k + 4] * a1 + b[k] * a2 + b[k + 4] * a3 + (sum >> 1)) / sum;
        }
        to[3] = (sum + 2) >> 2;
    }
}

static void tc_level_rows(struct TexCodec *c, int l) {
    struct TexCodecLevel *v = &c->level[l];
    int kept = l - c->skip;
    if (kept >= 0) {
        int n = v->w / 4, block_row = (v->done - 1) / 4;
        for (int bx = 0; bx < n; bx++) {
            struct TcBlock k;
            tc_u4 same = { ~0u, ~0u, ~0u, ~0u };
            uint8_t *out = c->blocks + bx * 16;
            for (int y = 0; y < 4; y++) {
                tc_u4 p = *(const tc_u4 *) (v->rows + y * v->w * 4 + bx * 16), a = TC_CHANNEL(p, 3), none = a - a;
                same &= a;
                k.seen[y] = (tc_i4) (a != none);
                for (int i = 0; i < 4; i++) {
                    tc_u4 q = TC_CHANNEL(p, i);
                    k.c[i][y] = TC_FLOAT(q);
                    for (int x = 0; x < 4; x++) k.px[y * 4 + x][i] = q[x];
                }
            }
            if ((same[0] & same[1] & same[2] & same[3]) == 255) {
                out[0] = out[1] = 255; // solid
                memset(out + 2, 0, 6);
            } else {
                c->info.alpha = 1;
                tc_alpha_block(k.px, out);
            }
            tc_color_block(&k, out + 8);
        }
        c->write(c->user, c->info.offset[kept] + block_row * n * 16, c->blocks, n * 16);
    }
    if (l + 1 < c->num_levels) {
        for (int y = 0; y < 4; y += 2) {
            tc_halve(v->rows + y * v->w * 4, v->rows + (y + 1) * v->w * 4, v->w, tc_level_row(c, l + 1));
            tc_level_added(c, l + 1);
        }
    }
    v->have = 0;
}

// ---------------------------------------------------------------- PNG

static int tc_byte(struct TexCodec *c) {
    if (c->in_pos == c->in_len) {
        c->in_len = c->ended ? 0 : c->read(c->user, c->in, TC_IN);
        c->in_pos = 0;
        if (c->in_len <= 0) { c->in_len = 0; c->ended = 1; c->status = TC_DAMAGED; return 0; }
    }
    return c->in[c->in_pos++];
}

static uint32_t tc_be32(struct TexCodec *c) {
    uint32_t v = 0;
    for (int i = 0; i < 4; i++) v = v << 8 | tc_byte(c);
    return v;
}

static void tc_skip(struct TexCodec *c, uint32_t n) { while (n-- && !c->status) tc_byte(c); }

// the next byte of the packed pixels, which may be cut into several chunks
static int tc_data_byte(struct TexCodec *c) {
    while (!c->chunk_left) {
        tc_skip(c, 4); // the finished chunk's check value; the pixels have their own
        uint32_t n = tc_be32(c), type = tc_be32(c);
        if (c->status || type != 0x49444154 || n > 0x7FFFFFFF) { c->status = TC_DAMAGED; return 0; }
        c->chunk_left = n;
    }
    c->chunk_left--;
    return tc_byte(c);
}

static inline void tc_need(struct TexCodec *c, int n) {
    while (c->nbits < n) {
        // past the end there may be nothing left to look ahead at: feed zeros, the check value decides
        int b = c->idat ? tc_data_byte(c) : 0;
        c->bits |= (uint32_t) b << c->nbits;
        c->nbits += 8;
    }
}

static inline uint32_t tc_bits(struct TexCodec *c, int n) {
    if (!n) return 0;
    tc_need(c, n);
    uint32_t v = c->bits & ((1u << n) - 1);
    c->bits >>= n; c->nbits -= n;
    return v;
}

static int tc_codes(const uint8_t *len, int n, uint16_t *count, uint16_t *sym, uint16_t *fast) {
    uint16_t at[16];
    int left = 1;
    memset(count, 0, 16 * sizeof(*count));
    for (int i = 0; i < n; i++) count[len[i]]++;
    count[0] = 0;
    for (int i = 1; i < 16; i++) { left = left * 2 - count[i]; if (left < 0) return 0; }
    at[1] = 0;
    for (int i = 1; i < 15; i++) at[i + 1] = at[i] + count[i];
    for (int i = 0; i < n; i++) if (len[i]) sym[at[len[i]]++] = i;
    // codes of up to 10 bits are looked up in one step
    memset(fast, 0, 1024 * sizeof(*fast));
    int code = 0, k = 0;
    for (int l = 1; l <= 10; l++, code <<= 1) {
        for (int i = 0; i < count[l]; i++, code++, k++) {
            int r = 0;
            for (int b = 0; b < l; b++) r |= (code >> b & 1) << (l - 1 - b);
            for (; r < 1024; r += 1 << l) fast[r] = l << 12 | sym[k];
        }
    }
    return 1;
}

static inline int tc_symbol(struct TexCodec *c, const uint16_t *count, const uint16_t *sym, const uint16_t *fast) {
    // Only bytes that are really needed are taken: what follows the pixels is not part of them
    int have = c->nbits;
    if (have < 10 && c->chunk_left >= 2 && c->in_len - c->in_pos >= 2) { tc_need(c, 10); have = c->nbits; }
    int f = fast[c->bits & 1023];
    if (f && (f >> 12) <= have) { c->bits >>= f >> 12; c->nbits -= f >> 12; return f & 0xFFF; }
    int code = 0, first = 0, index = 0;
    for (int l = 1; l < 16; l++) {
        code |= tc_bits(c, 1);
        int n = count[l];
        if (code - n < first) return sym[index + (code - first)];
        index += n; first = (first + n) << 1; code <<= 1;
    }
    c->status = TC_DAMAGED;
    return 0;
}

static inline int tc_paeth(int a, int b, int c) {
    int p = b - c, q = a - c, r = p + q;
    if (p < 0) p = -p;
    if (q < 0) q = -q;
    if (r < 0) r = -r;
    return p <= q && p <= r ? a : q <= r ? b : c;
}

// linear stretching; positions count in 1/256 of a pixel
static inline int tc_place(int at, int from, int to) {
    int p = (int) (((2 * at + 1) * (int64_t) from * 128) / to) - 128;
    return p < 0 ? 0 : p > (from - 1) * 256 ? (from - 1) * 256 : p;
}

static void tc_mix(const uint8_t *a, const uint8_t *b, int f, uint8_t *to) {
    int wa = a[3] * (256 - f), wb = b[3] * f, sum = wa + wb;
    if (a[3] == b[3] || !sum) { wa = 256 - f; wb = f; sum = 256; }
    for (int k = 0; k < 3; k++) to[k] = (a[k] * wa + b[k] * wb + (sum >> 1)) / sum;
    to[3] = (a[3] * (256 - f) + b[3] * f + 128) >> 8;
}

static void tc_stretch(struct TexCodec *c, int y) {
    uint8_t *wide = c->wide[1 + (y & 1)];
    for (int x = 0; x < c->width; x++) {
        int p = tc_place(x, c->from_width, c->width), i = p >> 8, j = i + 1 < c->from_width ? i + 1 : i;
        tc_mix(c->wide[0] + i * 4, c->wide[0] + j * 4, p & 255, wide + x * 4);
    }
    while (c->level[0].done < c->height) {
        int p = tc_place(c->level[0].done, c->from_height, c->height), i = p >> 8, j = p & 255 ? i + 1 : i;
        if (j > y) break;
        const uint8_t *a = c->wide[1 + (i & 1)], *b = c->wide[1 + (j & 1)];
        uint8_t *to = tc_level_row(c, 0);
        for (int x = 0; x < c->width * 4; x += 4) tc_mix(a + x, b + x, p & 255, to + x);
        tc_level_added(c, 0);
    }
}

// Rows of 3 and 4 byte pixels, by far the most common, are worked on as whole pixels: one of 3 bytes
// first gets an empty fourth. Every channel is filtered by itself, so that changes nothing for the rest.
static inline uint32_t tc_add_bytes(uint32_t a, uint32_t b) { return ((a & 0x7F7F7F7F) + (b & 0x7F7F7F7F)) ^ ((a ^ b) & 0x80808080); }
#ifdef __SPU__
static inline tc_i4 tc_spread(uint32_t v) {
    const vec_uchar16 to = { 128, 128, 128, 0, 128, 128, 128, 1, 128, 128, 128, 2, 128, 128, 128, 3 };
    vec_uint4 w = spu_promote(v, 0);
    return (tc_i4) spu_shuffle(w, w, to);
}
static inline uint32_t tc_gather(tc_i4 v) { // the lowest byte of each
    const vec_uchar16 to = { 3, 7, 11, 15, 3, 7, 11, 15, 3, 7, 11, 15, 3, 7, 11, 15 };
    return spu_extract((vec_uint4) spu_shuffle((vec_uint4) v, (vec_uint4) v, to), 0);
}
#else
static inline tc_i4 tc_spread(uint32_t v) { return (tc_i4) { v & 255, v >> 8 & 255, v >> 16 & 255, v >> 24 }; }
static inline uint32_t tc_gather(tc_i4 v) { return (v[0] & 255) | (v[1] & 255) << 8 | (v[2] & 255) << 16 | (uint32_t) (v[3] & 255) << 24; }
#endif

#ifdef __clang__
#define TC_BYTES(a, b, ...) __builtin_shufflevector(a, b, __VA_ARGS__)
#else
#define TC_BYTES(a, b, ...) __builtin_shuffle(a, b, (tc_b16) { __VA_ARGS__ })
#endif

// in place, from the end; pixels are rounded up to 16, which the buffer has room for
static void tc_widen(uint8_t *row, int pixels) {
    const tc_b16 keep = { 255, 255, 255, 0, 255, 255, 255, 0, 255, 255, 255, 0, 255, 255, 255, 0 };
    for (int k = (pixels + 15) / 16 - 1; k >= 0; k--) {
        const tc_b16 *from = (const tc_b16 *) (row + k * 48);
        tc_b16 *to = (tc_b16 *) (row + k * 64), a = from[0], b = from[1], c = from[2];
        to[0] = TC_BYTES(a, b, 0, 1, 2, 0, 3, 4, 5, 0, 6, 7, 8, 0, 9, 10, 11, 0) & keep;
        to[1] = TC_BYTES(a, b, 12, 13, 14, 0, 15, 16, 17, 0, 18, 19, 20, 0, 21, 22, 23, 0) & keep;
        to[2] = TC_BYTES(b, c, 8, 9, 10, 0, 11, 12, 13, 0, 14, 15, 16, 0, 17, 18, 19, 0) & keep;
        to[3] = TC_BYTES(c, c, 4, 5, 6, 0, 7, 8, 9, 0, 10, 11, 12, 0, 13, 14, 15, 0) & keep;
    }
}

static int tc_filter_pixels(uint32_t *r, const uint32_t *p, int n, int filter) {
    uint32_t left = 0;
    switch (filter) {
        case 0: return 1;
        case 1:
            for (int i = 0; i < n; i++) r[i] = left = tc_add_bytes(r[i], left);
            return 1;
        case 2: {
            tc_u4 *to = (tc_u4 *) r;
            const tc_u4 *up = (const tc_u4 *) p, low = { 0x7F7F7F7F, 0x7F7F7F7F, 0x7F7F7F7F, 0x7F7F7F7F };
            for (int i = 0; i < (n + 3) / 4; i++) to[i] = ((to[i] & low) + (up[i] & low)) ^ ((to[i] ^ up[i]) & ~low);
            return 1;
        }
        case 3:
            for (int i = 0; i < n; i++) {
                uint32_t a = left, b = p[i];
                r[i] = left = tc_add_bytes(r[i], (a & b) + ((a ^ b) >> 1 & 0x7F7F7F7F));
            }
            return 1;
        case 4: {
            tc_i4 a = { 0, 0, 0, 0 }, corner = a;
            for (int i = 0; i < n; i++) {
                tc_i4 up = tc_spread(p[i]);
                tc_i4 x = up - corner, y = a - corner, z = x + y, sx = x >> 31, sy = y >> 31, sz = z >> 31;
                x = (x ^ sx) - sx; y = (y ^ sy) - sy; z = (z ^ sz) - sz;
                tc_i4 not_left = (tc_i4) (x > y) | (tc_i4) (x > z), not_up = (tc_i4) (y > z);
                tc_i4 from = (a & ~not_left) | (not_left & ((up & ~not_up) | (corner & not_up)));
                uint32_t v = tc_add_bytes(r[i], tc_gather(from));
                r[i] = v;
                a = tc_spread(v);
                corner = up;
            }
            return 1;
        }
    }
    return 0;
}

static void tc_row(struct TexCodec *c) {
    uint8_t *r = c->row + 1, *p = c->prev + 1;
    int n = c->row_bytes, b = c->bpp, i;
    int stretch = c->from_width != c->width || c->from_height != c->height;
    uint8_t *to = stretch ? c->wide[0] : tc_level_row(c, 0);
    if (c->depth == 8 && (b == 3 || b == 4)) {
        if (b == 3) tc_widen(r, c->from_width);
        if (!tc_filter_pixels((uint32_t *) r, (const uint32_t *) p, c->from_width, c->row[0])) { c->status = TC_DAMAGED; return; }
        const tc_b16 solid = { 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0, 255 }, as_is = { 0 };
        const tc_b16 *from = (const tc_b16 *) r, add = b == 3 ? solid : as_is;
        for (i = 0; i < (c->from_width + 3) / 4; i++) ((tc_b16 *) to)[i] = from[i] | add;
        goto done;
    }
    switch (c->row[0]) {
        case 0: break;
        case 1: for (i = b; i < n; i++) r[i] += r[i - b]; break;
        case 2: for (i = 0; i < n; i++) r[i] += p[i]; break;
        case 3: for (i = 0; i < b; i++) r[i] += p[i] >> 1;
                for (; i < n; i++) r[i] += (r[i - b] + p[i]) >> 1;
                break;
        case 4: for (i = 0; i < b; i++) r[i] += p[i];
                for (; i < n; i++) r[i] += tc_paeth(r[i - b], p[i], p[i - b]);
                break;
        default: c->status = TC_DAMAGED; return;
    }
    int s = c->depth >> 3; // of 16 bits the high 8 come first
    for (int x = 0; x < c->from_width; x++, r += b, to += 4) {
        switch (c->type) {
            case 0: to[0] = to[1] = to[2] = r[0]; to[3] = 255; break;
            case 2: to[0] = r[0]; to[1] = r[s]; to[2] = r[2 * s]; to[3] = 255; break;
            case 3: memcpy(to, c->palette[r[0]], 4); break;
            case 4: to[0] = to[1] = to[2] = r[0]; to[3] = r[s]; break;
            case 6: to[0] = r[0]; to[1] = r[s]; to[2] = r[2 * s]; to[3] = r[3 * s]; break;
        }
    }
done:
    r = c->row; c->row = c->prev; c->prev = r;
    c->y++;
    if (stretch) tc_stretch(c, c->y - 1);
    else tc_level_added(c, 0);
}

// hands what the window has gained to the rows
static void tc_flush(struct TexCodec *c) {
    while (c->used != c->out && !c->status) {
        int at = c->used & (TC_WINDOW - 1), n = c->out - c->used;
        if (n > TC_WINDOW - at) n = TC_WINDOW - at;
        if (c->y == c->from_height) { c->status = TC_DAMAGED; return; }
        if (n > c->row_bytes + 1 - c->row_have) n = c->row_bytes + 1 - c->row_have;
        const uint8_t *from = c->window + at;
        memcpy(c->row + c->row_have, from, n);
        uint32_t a = c->adler_a, b = c->adler_b;
        for (int i = 0; i < n;) {
            int stop = i + 3800 < n ? i + 3800 : n;
            for (; i < stop; i++) { a += from[i]; b += a; }
            a %= 65521; b %= 65521;
        }
        c->adler_a = a; c->adler_b = b;
        c->used += n;
        c->row_have += n;
        if (c->row_have == c->row_bytes + 1) {
            uint32_t began = TC_CLOCK();
            c->row_have = 0;
            tc_row(c);
            c->time_rows += TC_CLOCK() - began;
        }
    }
}

static void tc_inflate(struct TexCodec *c) {
    static const uint16_t lbase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
    static const uint8_t lbits[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
    static const uint16_t dbase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };
    static const uint8_t order[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    const uint32_t mask = TC_WINDOW - 1;
    int head = tc_data_byte(c) << 8;
    head |= tc_data_byte(c);
    if ((head & 0xF20) != 0x800 && ((head >> 8 & 15) != 8 || (head & 0x20))) { c->status = TC_DAMAGED; return; }
    int last;
    do {
        last = tc_bits(c, 1);
        int kind = tc_bits(c, 2);
        if (kind == 0) {
            tc_bits(c, c->nbits & 7);
            // up to two whole bytes may be held already; these four use them up
            int n = tc_bits(c, 16), m = tc_bits(c, 16);
            if ((n ^ m) != 0xFFFF) { c->status = TC_DAMAGED; return; }
            while (n-- && !c->status) {
                c->window[c->out++ & mask] = tc_data_byte(c);
                if (c->out - c->used >= 8192) tc_flush(c);
            }
            continue;
        }
        if (kind == 3) { c->status = TC_DAMAGED; return; }
        uint8_t len[320];
        int nl = 288, nd = 30;
        if (kind == 1) {
            memset(len, 8, 144); memset(len + 144, 9, 112); memset(len + 256, 7, 24); memset(len + 280, 8, 8);
            memset(len + 288, 5, 30);
        } else {
            nl = tc_bits(c, 5) + 257; nd = tc_bits(c, 5) + 1;
            int nc = tc_bits(c, 4) + 4, n = 0;
            if (nl > 286 || nd > 30) { c->status = TC_DAMAGED; return; }
            memset(len, 0, 19);
            for (int i = 0; i < nc; i++) len[order[i]] = tc_bits(c, 3);
            if (!tc_codes(len, 19, c->lcount, c->lsym, c->lfast)) { c->status = TC_DAMAGED; return; }
            while (n < nl + nd && !c->status) {
                int s = tc_symbol(c, c->lcount, c->lsym, c->lfast);
                if (s < 16) { len[n++] = s; continue; }
                int v = 0, r;
                if (s == 16) { if (!n) { c->status = TC_DAMAGED; return; } v = len[n - 1]; r = 3 + tc_bits(c, 2); }
                else if (s == 17) r = 3 + tc_bits(c, 3);
                else r = 11 + tc_bits(c, 7);
                if (n + r > nl + nd) { c->status = TC_DAMAGED; return; }
                while (r--) len[n++] = v;
            }
            if (c->status) return;
        }
        if (!tc_codes(len, nl, c->lcount, c->lsym, c->lfast) || !tc_codes(len + nl, nd, c->dcount, c->dsym, c->dfast)) { c->status = TC_DAMAGED; return; }
        while (!c->status) {
            int s = tc_symbol(c, c->lcount, c->lsym, c->lfast);
            if (s < 256) c->window[c->out++ & mask] = s;
            else if (s == 256) break;
            else {
                s -= 257;
                if (s > 28) { c->status = TC_DAMAGED; return; }
                int n = lbase[s] + tc_bits(c, lbits[s]);
                int d = tc_symbol(c, c->dcount, c->dsym, c->dfast);
                if (d > 29) { c->status = TC_DAMAGED; return; }
                uint32_t dist = dbase[d] + tc_bits(c, d < 4 ? 0 : d / 2 - 1);
                if (dist > c->out) { c->status = TC_DAMAGED; return; }
                uint32_t from = c->out - dist, to = c->out;
                for (int i = 0; i < n; i++) c->window[to++ & mask] = c->window[from++ & mask];
                c->out = to;
            }
            if (c->out - c->used >= 8192) tc_flush(c);
        }
    } while (!last && !c->status);
    tc_flush(c);
    if (c->status) return;
    // whole bytes may be held already
    uint32_t check = 0;
    tc_bits(c, c->nbits & 7);
    for (int i = 0; i < 4; i++) check = check << 8 | tc_bits(c, 8);
    if (!c->status && (c->y != c->from_height || check != (c->adler_b << 16 | c->adler_a))) c->status = TC_DAMAGED;
}

// ---------------------------------------------------------------- one picture

// The size and place of every level, from the size of the picture. 0 if it is not one we take.
static int tc_layout(struct TexCodec *c) {
    int w = c->width, h = c->height, used = 0;
    if (w < 1 || h < 1 || w > TC_MAX_SIDE || h > TC_MAX_SIDE) return 0;
    c->skip = 0;
    while ((w >> c->skip) > TC_KEEP_SIDE || (h >> c->skip) > TC_KEEP_SIDE) c->skip++;
    for (c->num_levels = 0; c->num_levels < TC_LEVELS + 1; c->num_levels++) {
        // blocks are 4 by 4, so the copies stop there
        if (w < 4 || h < 4) break;
        struct TexCodecLevel *v = &c->level[c->num_levels];
        v->rows = c->pixels + used;
        v->w = w; v->h = h; v->have = v->done = 0;
        used += w * 4 * 4;
        if (c->num_levels >= c->skip) {
            c->info.offset[c->num_levels - c->skip] = c->info.bytes;
            c->info.bytes += w * h;
        }
        w >>= 1; h >>= 1;
    }
    if (c->num_levels <= c->skip) return 0;
    c->info.levels = c->num_levels - c->skip;
    c->info.width = c->width >> c->skip;
    c->info.height = c->height >> c->skip;
    return 1;
}

static int tc_convert(struct TexCodec *c) {
    static const uint8_t sign[8] = { 0x89, 'P', 'N', 'G', 13, 10, 26, 10 };
    static const uint8_t channels[7] = { 1, 0, 3, 1, 2, 0, 4 };
    memset(&c->info, 0, sizeof(c->info));
    c->in_pos = c->in_len = c->chunk_left = c->status = c->idat = c->ended = c->nbits = 0;
    c->y = c->row_have = 0;
    c->time_rows = c->time_blocks = 0;
    c->bits = c->out = c->used = c->adler_b = 0;
    c->adler_a = 1;
    c->row = c->row_mem[0] + 15; c->prev = c->row_mem[1] + 15; // the pixels after the filter byte are aligned
    for (int i = 0; i < 8; i++) if (tc_byte(c) != sign[i]) return TC_DAMAGED;
    if (tc_be32(c) != 13 || tc_be32(c) != 0x49484452) return TC_DAMAGED;
    uint32_t w = tc_be32(c), h = tc_be32(c);
    c->depth = tc_byte(c); c->type = tc_byte(c);
    int method = tc_byte(c) | tc_byte(c), interlace = tc_byte(c);
    tc_skip(c, 4);
    if (c->status) return c->status;
    if (w > TC_MAX_SIDE || h > TC_MAX_SIDE || method || interlace || c->type > 6 || !channels[c->type]
        || (c->depth != 8 && (c->depth != 16 || c->type == 3))) return TC_UNSUPPORTED;
    if (!w || !h || w * h <= TC_TINY) return TC_UNSUPPORTED;
    c->from_width = w; c->from_height = h;
    for (c->width = 4; c->width < (int) w; c->width *= 2) {}
    for (c->height = 4; c->height < (int) h; c->height *= 2) {}
    c->bpp = channels[c->type] * c->depth / 8;
    c->row_bytes = w * c->bpp;
    if (!tc_layout(c)) return TC_UNSUPPORTED;
    memset(c->prev, 0, c->row_bytes + 1);
    memset(c->prev + 1, 0, w * 4);
    memset(c->palette, 255, sizeof(c->palette));
    for (;;) {
        uint32_t n = tc_be32(c), type = tc_be32(c);
        if (c->status || n > 0x7FFFFFFF) return TC_DAMAGED;
        if (type == 0x49444154) { c->chunk_left = n; break; }
        if (type == 0x49454E44) return TC_DAMAGED;
        if (type == 0x504C5445 && n <= 768) {
            for (uint32_t i = 0; i < n; i++) c->palette[i / 3][i % 3] = tc_byte(c);
            n = 0;
        } else if (type == 0x74524E53) {
            if (c->type != 3 || n > 256) return TC_UNSUPPORTED;
            for (uint32_t i = 0; i < n; i++) c->palette[i][3] = tc_byte(c);
            n = 0;
        }
        tc_skip(c, n + 4);
    }
    c->idat = 1;
    tc_inflate(c);
    return c->status;
}

#endif
