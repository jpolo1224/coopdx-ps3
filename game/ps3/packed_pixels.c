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
