#include <stdint.h>
#include "hires/hires.h"
#include "dispatch.h"
#include "funcs.h"

/* Recon rows 13a-13e: sprite/shadow writers address rows as view+0x1c * y; the buffer's
   physical pitch is buf_w. Each writer's direct use of +0x1c is the row pitch only. Two callees
   read +0x1c as the logical width and get it back for their call: 0x46c8a0 (the writer's own
   projection, via 0x4059a0) and 0x46a120 (from 0x46c9a0, the epilogue of every writer: it
   rebuilds the world camera centre and projection; with the pitch there the 3D objects stay
   stretched until the next camera scroll). */

static int sprites_installed;
static uint16_t logical_1c;
static int in_pitch;

void hires_sprites_with_pitch(CPU *c, void (*fn)(CPU *)) {
    uint32_t view = hires_view();
    uint16_t saved = MEM16(view + 0x1cu);
    uint16_t prev_logical = logical_1c;
    int prev_in = in_pitch;
    logical_1c = saved;
    in_pitch = 1;
    WMEM16(view + 0x1c, (uint16_t)g_hires.buf_w);
    fn(c);
    WMEM16(view + 0x1c, saved);
    logical_1c = prev_logical;
    in_pitch = prev_in;
}

static void ov_0046c380(CPU *c) { hires_sprites_with_pitch(c, f_0046c380); }
static void ov_0046bf60(CPU *c) { hires_sprites_with_pitch(c, f_0046bf60); }
static void ov_0046bb10(CPU *c) { hires_sprites_with_pitch(c, f_0046bb10); }
static void ov_0046b920(CPU *c) { hires_sprites_with_pitch(c, f_0046b920); }
static void ov_0046b750(CPU *c) { hires_sprites_with_pitch(c, f_0046b750); }

/* Run fn with the logical +0x1c when called from inside a writer. */
static void with_logical(CPU *c, void (*fn)(CPU *)) {
    if (!in_pitch) {
        fn(c);
        return;
    }
    uint32_t view = hires_view();
    uint16_t phys = MEM16(view + 0x1cu);
    WMEM16(view + 0x1c, logical_1c);
    fn(c);
    WMEM16(view + 0x1c, phys);
}

static void ov_0046c8a0(CPU *c) { with_logical(c, f_0046c8a0); }
static void ov_0046a120(CPU *c) { with_logical(c, f_0046a120); }

void hires_sprites_install(void) {
    if (sprites_installed)
        return;
    sprites_installed = 1;
    override_add(0x46c380u, ov_0046c380);
    override_add(0x46bf60u, ov_0046bf60);
    override_add(0x46bb10u, ov_0046bb10);
    override_add(0x46b920u, ov_0046b920);
    override_add(0x46b750u, ov_0046b750);
    override_add(0x46c8a0u, ov_0046c8a0);
    override_add(0x46a120u, ov_0046a120);
}
