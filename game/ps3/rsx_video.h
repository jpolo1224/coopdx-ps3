#pragma once
// Screen setup, flipping and GPU synchronisation, shared by the window and renderer back ends.
#include <stdint.h>
#include <stdbool.h>
#include <ppu-types.h>
#include <rsx/rsx.h>

#define RSX_VERTEX_BYTES (8 * 1024 * 1024) // per frame

extern gcmContextData *gRsx;
extern uint32_t gRsxWidth, gRsxHeight;

bool rsx_video_init(void);
void rsx_video_begin_frame(void);  // targets the next back buffer
void rsx_video_end_frame(void);    // shows it
void rsx_video_finish(void);       // waits until the GPU is idle
bool rsx_video_quit_requested(void);
extern void (*gRsxSystemEvent)(uint64_t status); // system events, from inside rsx_video_end_frame

// Call before writing a batch of commands (a draw with all its state).
void rsx_video_submit(void);
void rsx_video_make_room(void);

// Space for this frame's vertices, in GPU memory.
float *rsx_vertex_alloc(uint32_t bytes, uint32_t *offset);

// Points the GPU transforms itself, RSX_POINT_WORDS each. A new generation means the earlier ones are gone.
#define RSX_POINT_WORDS 6
#define RSX_MAX_POINTS (4 * 1024 * 1024 / (RSX_POINT_WORDS * 4)) // per frame
uint32_t rsx_points_generation(void);
uint32_t rsx_points_used(void);
bool rsx_points_fit(uint32_t count);
void rsx_points_restart(void); // waits for the GPU
uint32_t rsx_points_write(const void *vertices, uint32_t count, uint32_t number); // the first one's place
uint32_t rsx_points_offset(uint32_t first);

// Copies the current back buffer into main memory (0xXXRRGGBB, top row first) and waits for it.
const uint32_t *rsx_video_read_back(void);

// When the next step begins, so that the steps keep pace with the screen
double rsx_video_keep_step(double start, double now, double step, int pictures);
