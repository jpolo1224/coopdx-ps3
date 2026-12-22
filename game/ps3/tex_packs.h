// Packs with their pictures in the PS3's own format. A converted pack file is the pack's own file with
// every PNG swapped for the same picture as DXT; all else stays as it was. The copies are in the pack's
// folder, in "ps3", named after the size of the file they were made from, so a changed file is noticed.
#ifndef TEX_PACKS_H
#define TEX_PACKS_H
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif

#define PS3_DISK_UNKNOWN UINT64_MAX
void ps3_ask_free_disk(void); // the answer comes later
uint64_t ps3_free_disk(void);

enum TexPackState {
    TEX_PACK_NOTHING,  // no pictures worth converting
    TEX_PACK_READY,    // converted
    TEX_PACK_NEW,
    TEX_PACK_LATER,    // the player said "Not now"
};

struct TexPackSize {
    int pictures;
    uint64_t original; // bytes in the pack's files
    uint64_t copy;     // at most, for the converted ones, less what is already there
    uint64_t room;     // free on the disk, or PS3_DISK_UNKNOWN
};

enum TexPackState tex_pack_state(const char *folder);
void tex_pack_measure(const char *folder, struct TexPackSize *size);
void tex_pack_later(const char *folder);

// The conversion: start it, then step it every frame until it is no longer running.
bool tex_pack_convert(const char *folder, bool replace);
bool tex_pack_step(void);       // false once there is nothing left to do
float tex_pack_progress(void);  // 0 to 1
bool tex_pack_failed(void);     // it stopped early: no room, or a file could not be written
void tex_pack_cancel(void);     // what is finished stays, and is not done again

// Before a pack loads: puts the copies in the place of the originals if the player chose that
void tex_pack_settle(const char *folder);
// The file to load for this one: its converted copy if there is one (kept until the next call)
const char *tex_pack_file(const char *folder, const char *name, uint32_t size);

// A converted picture, as it is in a file: 24 bytes, then the blocks of every level
#define TEX_PS3_HEAD 24
static inline bool tex_ps3_is(const uint8_t *d, uint32_t size) {
    return size > TEX_PS3_HEAD && !memcmp(d, "PS3T\1", 5) && d[6]
        && ((uint32_t) d[16] << 24 | d[17] << 16 | d[18] << 8 | d[19]) == size - TEX_PS3_HEAD;
}
void tex_ps3_size(const uint8_t *data, int *width, int *height); // of the PNG it was
uint8_t *tex_ps3_pixels(const uint8_t *data, int *width, int *height); // RGBA; free() it

#ifdef __cplusplus
}
#endif
#endif
