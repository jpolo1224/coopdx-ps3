// Large pictures stay compressed in main memory and are unpacked where they are used (graphics
// memory, normally). tools/pack-pixels.py writes them.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

// If src is a packed picture, writes its first `bytes` bytes to dst (zeroes past its end) and
// returns true. Returns false, with nothing written, if src is ordinary pixels.
bool unpack_pixels(void *dst, const void *src, uint32_t bytes);

// Halves an RGBA picture in place, each new pixel the average of the ones it replaces.
void halve_pixels(uint8_t *rgba, int32_t *width, int32_t *height);

#ifdef __cplusplus
}
#endif
