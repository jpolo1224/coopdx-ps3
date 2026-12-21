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
void rsx_video_make_room(void);

// Space for this frame's vertices, in GPU memory.
float *rsx_vertex_alloc(uint32_t bytes, uint32_t *offset);

// Copies the current back buffer into main memory (0xXXRRGGBB, top row first) and waits for it.
const uint32_t *rsx_video_read_back(void);
