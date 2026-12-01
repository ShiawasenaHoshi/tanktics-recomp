#include <stdint.h>
#include "hires/hires.h"
#include "dispatch.h"
#include "funcs.h"

static uint32_t guest_arg(CPU *c, int i) {
    return MEM32(c->ESP + 4u + 4u * (uint32_t)i);
}

static int scroll_installed;

#define SCROLL_ROW_BIAS 0x24
#define K_ROW_TABLE     0x626398u
#define LOG_W           ((uint32_t)g_hires.ext_w)
#define LOG_ANCHOR      (36u * LOG_W + 48u)

static uint32_t scroll_row_byte(int table_idx) {
    if (g_hires.mode == HIRES_OFF)
        return MEM32(K_ROW_TABLE + (uint32_t)table_idx * 4u);
    int32_t row = (int32_t)table_idx - (int32_t)SCROLL_ROW_BIAS;
    return (uint32_t)row * (uint32_t)g_hires.buf_w;
}

/* Оригинал: base(якорь) + table[row] + X; линейно от начала буфера с шагом 736. */
static uint32_t strip_dst(uint32_t anchor, int row0, int row, uint32_t x) {
    uint32_t off = LOG_ANCHOR + (uint32_t)(row0 + row) * LOG_W + x;
    uint32_t buf = anchor - g_hires.anchor;
    return buf + (off / LOG_W) * (uint32_t)g_hires.buf_w + (off % LOG_W);
}

/* rows==0: оригинал — do {…} while (--rows) (никогда не выходит); здесь — 0 итераций. */
static void copy_rows_fwd(uint32_t src, uint32_t dst, uint32_t w, int rows, int pitch) {
    int skip = pitch - (int)w;
    for (int row = 0; row < rows; row++) {
        for (uint32_t x = 0; x < w; x++) {
            WMEM8(dst++, MEM8(src++));
        }
        src += (uint32_t)skip;
        dst += (uint32_t)skip;
    }
}

static void copy_row_bwd_chunk(uint32_t ps, uint32_t pd, uint32_t w) {
    uint32_t nd = w >> 2;
    uint32_t rem = w & 3u;
    if (nd == 0 || rem == 0) {
        for (uint32_t i = nd; i > 0; i--) {
            ps -= 4u;
            pd -= 4u;
            WMEM32(pd, MEM32(ps));
        }
        return;
    }
    for (uint32_t i = nd; i > 0; i--) {
        ps -= 4u;
        pd -= 4u;
        WMEM32(pd, MEM32(ps));
    }
    for (uint32_t i = rem; i > 0; i--) {
        ps--;
        pd--;
        WMEM8(pd, MEM8(ps));
    }
}

/* rows==0: см. copy_rows_fwd. При w<4 или w%4==0 оригинал копирует только dword-часть (0..n раз). */
static void copy_rows_bwd(uint32_t src_base, uint32_t dst_base, uint32_t w, int rows, int pitch) {
    (void)pitch;
    for (int row = rows; row > 0; row--) {
        uint32_t off = scroll_row_byte(row + 0x23);
        uint32_t ps = src_base + off + w;
        uint32_t pd = dst_base + off + w;
        copy_row_bwd_chunk(ps, pd, w);
    }
}

/* rows==0: оригинал — do/while (см. copy_rows_fwd). */
static void ov_0042a760(CPU *c) {
    uint32_t src = guest_arg(c, 0);
    uint32_t dst = guest_arg(c, 1);
    uint32_t w = guest_arg(c, 2);
    int rows = (int)guest_arg(c, 3);
    copy_rows_fwd(src, dst, w, rows, g_hires.buf_w);
    c->ESP += 4u;
}

static void ov_0042a820(CPU *c) {
    uint32_t src = guest_arg(c, 0);
    uint32_t dst = guest_arg(c, 1);
    uint32_t w = guest_arg(c, 2);
    int rows = (int)guest_arg(c, 3);
    copy_rows_bwd(src, dst, w, rows, g_hires.buf_w);
    c->ESP += 4u;
}

static void ov_0042a8f0(CPU *c) {
    uint32_t p1 = guest_arg(c, 0);
    uint32_t p2 = guest_arg(c, 1);
    uint32_t src = guest_arg(c, 2);
    uint32_t base = guest_arg(c, 3);
    int w = (int)(uint16_t)p1;
    int height = (int)(uint16_t)p2;
    uint32_t x0 = (uint32_t)(p1 >> 16);
    int row0 = (int)(int16_t)(p2 >> 16);

    /* rows==0: оригинал крутит do/while до переполнения счётчика строк. */
    for (int row = 0; row < height; row++) {
        uint32_t s = src;
        for (int x = 0; x < w; x++) {
            if (MEM8(s) != 0)
                WMEM8(strip_dst(base, row0, row, x0 + (uint32_t)x), MEM8(s));
            s++;
        }
        src = s;
    }
    c->ESP += 4u;
}

static void ov_0042a980(CPU *c) {
    uint32_t p1 = guest_arg(c, 0);
    uint32_t p2 = guest_arg(c, 1);
    uint32_t src = guest_arg(c, 2);
    uint32_t base = guest_arg(c, 3);
    int w = (int)(uint16_t)p1;
    int height = (int)(uint16_t)p2;
    uint32_t x0 = (uint32_t)(p1 >> 16);
    int row0 = (int)(int16_t)(p2 >> 16);

    /* rows==0: оригинал крутит do/while до переполнения счётчика строк. */
    for (int row = 0; row < height; row++) {
        uint32_t s = src;
        for (int x = 0; x < w; x++) {
            WMEM8(strip_dst(base, row0, row, x0 + (uint32_t)x), MEM8(s));
            s++;
        }
        src += (uint32_t)w;
    }
    c->ESP += 4u;
}

/* Пока делегат: адресация строк внутри использует view+0x1c как байтовый шаг. */
static void ov_0043e8b0(CPU *c) {
    uint32_t view = hires_view();
    uint16_t saved = MEM16(view + 0x1cu);
    WMEM16(view + 0x1c, (uint16_t)g_hires.buf_w);
    f_0043e8b0(c);
    WMEM16(view + 0x1c, saved);
}

/* Стрелки/маркеры: view+0x1c — шаг строки; сжатые callee читают только другие поля. */
static void ov_0043a440(CPU *c) {
    uint32_t view = hires_view();
    uint16_t saved = MEM16(view + 0x1cu);
    WMEM16(view + 0x1c, (uint16_t)g_hires.buf_w);
    f_0043a440(c);
    WMEM16(view + 0x1c, saved);
}

void hires_scroll_install(void) {
    if (scroll_installed)
        return;
    scroll_installed = 1;
    override_add(0x42a760u, ov_0042a760);
    override_add(0x42a820u, ov_0042a820);
    override_add(0x42a8f0u, ov_0042a8f0);
    override_add(0x42a980u, ov_0042a980);
    override_add(0x43a440u, ov_0043a440);
    override_add(0x43e8b0u, ov_0043e8b0); /* view+0x1c → phys pitch на время scroll */
}

int hires_scroll_row_table_check(void) {
    for (int row = -36; row < g_hires.ext_h; row++) {
        int idx = row + SCROLL_ROW_BIAS;
        uint32_t expect = (uint32_t)row * LOG_W;
        uint32_t got = MEM32(K_ROW_TABLE + (uint32_t)idx * 4u);
        if (got != expect)
            return (row == 0) ? -1 : row;
    }
    return 0;
}