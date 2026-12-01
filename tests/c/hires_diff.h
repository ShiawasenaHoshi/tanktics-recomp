#pragma once
#include <stdint.h>
#include "recomp.h"
#include "dispatch.h"

int      hd_init(CPU *c, const char *exe);
uint32_t hd_make_view(int buf_w, int buf_h, uint32_t seed);
uint32_t hd_call_orig(CPU *c, GuestFnPtr f, int argc, const uint32_t *args);
uint32_t hd_call(CPU *c, uint32_t addr, int argc, const uint32_t *args);
uint32_t hd_cmp_rect(uint32_t a, int pa, uint32_t b, int pb, int x, int y, int w, int h);

/* --- terrain tile (0x4bd500): shared tile setup for tests and tools/hires/capture_shapes.c --- */
#define HD_TILE_VARIANT 0x1440u              /* one variant: 72x72 bytes */
#define HD_SLOT_FIRST   0x44u                /* view+0x44 .. view+0x74: 13 variant pointers */
#define HD_SLOT_COUNT   13
extern const uint8_t  HD_PART_B[4];          /* tile byte (0xa..0xd) making 0x4bd3b0 pick slot HD_PART_SLOT[p] */
extern const uint8_t  HD_PART_N[4];          /* nibble for that part */
extern const uint32_t HD_PART_SLOT[4];       /* view offset of the slot used by part p */
/* Writes tile fields: x,y (+0,+2), shape (+6), bytes +0xa..+0xd, nibbles +0xe/+0xf.
   var[p] (0..3) selects the variant inside the slot (low two bits of the byte). */
void hd_terrain_write_tile(uint32_t tile, int x, int y, int shape, const uint8_t var[4]);
void hd_terrain_set_slot(uint32_t view, uint32_t view_off, uint32_t ptr);
/* Differences in the logical 736x552 region: original on a 736 view vs replacement (via dispatch) on 1472.
   anchor (ax,ay) is the tile anchor in logical buffer coordinates. */
uint32_t hd_terrain_case_diff(CPU *c, int shape, int ax, int ay, uint32_t seed);
/* Random tile bytes (including 0 results from 0x4bd3b0 and clear mode bit). Returns pixel differences. */
uint32_t hd_terrain_fuzz_diff(CPU *c, uint32_t seed, int iters);
/* Pixels the original changed in the last case_diff/fuzz run (non-vacuity check). */
uint32_t hd_terrain_last_changed(void);
