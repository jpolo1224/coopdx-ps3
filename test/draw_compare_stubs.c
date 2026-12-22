// The few things gfx_pc.c needs from the rest of the game
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
unsigned int configFiltering = 1;
bool configForce4By3, gGfxInited;
unsigned char gLEAmbientColor[3];
float gProjectionMaxNearValue = 5;
short gProjectionVanillaFarValue = 12800, gProjectionVanillaNearValue = 100;
int absi(int a) { return a < 0 ? -a : a; }
void debug_context_begin(int c) { (void) c; }
void debug_context_end(int c) { (void) c; }
void le_calculate_lighting_color(void) {}
void le_calculate_lighting_color_with_normal(void) {}
void le_calculate_vertex_lighting(void) {}
int le_get_mode(void) { return 0; }
bool le_is_enabled(void) { return false; }
void sys_fatal(const char *f, ...) { puts(f); exit(1); }
void mtxf_mul(float out[4][4], float a[4][4], float b[4][4]) {
    float r[4][4];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) { r[i][j] = 0; for (int k = 0; k < 4; k++) r[i][j] += a[i][k] * b[k][j]; }
    for (int i = 0; i < 16; i++) out[0][i] = r[0][i];
}

#include <stdbool.h>
#include <stdint.h>
bool gfx_rsx_texture_gone(uint32_t id) { (void) id; return false; }
