#include <stdio.h>
#include <string.h>
#include <zlib.h>
#include "packed_pixels.h"

// "PS3ZPIX1", then the packed size as a big-endian number, then a zlib stream
static const char sMagic[8] = { 'P', 'S', '3', 'Z', 'P', 'I', 'X', '1' };

bool unpack_pixels(void *dst, const void *src, uint32_t bytes) {
    const uint8_t *in = src;
    if (memcmp(in, sMagic, 8)) return false;
    uint32_t size = (uint32_t) in[8] << 24 | in[9] << 16 | in[10] << 8 | in[11];
    uint32_t done = 0;
    z_stream z;
    memset(&z, 0, sizeof(z));
    z.next_in = (Bytef *) in + 12;
    z.avail_in = size;
    int rc = inflateInit(&z);
    if (rc == Z_OK) {
        // In pieces: zlib looks back at what it wrote, and reading graphics memory is very slow.
        uint8_t piece[16384];
        while (rc == Z_OK && done < bytes) {
            z.next_out = piece;
            z.avail_out = sizeof(piece);
            rc = inflate(&z, Z_NO_FLUSH);
            uint32_t n = sizeof(piece) - z.avail_out;
            if (n > bytes - done) n = bytes - done;
            memcpy((uint8_t *) dst + done, piece, n);
            done += n;
        }
        inflateEnd(&z);
    }
    if (rc != Z_OK && rc != Z_STREAM_END) printf("pixels: unpacking failed (%d)\n", rc);
    if (done < bytes) memset((uint8_t *) dst + done, 0, bytes - done);
    return true;
}

void halve_pixels(uint8_t *rgba, int32_t *width, int32_t *height) {
    int32_t w = *width, h = *height, nw = w > 1 ? w / 2 : 1, nh = h > 1 ? h / 2 : 1;
    int32_t right = w > 1 ? 4 : 0, below = h > 1 ? w * 4 : 0;
    uint8_t *out = rgba;
    for (int32_t y = 0; y < nh; y++) {
        for (int32_t x = 0; x < nw; x++, out += 4) {
            const uint8_t *p = rgba + ((h > 1 ? y * 2 : y) * w + (w > 1 ? x * 2 : x)) * 4;
            const uint8_t *q[4] = { p, p + right, p + below, p + below + right };
            uint32_t sum[3] = { 0 }, alpha = 0;
            for (int i = 0; i < 4; i++) { // see-through pixels do not bleed their colour into the edge
                alpha += q[i][3];
                for (int c = 0; c < 3; c++) sum[c] += q[i][c] * q[i][3];
            }
            for (int c = 0; c < 3; c++) out[c] = alpha ? (sum[c] + alpha / 2) / alpha : (q[0][c] + q[1][c] + q[2][c] + q[3][c]) / 4;
            out[3] = (alpha + 2) / 4;
        }
    }
    *width = nw;
    *height = nh;
}
