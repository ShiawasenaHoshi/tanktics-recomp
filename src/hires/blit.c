#include <stdint.h>
#include "hires/hires.h"
#include "dispatch.h"
#include "funcs.h"

static uint32_t guest_arg(CPU *c, int i) {
    return MEM32(c->ESP + 4u + 4u * (uint32_t)i);
}

static int hires_blit_installed;

static int world_contains(uint32_t ptr) {
    uint32_t view = hires_view();
    uint32_t buf = MEM32(view + 0x2eu);
    if (!buf)
        return 0;
    return ptr >= buf && ptr < buf + g_hires.buf_bytes;
}

static int world_pitch(int pitch) {
    if (g_hires.mode == HIRES_OFF)
        return pitch;
    uint32_t view = hires_view();
    int logical = (int)(uint16_t)MEM16(view + 0x1cu);
    if ((uint16_t)pitch == (uint16_t)logical)
        return g_hires.buf_w;
    return pitch;
}

static int world_pitch_for(uint32_t surf, int pitch) {
    if (!world_contains(surf))
        return pitch;
    return world_pitch(pitch);
}

static uint32_t replace_pitch_dword(uint32_t old, int new_pitch, int pitch_is_lo16) {
    if (pitch_is_lo16)
        return (old & 0xffff0000u) | (uint32_t)(uint16_t)new_pitch;
    return (uint32_t)new_pitch;
}

static uint32_t remap_anchor_addr(uint32_t addr) {
    if (g_hires.mode == HIRES_OFF)
        return addr;
    uint32_t buf = MEM32(hires_view() + 0x2eu);
    if (addr == buf + 0x67b0u)
        return buf + g_hires.anchor;
    return addr;
}

/* Remap buf+0x67b0 → anchor for text clip blits (0x41b610, 0x417cf0, 0x4175c0). */
static void ov_0040f5b0(CPU *c) {
    uint32_t a0 = remap_anchor_addr(guest_arg(c, 0));
    if (a0 != guest_arg(c, 0))
        WMEM32(c->ESP + 4u, a0);
    f_0040f5b0(c);
}

static void copy_rows_dword(uint32_t src, uint32_t dst, int row_w_dwords, int rows,
                            int src_skip_dwords, int dst_skip_dwords) {
    for (int y = 0; y < rows; y++) {
        for (int x = 0; x < row_w_dwords; x++) {
            WMEM32(dst, MEM32(src));
            src += 4u;
            dst += 4u;
        }
        src += (uint32_t)src_skip_dwords * 4u;
        dst += (uint32_t)dst_skip_dwords * 4u;
    }
}

static void ov_0042a8c0(CPU *c) {
    uint32_t world = guest_arg(c, 0);
    uint32_t dst = guest_arg(c, 1);
    int P = g_hires.buf_w;
    uint32_t src = world + g_hires.anchor;
    copy_rows_dword(src, dst, 0xa0, 0x1e0, (P - 640) / 4, 0);
    c->ESP += 4u;
}

static void ov_0042abf0(CPU *c) {
    uint32_t world = guest_arg(c, 0);
    uint32_t screen = guest_arg(c, 1);
    int P = g_hires.buf_w;
    uint32_t src = world + (uint32_t)g_hires.win_y * (uint32_t)P + (uint32_t)g_hires.win_x;
    uint32_t out = screen + 8u * 640u + 168u;
    copy_rows_dword(src, out, 0x74, 0x1d0, (P - 464) / 4, (640 - 464) / 4);
    hires_snapshot_window();
    c->ESP += 4u;
}

static void ov_0042ac50(CPU *c) {
    uint32_t world = guest_arg(c, 0);
    uint32_t screen = guest_arg(c, 1);
    int P = g_hires.buf_w;
    uint32_t src = world + 44u * (uint32_t)P + 56u;
    uint32_t out = screen + 0x1408u;
    copy_rows_dword(src, out, 0x9c, 0x1d0, (P - 624) / 4, (640 - 624) / 4);
    hires_snapshot_window();
    c->ESP += 4u;
}

