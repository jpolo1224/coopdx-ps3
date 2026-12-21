#pragma once
// The vertex program that moves and lights points on the RSX, and where its numbers live.
#include <stdint.h>

// attributes: position (3 floats); where the point's block starts, texture u and v (3 shorts);
// color or normal, then alpha (4 bytes, 0 to 255)
enum { VP_ATTR_POS = 0, VP_ATTR_COLOR = 1, VP_ATTR_TEX = 8 };

// constants for a whole draw; 0 and 1 are the ones the plain program passes on
enum { VP_CONST_K = 2, VP_CONST_DRAW = 4, VP_DRAW_VECTORS = 15 };
enum { VP_DRAW_TEX0, VP_DRAW_TEX1, VP_DRAW_FOG, VP_DRAW_INPUT /* color, alpha, fixed; for each of 4 */ };

// a block of constants for points that share a matrix and lights
enum { VP_CONST_BLOCKS = 20, VP_BLOCKS = 32 };
enum { VP_X, VP_Y, VP_Z, VP_W, VP_FOG, VP_MISC, VP_DIR0, VP_DIR1, VP_LOOKX, VP_LOOKY, VP_COL0, VP_COL1, VP_AMBIENT, VP_BLOCK_VECTORS };

extern const float gVpK[2][4];
int rsx_vp_build(uint32_t code[][4]); // returns the number of instructions
