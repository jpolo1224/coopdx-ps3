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
    int num_levels; // counting the ones left out
    struct TexCodecLevel level[TC_LEVELS + 2];
    uint8_t *row, *prev;
    uint8_t palette[256][4];
    uint16_t lfast[1024], dfast[1024];
    uint16_t lcount[16], dcount[16], lsym[288], dsym[32];
    uint8_t in[TC_IN] __attribute__((aligned(128)));
    uint8_t window[TC_WINDOW] __attribute__((aligned(128)));
    uint8_t row_mem[2][TC_MAX_SIDE * 8 + 16] __attribute__((aligned(16)));
    uint8_t pixels[TC_MAX_SIDE * 4 * 4 * 2 + 1024] __attribute__((aligned(128)));
    uint8_t wide[3][TC_MAX_SIDE * 4] __attribute__((aligned(16))); // for stretching: a row as read, and the last two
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

// picks the nearest of the four colours for every pixel; returns the error
static int tc_match(const int px[16][4], int c0, int c1, uint32_t *indices) {
    int p[4][3], error = 0;
    uint32_t bits = 0;
    tc_unpack_565(c0, p[0]); tc_unpack_565(c1, p[1]);
    for (int k = 0; k < 3; k++) {
        p[2][k] = (2 * p[0][k] + p[1][k]) / 3;
        p[3][k] = (p[0][k] + 2 * p[1][k]) / 3;
    }
    for (int i = 0; i < 16; i++) {
        int best = 0x7FFFFFFF, which = 0;
        for (int j = 0; j < 4; j++) {
            int r = px[i][0] - p[j][0], g = px[i][1] - p[j][1], b = px[i][2] - p[j][2];
            int e = r * r * 3 + g * g * 6 + b * b;
            if (e < best) { best = e; which = j; }
        }
        if (px[i][3]) error += best; // nobody sees the colour of a clear pixel
        bits |= (uint32_t) which << (i * 2);
    }
    *indices = bits;
    return error;
}

static inline int tc_clamp(float v) { int i = (int) (v + 0.5f); return v < 0 ? 0 : i > 255 ? 255 : i; }

// the two end colours that suit the chosen indices best (least squares)
static int tc_refit(const int px[16][4], uint32_t indices, int *c0, int *c1) {
    static const float weight[4] = { 1.0f, 0.0f, 2.0f / 3.0f, 1.0f / 3.0f };
    float aa = 0, ab = 0, bb = 0, x[3] = { 0 }, y[3] = { 0 };
    for (int i = 0; i < 16; i++) {
        if (!px[i][3]) continue;
        float a = weight[indices >> (i * 2) & 3], b = 1.0f - a;
        aa += a * a; ab += a * b; bb += b * b;
        for (int k = 0; k < 3; k++) { x[k] += a * px[i][k]; y[k] += b * px[i][k]; }
    }
    float det = aa * bb - ab * ab;
    if (det < 0.01f) return 0;
    det = 1.0f / det;
    int e0[3], e1[3];
    for (int k = 0; k < 3; k++) {
        e0[k] = tc_clamp((x[k] * bb - y[k] * ab) * det);
        e1[k] = tc_clamp((y[k] * aa - x[k] * ab) * det);
    }
    *c0 = tc_565(e0); *c1 = tc_565(e1);
    return 1;
}

static void tc_color_block(const int px[16][4], uint8_t *out) {
    int lo[3] = { 255, 255, 255 }, hi[3] = { 0, 0, 0 }, mean[3] = { 0 }, n = 0;
    for (int i = 0; i < 16; i++) {
        if (!px[i][3]) continue;
        n++;
        for (int k = 0; k < 3; k++) {
            int v = px[i][k];
            mean[k] += v;
            if (v < lo[k]) lo[k] = v;
            if (v > hi[k]) hi[k] = v;
        }
    }
    int c0 = 0, c1 = 0;
    uint32_t indices = 0;
    if (n) {
        float cov[6] = { 0 }, axis[3], m[3];
        for (int k = 0; k < 3; k++) { m[k] = (float) mean[k] / n; axis[k] = (float) (hi[k] - lo[k]); }
        for (int i = 0; i < 16; i++) {
            if (!px[i][3]) continue;
            float r = px[i][0] - m[0], g = px[i][1] - m[1], b = px[i][2] - m[2];
            cov[0] += r * r; cov[1] += r * g; cov[2] += r * b; cov[3] += g * g; cov[4] += g * b; cov[5] += b * b;
        }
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
        int first = 0, last = 0;
        for (int i = 0; i < 16; i++) {
            if (!px[i][3]) continue;
            float d = px[i][0] * axis[0] + px[i][1] * axis[1] + px[i][2] * axis[2];
            if (d < least) { least = d; first = i; }
            if (d > most) { most = d; last = i; }
        }
        c0 = tc_565(px[last]); c1 = tc_565(px[first]);
        int error = tc_match(px, c0, c1, &indices);
        for (int step = 0; step < 2 && error; step++) {
            int a, b; uint32_t with;
            if (!tc_refit(px, indices, &a, &b)) break;
            int e = tc_match(px, a, b, &with);
            if (e >= error) break;
            error = e; c0 = a; c1 = b; indices = with;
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
    if (v->have == 4 || v->done == v->h) tc_level_rows(c, l);
}

// Two rows make one row of the next copy. Colours count by how solid they are, so that the hidden
// colour of clear pixels does not bleed into edges.
static void tc_halve(const uint8_t *a, const uint8_t *b, int w, uint8_t *to) {
    for (int x = 0; x < w; x += 2, a += 8, b += 8, to += 4) {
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
            int px[16][4];
            for (int y = 0; y < 4; y++) {
                const uint8_t *p = v->rows + y * v->w * 4 + bx * 16;
                for (int x = 0; x < 4; x++, p += 4) {
                    int *q = px[y * 4 + x];
                    q[0] = p[0]; q[1] = p[1]; q[2] = p[2]; q[3] = p[3];
                    if (p[3] != 255) c->info.alpha = 1;
                }
            }
            tc_alpha_block(px, c->blocks + bx * 16);
            tc_color_block(px, c->blocks + bx * 16 + 8);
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

static void tc_row(struct TexCodec *c) {
    uint8_t *r = c->row + 1, *p = c->prev + 1;
    int n = c->row_bytes, b = c->bpp, i;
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
    int stretch = c->from_width != c->width || c->from_height != c->height;
    uint8_t *to = stretch ? c->wide[0] : tc_level_row(c, 0);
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
        if (c->row_have == c->row_bytes + 1) { c->row_have = 0; tc_row(c); }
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
    c->bits = c->out = c->used = c->adler_b = 0;
    c->adler_a = 1;
    c->row = c->row_mem[0]; c->prev = c->row_mem[1];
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