/* Copies width/2 16-bit words and advances both cursors past them. */
static void copy_words(uint32_t *src, uint32_t *dst, unsigned width) {
    for (unsigned n = width >> 1; n != 0; n--) {
        WMEM16(*dst, MEM16(*src));
        *src += 2u;
        *dst += 2u;
    }
}

/* Copies a diamond-shaped region from the world buffer to the 640-wide screen.
   Upper half: 0x48 rows, each 2 bytes wider than the last (2, 4, ... 144), the start
   moving one byte left per row. Lower half: 0x48 rows narrowing by 2 bytes per row
   (142, 140, ... 0), the start moving one byte right per row. Copies in 16-bit units. */
static void ov_0042ad20(CPU *c) {
    uint32_t screen = guest_arg(c, 0);
    uint32_t world = guest_arg(c, 1);
    int P = g_hires.buf_w;
    uint32_t src = world + 44u * (uint32_t)P + 127u;
    uint32_t dst = screen + 0x144fu;
    const int half_rows = 0x48;
    unsigned width = 2u; /* bytes in the current row */

    for (int row = 0; row < half_rows; row++) {
        copy_words(&src, &dst, width);
        if (row == half_rows - 1)
            break;
        src += (uint32_t)(P - 1) - width; /* next row starts one byte to the left */
        dst += 639u - width;
        width += 2u;
    }

    width -= 2u;
    src += (uint32_t)(P - 1) - width;
    dst += 639u - width;
    for (int row = 0; row < half_rows; row++) {
        copy_words(&src, &dst, width);
        if (row == half_rows - 1)
            break;
        src += (uint32_t)(P + 1) - width; /* next row starts one byte to the right */
        dst += 641u - width;
        width -= 2u;
    }
    c->ESP += 4u;
}

static void ov_0041b470(CPU *c) {
    uint32_t rec = guest_arg(c, 0);
    int8_t fill = (int8_t)guest_arg(c, 1);
    uint32_t dy = guest_arg(c, 2) & 0xffu;
    uint32_t dx = guest_arg(c, 3) & 0xffu;
    int pitch = g_hires.buf_w;
    uint32_t wbuf = MEM32(hires_view() + 0x2eu);

    uint16_t th = MEM16(rec + 8u);
    uint16_t tw = MEM16(rec + 10u);
    for (uint16_t row = 0; row < th; row++) {
        for (uint16_t col = 0; col < tw; col++) {
            int8_t sv = (int8_t)MEM8(wbuf + (uint32_t)col * (uint32_t)pitch + (uint32_t)row);
            uint32_t dst = (uint32_t)th * (uint32_t)col + MEM32(rec + 0x68u) + (uint32_t)row;
            if (sv == 0)
                WMEM8(dst, 0x71);
            else if (sv == (int8_t)0xff)
                WMEM8(dst, 0);
            else
                WMEM8(dst, (uint8_t)sv);
        }
    }
    for (uint32_t row = 0; row < (uint32_t)th - dy; row++) {
        for (uint32_t col = 0; col < (uint32_t)tw - dx; col++) {
            int8_t sv = (int8_t)MEM8((uint32_t)th * col + MEM32(rec + 0x68u) + row);
            if (sv != 0 && sv != fill) {
                uint32_t dst = (dx + col) * (uint32_t)th + dy + row + MEM32(rec + 0x68u);
                if (MEM8(dst) == 0)
                    WMEM8(dst, (uint8_t)fill);
            }
        }
    }
    c->ESP += 4u;
}

