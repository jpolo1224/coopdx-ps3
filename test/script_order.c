// Model and level scripts must read the same on a PC and on a big-endian console, both the built-in
// ones (made by the macros) and the ones in pack files (little-endian words). Prints every value the
// game could read; the two outputs have to match exactly.
#include <stdio.h>
#include <stdint.h>
#include <PR/ultratypes.h>
#include "types.h"
#include "engine/geo_layout.h"
#include "engine/graph_node.h"
#include "geo_commands.h"
#include "level_commands.h"

u8 *gGeoLayoutCommand;
struct GraphNode *gCurGraphNodeList[32];
s16 gCurGraphNodeIndex;
struct GraphNode *gCurRootGraphNode;
struct GraphNode *geo_add_child(UNUSED struct GraphNode *a, struct GraphNode *b) { return b; }

#define P ((uintptr_t) 0x12345678)
static const uintptr_t script[] = {
    GEO_CULLING_RADIUS(300), GEO_OPEN_NODE(), GEO_SHADOW(0x0B, 0xB4, 100), GEO_SCALE(0x00, 16384),
    GEO_TRANSLATE_ROTATE(4, -100, 200, -300, 45, -90, 180), GEO_ANIMATED_PART(1, 68, -5, 7, P),
    GEO_ROTATION_NODE(1, -30, 60, 90), GEO_BILLBOARD(), GEO_SWITCH_CASE(8, P), GEO_CLOSE_NODE(), GEO_END(),
    EXECUTE(P, P, P, P), SLEEP(16), JUMP_IF(2, 7, P), AREA(1, P), LOAD_MODEL_FROM_GEO(0xE1, P),
    MARIO_POS(1, -135, -6558, 0, 6464), WARP_NODE(0x0A, 9, 1, 0x0A, 0),
    OBJECT(0x68, -1000, 200, -3000, 10, -20, 30, 0x01020304, P), EXIT(),
};
#define COUNT ((int) (sizeof(script) / sizeof(script[0])))

static void dump(const char *name, uintptr_t *w) {
    for (int i = 0; i < COUNT; i++) {
        gGeoLayoutCommand = (u8 *) &w[i];
        printf("%s %d:", name, i);
        for (int o = 0; o < 4; o++) { printf(" %u", cur_geo_cmd_u8(o)); }
        printf(" | %d %d | %d %u | %lx\n", cur_geo_cmd_s16(0), cur_geo_cmd_s16(2), cur_geo_cmd_s32(0), cur_geo_cmd_u32(0), (unsigned long) cur_geo_cmd_ptr(0));
    }
    // three values in a row, starting on either half of a word
    for (int i = 0; i + 3 < COUNT; i++) {
        for (int half = 0; half < 2; half++) {
            Vec3s v, a; Vec3f f; s16 *src = (s16 *) &w[i] + half;
            s16 *end = read_vec3s(v, src); read_vec3s_angle(a, src); read_vec3s_to_vec3f(f, src);
            printf("%s vec %d.%d: %d %d %d, %d %d %d, %g %g %g, +%d\n", name, i, half, v[0], v[1], v[2], a[0], a[1], a[2], f[0], f[1], f[2], (int) (end - src));
        }
    }
}

void dynos_actor_override(UNUSED struct Object *o, UNUSED void **g) {}

int main(void) {
    static uintptr_t copy[COUNT], loaded[COUNT];
    static u8 file[COUNT * 4];
    for (int i = 0; i < COUNT; i++) {
        copy[i] = script[i];
        u32 v = (u32) script[i];                              // what a PC writes to a pack
        file[i * 4] = v; file[i * 4 + 1] = v >> 8; file[i * 4 + 2] = v >> 16; file[i * 4 + 3] = v >> 24;
        const u8 *b = &file[i * 4];                           // what the console reads back
        loaded[i] = (uintptr_t) ((u32) b[0] | (u32) b[1] << 8 | (u32) b[2] << 16 | (u32) b[3] << 24);
    }
    for (int i = 0; i < COUNT * 4; i++) { printf("%02x", file[i]); }
    printf("\n");
    dump("builtin", copy);
    dump("pack", loaded);
    return 0;
}
