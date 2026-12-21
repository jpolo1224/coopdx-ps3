// The console's keyboard speaks UTF-16, coopdx speaks UTF-8.
#pragma once
#include <stdint.h>
#include <stddef.h>

static inline void osk_from_utf8(uint16_t *out, size_t size, const char *in) {
    const uint8_t *s = (const uint8_t *) in;
    size_t n = 0;
    while (*s && n + 1 < size) {
        uint32_t c = *s++;
        int more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (c >= 0x80) c &= 0x3F >> more;
        while (more-- && (*s & 0xC0) == 0x80) c = c << 6 | (*s++ & 0x3F);
        if (c > 0xFFFF) {
            if (n + 2 >= size) break;
            c -= 0x10000;
            out[n++] = 0xD800 | c >> 10;
            c = 0xDC00 | (c & 0x3FF);
        }
        out[n++] = c;
    }
    out[n] = 0;
}

static inline void osk_to_utf8(char *out, size_t size, const uint16_t *in, size_t count) {
    size_t n = 0;
    for (size_t i = 0; i < count && in[i]; i++) {
        uint32_t c = in[i];
        if ((c & 0xFC00) == 0xD800 && i + 1 < count && (in[i + 1] & 0xFC00) == 0xDC00) c = 0x10000 + ((c & 0x3FF) << 10) + (in[++i] & 0x3FF);
        int more = c >= 0x10000 ? 3 : c >= 0x800 ? 2 : c >= 0x80 ? 1 : 0;
        if (n + more + 1 >= size) break;
        out[n++] = more ? (0xFF00 >> (more + 1) & 0xFF) | c >> 6 * more : c;
        while (more--) out[n++] = 0x80 | (c >> 6 * more & 0x3F);
    }
    out[n] = 0;
}
