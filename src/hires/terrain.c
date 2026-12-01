#include <stdint.h>
#include "hires/hires.h"
#include "dispatch.h"
#include "funcs.h"

#ifdef HIRES_CAPTURE_BUILD
/* capture_shapes links this file but regenerates the table: stay independent of it. */
typedef struct { uint8_t part; uint16_t src; int16_t dx, dy; } ShapePix;
static const uint32_t SHAPE_START[65];
static const ShapePix SHAPE_PIX[1];
#else
#if defined(__has_include)
#if !__has_include("terrain_shapes.h")
#error "build/gen/terrain_shapes.h is missing: run tools/hires/gen_shapes.sh (after the 'tools.recomp gen' step)"
#endif
#endif
#include "terrain_shapes.h"
#endif

#define TERRAIN_ROW_BIAS 0x24

static int terrain_installed;

static uint32_t guest_arg(CPU *c, int i) {
    return MEM32(c->ESP + 4u + 4u * (uint32_t)i);
}

/* Same result as the original 0x4bd3b0(byte, nibble): pushes two cdecl args, caller cleans. */
static uint32_t variant_ptr(CPU *c, uint8_t b, uint8_t nib) {
    c->ESP -= 4; WMEM32(c->ESP, nib);
    c->ESP -= 4; WMEM32(c->ESP, b);
    c->ESP -= 4; WMEM32(c->ESP, 0);
    f_004bd3b0(c);
    c->ESP += 8; /* the callee already popped the return address */
    return c->EAX;
}

/* 0x4bd500(short *tile, view): same early exits as the original, then one table-driven copy.
   Row offsets of the static tables (DAT_00692000 + 6/9/12/15/18 dwords) are exact multiples
   of 736 (checked by capture_shapes), so they are already folded into dy of the shape map and
   the destination is rebuilt as y*pitch + x. */
static void ov_004bd500(CPU *c) {
    uint32_t tile = guest_arg(c, 0);
    uint32_t view = guest_arg(c, 1);
    uint32_t gv = hires_view();
    uint32_t sv[6] = {c->EAX, c->ECX, c->EDX, c->EBX, c->ESI, c->EDI};
    uint32_t sbp = c->EBP;

    int ix = (int)(int16_t)MEM16(tile) - (int)(int16_t)MEM16(gv + 4u);
    int iy = ((int)(int16_t)MEM16(tile + 2u) - (int)(int16_t)MEM16(gv + 6u)) + TERRAIN_ROW_BIAS;
    uint8_t b2 = MEM8(tile + 0xeu), b3 = MEM8(tile + 0xfu);
    uint32_t v[4];
    v[0] = variant_ptr(c, MEM8(tile + 0xau), b2 & 0xfu);
    v[1] = variant_ptr(c, MEM8(tile + 0xbu), (uint8_t)(b2 >> 4));
    v[2] = variant_ptr(c, MEM8(tile + 0xcu), b3 & 0xfu);
    v[3] = variant_ptr(c, MEM8(tile + 0xdu), (uint8_t)(b3 >> 4));

    c->EAX = sv[0]; c->ECX = sv[1]; c->EDX = sv[2];
    c->EBX = sv[3]; c->ESI = sv[4]; c->EDI = sv[5]; c->EBP = sbp;
    c->ESP += 4u;

    if (!v[0] || !v[1] || !v[2] || !v[3])
        return;
    if ((MEM8(view + 0x3bu) & 2u) == 0)
        return;

    uint32_t shape = MEM8(tile + 6u) & 0x3fu;
    uint32_t buf = MEM32(view + 0x2eu);
    int scale = g_hires.scale;
    uint32_t pitch = (uint32_t)g_hires.buf_w;
    /* anchor in physical bytes: g_hires.anchor = 36*scale*pitch + 48*scale; row iy counts from 0x24 */
    uint32_t base = buf + g_hires.anchor
                  + (uint32_t)((iy - TERRAIN_ROW_BIAS) * scale) * pitch
                  + (uint32_t)(ix * scale);
    for (uint32_t i = SHAPE_START[shape]; i < SHAPE_START[shape + 1]; i++) {
        const ShapePix *p = &SHAPE_PIX[i];
        uint32_t dst = base + (uint32_t)((int)p->dy * scale) * pitch + (uint32_t)((int)p->dx * scale);
        WMEM8(dst, MEM8(v[p->part] + p->src));
    }
}

void hires_terrain_install(void) {
    if (terrain_installed)
        return;
    terrain_installed = 1;
    override_add(0x4bd500u, ov_004bd500);
}
