#include "hires/hires.h"
#include "dispatch.h"
#include "funcs.h"
#include "heap.h"

extern uint32_t g_reloc_00509c58;
extern uint32_t g_reloc_0062ca08;
extern uint32_t g_reloc_0062dcc8;

static uint32_t guest_arg(CPU *c, int i) {
    return MEM32(c->ESP + 4u + 4u * (uint32_t)i);
}

static int hires_buf_installed;

static uint32_t mask_nonneg(uint32_t v) { return v ? v : 0u; }

static void fill_rect(CPU *c, uint32_t addr, uint32_t w, int h, uint8_t color, int pitch) {
    uint32_t pos = addr + g_hires.anchor;
    uint32_t pat = (uint32_t)color * 0x01010101u;
    while (h-- > 0) {
        uint32_t x = 0;
        uint32_t p = pos;
        while (x + 4u <= w) {
            WMEM32(p, pat);
            p += 4u;
            x += 4u;
        }
        if (x + 2u <= w) {
            WMEM16(p, (uint16_t)(pat & 0xffffu));
            p += 2u;
            x += 2u;
        }
        if (x < w)
            WMEM8(p, color);
        pos += (uint32_t)pitch;
    }
}

static void ov_0042a7b0(CPU *c) {
    uint32_t addr = guest_arg(c, 0);
    uint32_t w = guest_arg(c, 1);
    int h = (int)guest_arg(c, 2);
    uint8_t color = (uint8_t)guest_arg(c, 3);
    fill_rect(c, addr, w, h, color, g_hires.buf_w);
    c->ESP += 4u;
}

static void ov_00405b30(CPU *c) {
    uint32_t base = guest_arg(c, 0);
    uint32_t view = hires_view();
    int rows = (int)(int16_t)MEM16(view + 0x1eu);
    int off = 0;
    /* Цель 3D — не обязательно мировой буфер (меню): там прежний шаг view+0x1c. */
    uint32_t buf = MEM32(view + 0x2eu);
    int pitch = (buf && base >= buf && base < buf + g_hires.buf_bytes)
                    ? g_hires.buf_w : (int)(int16_t)MEM16(view + 0x1cu);
    for (int row = rows - 1; row >= 0; row--) {
        WMEM32(g_reloc_00509c58 + (uint32_t)row * 4u, base + (uint32_t)off);
        off += pitch;
    }
    c->ESP += 4u;
}

static void ov_004bd160(CPU *c) {
    uint32_t view = hires_view();
    uint32_t buf = MEM32(view + 0x2eu);
    uint32_t args[3] = { buf, 0u, g_hires.buf_bytes };
    guest_call(c, 0x4182b0u, 3, args, 1);
    c->ESP += 4u;
}

static void ov_004bd180(CPU *c) {
    uint32_t ux = guest_arg(c, 0);
    uint32_t uy = guest_arg(c, 1);
    uint32_t w = guest_arg(c, 2);
    uint32_t h = guest_arg(c, 3);
    uint32_t color = guest_arg(c, 4);
    uint32_t view = MEM32(0x66ae88u);
    uint32_t buf = MEM32(view + 0x2eu);
    int pitch = g_hires.buf_w;

    uint32_t x2 = mask_nonneg(ux + w - 1u);
    if (x2 > (uint32_t)(g_hires.out_w - 1)) x2 = (uint32_t)(g_hires.out_w - 1);
    uint32_t y2 = mask_nonneg(uy + h - 1u);
    if (y2 > 0x1dfu) y2 = 0x1dfu;

    uint32_t x = mask_nonneg(ux);
    if (x > (uint32_t)(g_hires.out_w - 2)) x = (uint32_t)(g_hires.out_w - 1);
    uint32_t y = mask_nonneg(uy);
    if (y > 0x1deu) y = 0x1dfu;

    uint32_t start = buf + y * (uint32_t)pitch + x;
    if (start < buf || buf + g_hires.buf_bytes <= start) {
        uint32_t err[2] = { 0x6929f4u, 0x179u };
        guest_call(c, 0x40e100u, 2, err, 1);
    }
    uint32_t fw = x2 >= x ? x2 - x + 1u : 0u;
    uint32_t fh = y2 >= y ? y2 - y + 1u : 0u;
    if (fw == 0u || fh == 0u) {
        c->ESP += 4u;
        return;
    }
    uint32_t fa[4] = { start, fw, fh, color };
    guest_call(c, 0x42a7b0u, 4, fa, 1);
    c->ESP += 4u;
}

static void ov_004be8c0(CPU *c) {
    f_004be8c0(c);
    uint32_t view = MEM32(0x66ae88u);
    uint32_t old = MEM32(view + 0x2eu);
    uint32_t alloc_args[2] = { g_hires.buf_bytes, 0x47u };
    uint32_t ptr = guest_call(c, 0x417e70u, 2, alloc_args, 1);
    if (!ptr) {
        uint32_t err[2] = { 0x6929f4u, 0x50au };
        guest_call(c, 0x40e100u, 2, err, 1);
        return;
    }
    if (old) {
        uint32_t free_args[1] = { old };
        guest_call(c, 0x418060u, 1, free_args, 1);
    }
    WMEM32(view + 0x2eu, ptr);
}

void hires_buf_install(void) {
    if (hires_buf_installed)
        return;
    hires_buf_installed = 1;
    g_reloc_00509c58 = heap_alloc(1104u * 4u, 1);
    /* Dirty-tile list: 4x the original 1200 dword entries; the 16-bit counter sits right
       behind the list (as in the exe), because 0x40df50 uses its address as the loop end. */
    g_reloc_0062ca08 = heap_alloc(4800u * 4u + 4u, 1);
    g_reloc_0062dcc8 = g_reloc_0062ca08 + 4800u * 4u;
    override_add(0x4be8c0u, ov_004be8c0);
    override_add(0x4bd160u, ov_004bd160);
    override_add(0x4bd180u, ov_004bd180);
    override_add(0x42a7b0u, ov_0042a7b0);
    override_add(0x405b30u, ov_00405b30);
}