static void ov_004bd290(CPU *c) {
    int p1 = (int)guest_arg(c, 0);
    int p2 = (int)guest_arg(c, 1);
    int p3 = (int)guest_arg(c, 2);
    int p4 = (int)guest_arg(c, 3);
    int p5 = (int)guest_arg(c, 4);
    int p6 = (int)guest_arg(c, 5);
    int p7 = (int)guest_arg(c, 6);
    uint32_t view = hires_view();
    int tile_w = (int)(int8_t)MEM8(view + 0x3eu);
    int tile_h = (int)(int8_t)MEM8(view + 0x40u);
    int layer_offset = tile_h * tile_w * (p5 - 1);
    if (p4 != 0 && p3 != 0) {
        uint32_t dest = MEM32(view + 0x2eu) + g_hires.anchor;
        uint32_t a3 = (uint32_t)p1 << 16 | (uint32_t)p3;
        uint32_t a4 = (uint32_t)p2 << 16 | (uint32_t)p4;
        uint32_t scroll_args[4] = { a3, a4, (uint32_t)(layer_offset + p7), dest };
        if (p6 == 1)
            guest_call(c, 0x42a8f0u, 4, scroll_args, 1);
        else
            guest_call(c, 0x42a980u, 4, scroll_args, 1);
    }
    c->ESP += 4u;
}

static void ov_0041b610(CPU *c) { f_0041b610(c); }

static void ov_00417cf0(CPU *c) { f_00417cf0(c); }

static void ov_004175c0(CPU *c) { f_004175c0(c); }

#define DELEGATE_PITCH(ov, orig, surf_i, pitch_i, pitch_lo16) \
    static void ov(CPU *c) { \
        uint32_t surf = guest_arg(c, surf_i); \
        uint32_t pitch_dw = guest_arg(c, pitch_i); \
        int pitch = (int)pitch_dw; \
        int np = world_pitch_for(surf, pitch); \
        if (np != pitch) { \
            uint32_t rep = replace_pitch_dword(pitch_dw, np, pitch_lo16); \
            WMEM32(c->ESP + 4u + 4u * (uint32_t)(pitch_i), rep); \
        } \
        orig(c); \
    }

DELEGATE_PITCH(ov_0042aa10, f_0042aa10, 3, 4, 0)
DELEGATE_PITCH(ov_0042aaa0, f_0042aaa0, 3, 4, 0)
DELEGATE_PITCH(ov_0042ab20, f_0042ab20, 0, 2, 1)
DELEGATE_PITCH(ov_0042ab80, f_0042ab80, 0, 2, 1)

static void ov_004be9a0(CPU *c) {
    uint32_t src_pic = guest_arg(c, 8);
    uint32_t dst_base = guest_arg(c, 9);
    int sp = (int)guest_arg(c, 2);
    uint32_t dp_dw = guest_arg(c, 10);
    int nsp = world_pitch_for(src_pic, sp);
    if (nsp != sp)
        WMEM32(c->ESP + 4u + 4u * 2u, (uint32_t)nsp);
    if (world_contains(dst_base)) {
        int ndp = world_pitch_for(dst_base, (int)dp_dw);
        if (ndp != (int)dp_dw)
            WMEM32(c->ESP + 4u + 4u * 10u, replace_pitch_dword(dp_dw, ndp, 1));
    }
    f_004be9a0(c);
}

void hires_blit_install(void) {
    if (hires_blit_installed)
        return;
    hires_blit_installed = 1;
    override_add(0x40f5b0u, ov_0040f5b0);
    override_add(0x42a8c0u, ov_0042a8c0);
    override_add(0x4bd290u, ov_004bd290);
    override_add(0x41b610u, ov_0041b610);
    override_add(0x417cf0u, ov_00417cf0);
    override_add(0x4175c0u, ov_004175c0);
    override_add(0x42abf0u, ov_0042abf0);
    override_add(0x42ac50u, ov_0042ac50);
    override_add(0x42ad20u, ov_0042ad20);
    override_add(0x41b470u, ov_0041b470);
    override_add(0x42aa10u, ov_0042aa10);
    override_add(0x42aaa0u, ov_0042aaa0);
    override_add(0x42ab20u, ov_0042ab20);
    override_add(0x42ab80u, ov_0042ab80);
    override_add(0x4be9a0u, ov_004be9a0);
}