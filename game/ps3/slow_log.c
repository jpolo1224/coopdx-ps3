#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include "slow_log.h"

#define TICKS 79800000u // in a second
#define STEP 300        // ten seconds of the game

uint32_t gSlow[SLOW_COUNT], gSlowTextures, gSlowReads;
void ps3_log(const char *format, ...);
int smlua_memory(bool clear);


// Called once for each step of the game, thirty a second
void slow_picture(void) {
    static uint32_t last, begun, steps, late, worst, quiet;
    const uint32_t now = slow_now();
    if (!last) { last = begun = now; return; }
    const uint32_t took = now - last;
    last = now;
    if (took > worst) worst = took;
    if (took > TICKS / 1000 * 36) late++;
    if (++steps < STEP) return;
    extern volatile uint32_t gShown[4];
    char line[400];
#define MS(t) ((t) / (TICKS / 1000.0f) / STEP)
    snprintf(line, sizeof(line), "%.1f steps a second, %u late, longest %u ms; ms each: network %.1f, game %.1f (scripts %.1f, clearing up %.1f), drawing %.1f (waiting: screen %.1f, chip %.1f), pause %.1f; %u textures, %u from the disk in %.1f ms; Lua %d KB; pictures there for 1, 2, 3, more refreshes: %u %u %u %u\n",
             STEP / ((now - begun) / (float) TICKS), late, worst / (TICKS / 1000), MS(gSlow[SLOW_NET]), MS(gSlow[SLOW_GAME]), MS(gSlow[SLOW_SCRIPTS]), MS(gSlow[SLOW_CLEAR]),
             MS(gSlow[SLOW_DRAW]) - MS(gSlow[SLOW_PAUSE]), MS(gSlow[SLOW_FLIP]), MS(gSlow[SLOW_CHIP]), MS(gSlow[SLOW_PAUSE]), gSlowTextures, gSlowReads, MS(gSlow[SLOW_READ]), smlua_memory(false), gShown[0], gShown[1], gShown[2], gShown[3]);
    for (int i = 0; i < 4; i++) gShown[i] = 0;
    if (quiet) quiet--;
    if (late > STEP / 10 && !quiet) { ps3_log("slow: %s", line); quiet = 5; }
    else printf("speed: %s", line);
    memset(gSlow, 0, sizeof(gSlow));
    gSlowTextures = gSlowReads = steps = late = worst = 0;
    begun = last = slow_now();
}
