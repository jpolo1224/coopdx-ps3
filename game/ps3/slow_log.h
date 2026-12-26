#pragma once
// Where the time of the pictures goes. In the log once a minute, and only when many of them came late.
#include <stdint.h>
#define PACE_TEST // for measuring only: not for a release
enum { SLOW_NET, SLOW_GAME, SLOW_DRAW, SLOW_PAUSE, SLOW_SCRIPTS, SLOW_CLEAR, SLOW_FLIP, SLOW_CHIP, SLOW_READ, SLOW_COUNT };
extern uint32_t gSlow[SLOW_COUNT], gSlowTextures, gSlowReads;
static inline uint32_t slow_now(void) { uint32_t t; __asm__ volatile("mftb %0" : "=r"(t)); return t; } // of a 64-bit counter, the low half
#define SLOW(what, ...) do { uint32_t slow_at = slow_now(); __VA_ARGS__; gSlow[what] += slow_now() - slow_at; } while (0)
void slow_picture(void);
