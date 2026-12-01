#include "test.h"
#include "hires_diff.h"
#include "hires/hires.h"
#include "funcs.h"
#include "heap.h"
#include "terrain_shapes.h"

const char *g_game_dir = "", *g_cd_dir = "";
static CPU cpu;

static void fill_logical(uint32_t buf, int pitch, int w, int h, uint32_t seed) {
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            WMEM8(buf + (uint32_t)y * (uint32_t)pitch + (uint32_t)x,
                  (uint8_t)((x * 31u + (uint32_t)y * 17u + seed * 13u) & 0xffu));
}

static void test_clear_is_same_on_same_geometry(void) {
    uint32_t v = hd_make_view(736, 552, 1);
    uint32_t buf = MEM32(v + 0x2e);
    CHECK(MEM8(buf + 1) != 0);
    CHECK(MEM8(buf + 0x632ff) != 0);
    hd_call_orig(&cpu, f_004bd160, 0, NULL);
    CHECK_EQ(MEM8(buf + 1), 0);
    CHECK_EQ(MEM8(buf + 0x632ff), 0);
}

static void test_cmp_rect_different_pitch(void) {
    uint32_t va = hd_make_view(1472, 4, 1);
    uint32_t a = MEM32(va + 0x2e);
    uint32_t vb = hd_make_view(1472, 4, 1);
    uint32_t b = MEM32(vb + 0x2e);
    for (int row = 0; row < 2; row++) {
        for (int col = 0; col < 8; col++) {
            WMEM8(a + (uint32_t)row * 736u + (uint32_t)col, 0);
            WMEM8(b + (uint32_t)row * 1472u + (uint32_t)col, 0);
        }
    }
    WMEM8(a + 736u + 5u, 2);
    WMEM8(b + 1472u + 5u, 2);
    CHECK_EQ(hd_cmp_rect(a, 736, b, 1472, 0, 0, 8, 2), 0);
    WMEM8(b + 1472u + 5u, 9);
    CHECK_EQ(hd_cmp_rect(a, 736, b, 1472, 0, 0, 8, 2), 1);
}

static void test_clear_bigbuf_matches_orig(void) {
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();

    uint32_t v1 = hd_make_view(736, 552, 5);
    uint32_t b1 = MEM32(v1 + 0x2e);
    fill_logical(b1, 736, 736, 552, 5u);

    uint32_t v2 = hd_make_view(1472, 1104, 5);
    uint32_t b2 = MEM32(v2 + 0x2e);
    fill_logical(b2, 1472, 736, 552, 5u);

    WMEM32(0x66ae88, v1);
    hd_call_orig(&cpu, f_004bd160, 0, NULL);
    WMEM32(0x66ae88, v2);
    hd_call(&cpu, 0x4bd160, 0, NULL);

    CHECK_EQ(hd_cmp_rect(b1, 736, b2, 1472, 0, 0, 736, 552), 0u);
    for (uint32_t i = 0; i < 1472u * 1104u; i++)
        CHECK_EQ(MEM8(b2 + i), 0);
}

static void test_fill_bigbuf_matches_orig(void) {
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();

    uint32_t v1 = hd_make_view(736, 552, 6);
    uint32_t b1 = MEM32(v1 + 0x2e);
    fill_logical(b1, 736, 736, 552, 6u);

    uint32_t v2 = hd_make_view(1472, 1104, 6);
    uint32_t b2 = MEM32(v2 + 0x2e);
    fill_logical(b2, 1472, 736, 552, 6u);

    uint32_t args1[4] = { b1, 37u, 9u, 0x42u };
    WMEM32(0x66ae88, v1);
    hd_call_orig(&cpu, f_0042a7b0, 4, args1);

    uint32_t args2[4] = { b2, 37u, 9u, 0x42u };
    WMEM32(0x66ae88, v2);
    hd_call(&cpu, 0x42a7b0, 4, args2);

    CHECK_EQ(hd_cmp_rect(b1, 736, b2, 1472, 0, 0, 736, 552), 0u);
}

static void test_rowtable_fill_bigbuf(void) {
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    uint32_t v = hd_make_view(1472, 1104, 2);
    uint32_t buf = MEM32(v + 0x2e);
    uint32_t a[1] = { buf };
    WMEM16(v + 0x1c, 736);
    WMEM16(v + 0x1e, 552);
    uint32_t after = MEM32(0x50a4f8);
    hd_call(&cpu, 0x405b30, 1, a);
    CHECK_EQ(MEM32(g_reloc_00509c58 + 551u * 4u), buf);
    CHECK_EQ(MEM32(g_reloc_00509c58 + 0), buf + 551u * 1472u);
    CHECK_EQ(MEM32(0x50a4f8), after);
}

static void test_bounds_fill_bigbuf(void) {
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    uint32_t v = hd_make_view(1472, 1104, 3);
    uint32_t buf = MEM32(v + 0x2e);
    uint32_t args[5] = { 10u, 20u, 7u, 3u, 0x55u };
    hd_call(&cpu, 0x4bd180, 5, args);
    CHECK_EQ(MEM8(buf + g_hires.anchor + 20u * 1472u + 10u), 0x55);
    CHECK_EQ(MEM8(buf + g_hires.anchor + 22u * 1472u + 16u), 0x55);
    CHECK(MEM8(buf + g_hires.anchor + 22u * 1472u + 17u) != 0x55);
    CHECK(MEM8(buf + g_hires.anchor + 23u * 1472u + 10u) != 0x55);
}

/* ov_004be8c0 requires COM/DDraw tail; covered by boot tests, not unit harness. */

static void copy_world_rows(uint32_t src, int ps, uint32_t dst, int pd) {
    for (int y = 0; y < 552; y++)
        for (int x = 0; x < 736; x++)
            WMEM8(dst + (uint32_t)y * (uint32_t)pd + (uint32_t)x,
                  MEM8(src + (uint32_t)y * (uint32_t)ps + (uint32_t)x));
}

static void test_window_copy_abf0(void) {
    uint32_t scrA = heap_alloc(640u * 480u, 1);
    uint32_t scrB = heap_alloc(640u * 480u, 1);
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 7);
    fill_logical(MEM32(v1 + 0x2e), 736, 736, 552, 7u);
    uint32_t a[2] = { MEM32(v1 + 0x2e), scrA };
    hd_call_orig(&cpu, f_0042abf0, 2, a);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_blit_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    copy_world_rows(MEM32(v1 + 0x2e), 736, MEM32(v2 + 0x2e), 1472);
    uint32_t b[2] = { MEM32(v2 + 0x2e), scrB };
    hd_call(&cpu, 0x42abf0, 2, b);
    CHECK_EQ(hd_cmp_rect(scrA, 640, scrB, 640, 168, 8, 464, 464), 0u);
}

static void test_window_copy_ac50(void) {
    uint32_t scrA = heap_alloc(640u * 480u, 1);
    uint32_t scrB = heap_alloc(640u * 480u, 1);
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 8);
    fill_logical(MEM32(v1 + 0x2e), 736, 736, 552, 8u);
    uint32_t a[2] = { MEM32(v1 + 0x2e), scrA };
    hd_call_orig(&cpu, f_0042ac50, 2, a);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_blit_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    copy_world_rows(MEM32(v1 + 0x2e), 736, MEM32(v2 + 0x2e), 1472);
    uint32_t b[2] = { MEM32(v2 + 0x2e), scrB };
    hd_call(&cpu, 0x42ac50, 2, b);
    CHECK_EQ(hd_cmp_rect(scrA, 640, scrB, 640, 8, 8, 624, 464), 0u);
}

static void test_minimap_copy(void) {
    uint32_t scrA = heap_alloc(640u * 480u, 1);
    uint32_t scrB = heap_alloc(640u * 480u, 1);
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 9);
    fill_logical(MEM32(v1 + 0x2e), 736, 736, 552, 9u);
    uint32_t a[2] = { scrA, MEM32(v1 + 0x2e) };
    hd_call_orig(&cpu, f_0042ad20, 2, a);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_blit_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    copy_world_rows(MEM32(v1 + 0x2e), 736, MEM32(v2 + 0x2e), 1472);
    uint32_t b[2] = { scrB, MEM32(v2 + 0x2e) };
    hd_call(&cpu, 0x42ad20, 2, b);
    CHECK_EQ(hd_cmp_rect(scrA, 640, scrB, 640, 0, 0, 640, 480), 0u);
}

static void test_a8c0_screen_grab(void) {
    uint32_t outA = heap_alloc(640u * 480u, 1);
    uint32_t outB = heap_alloc(640u * 480u, 1);
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 11);
    fill_logical(MEM32(v1 + 0x2e), 736, 736, 552, 11u);
    uint32_t a[2] = { MEM32(v1 + 0x2e), outA };
    hd_call_orig(&cpu, f_0042a8c0, 2, a);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_blit_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    copy_world_rows(MEM32(v1 + 0x2e), 736, MEM32(v2 + 0x2e), 1472);
    uint32_t b[2] = { MEM32(v2 + 0x2e), outB };
    hd_call(&cpu, 0x42a8c0, 2, b);
    CHECK_EQ(hd_cmp_rect(outA, 640, outB, 640, 0, 0, 640, 480), 0u);
}

static void test_picture_blit_be9a0(void) {
    static const uint32_t pic_pitch = 0x280u;
    static const uint32_t pic_h = 0x1e0u;
    static const uint32_t dst_x = 0x30u;
    static const uint32_t dst_y = 0x24u;
    uint32_t pic = heap_alloc(pic_pitch * pic_h, 1);
    fill_logical(pic, (int)pic_pitch, (int)pic_pitch, (int)pic_h, 13u);

    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 14);
    uint32_t w1 = MEM32(v1 + 0x2e);
    fill_logical(w1, 736, 736, 552, 14u);
    uint32_t a1[11] = {
        0u, 0u, pic_pitch, pic_h, dst_x, dst_y, pic_pitch, pic_h, pic, w1, 736u,
    };
    hd_call_orig(&cpu, f_004be9a0, 11, a1);

    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_blit_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    uint32_t w2 = MEM32(v2 + 0x2e);
    copy_world_rows(w1, 736, w2, 1472);
    uint32_t a2[11] = {
        0u, 0u, pic_pitch, pic_h, dst_x, dst_y, pic_pitch, pic_h, pic,
        w2, 0xabcd02e0u,
    };
    hd_call(&cpu, 0x4be9a0, 11, a2);
    CHECK_EQ(hd_cmp_rect(w1, 736, w2, 1472, (int)dst_x, (int)dst_y, (int)pic_pitch, (int)pic_h), 0u);
}

static void test_anchor_f5b0(void) {
    static const uint32_t k_anchor_glob = 0x62e2d0u;
    static const uint32_t k_clip_x = 0x62e2c0u;
    static const uint32_t k_clip_y = 0x62e2c4u;
    static const uint32_t k_clip_w = 0x62e2d4u;
    static const uint32_t k_clip_h = 0x62e2a8u;

    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 15);
    uint32_t w1 = MEM32(v1 + 0x2e);
    WMEM32(0x66ae88u, v1);
    uint32_t a1[5] = { w1 + 0x67b0u, 5u, 10u, 100u, 80u };
    hd_call_orig(&cpu, f_0040f5b0, 5, a1);
    CHECK_EQ(MEM32(k_anchor_glob), w1 + 0x67b0u);
    uint32_t cx = MEM32(k_clip_x);
    uint32_t cy = MEM32(k_clip_y);
    uint32_t cw = MEM32(k_clip_w);
    uint32_t ch = MEM32(k_clip_h);

    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_blit_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    uint32_t w2 = MEM32(v2 + 0x2e);
    WMEM32(0x66ae88u, v2);
    uint32_t a2[5] = { w2 + 0x67b0u, 5u, 10u, 100u, 80u };
    hd_call(&cpu, 0x40f5b0, 5, a2);
    CHECK_EQ(MEM32(k_anchor_glob), w2 + g_hires.anchor);
    CHECK_EQ(MEM32(k_clip_x), cx);
    CHECK_EQ(MEM32(k_clip_y), cy);
    CHECK_EQ(MEM32(k_clip_w), cw);
    CHECK_EQ(MEM32(k_clip_h), ch);
}

static void test_scroll_row_table(void) {
    CHECK_EQ(hires_scroll_row_table_check(), 0);
}

static void test_scroll_a760(void) {
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 20);
    uint32_t b1 = MEM32(v1 + 0x2e);
    fill_logical(b1, 736, 736, 552, 20u);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    uint32_t b2 = MEM32(v2 + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);
    int P = g_hires.buf_w;
    uint32_t args1[4] = {b1 + 40u * 736u + 50u, b1 + 10u * 736u + 20u, 200u, 5u};
    uint32_t args2[4] = {
        b2 + 40u * (uint32_t)P + 50u, b2 + 10u * (uint32_t)P + 20u, 200u, 5u,
    };
    hd_call_orig(&cpu, f_0042a760, 4, args1);
    hd_call(&cpu, 0x42a760, 4, args2);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);
}

static void test_scroll_a820(void) {
    hires_set_mode(HIRES_OFF);
    uint32_t b1 = MEM32(hd_make_view(736, 552, 21) + 0x2e);
    fill_logical(b1, 736, 736, 552, 21u);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    uint32_t b2 = MEM32(hd_make_view(1472, 1104, 0) + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);
    int P = g_hires.buf_w;
    uint32_t args1[4] = {b1, b1 + 5u * 736u, 300u, 4u};
    uint32_t args2[4] = {b2, b2 + 5u * (uint32_t)P, 300u, 4u};
    hd_call_orig(&cpu, f_0042a820, 4, args1);
    hd_call(&cpu, 0x42a820, 4, args2);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);
}

static void test_scroll_a820_narrow(void) {
    hires_set_mode(HIRES_OFF);
    uint32_t b1 = MEM32(hd_make_view(736, 552, 28) + 0x2e);
    fill_logical(b1, 736, 736, 552, 28u);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    uint32_t b2 = MEM32(hd_make_view(1472, 1104, 0) + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);
    int P = g_hires.buf_w;
    for (uint32_t w = 1u; w <= 3u; w++) {
        fill_logical(b1, 736, 736, 552, 28u + w);
        copy_world_rows(b1, 736, b2, 1472);
        uint32_t args1[4] = {b1 + 12u * 736u + 40u + w, b1 + 8u * 736u + 40u, w, 3u};
        uint32_t args2[4] = {
            b2 + 12u * (uint32_t)P + 40u + w, b2 + 8u * (uint32_t)P + 40u, w, 3u,
        };
        hd_call_orig(&cpu, f_0042a820, 4, args1);
        hd_call(&cpu, 0x42a820, 4, args2);
        CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);
    }
}

static void test_scroll_a980_strip(void) {
    uint32_t tile = heap_alloc(64u * 32u, 1);
    fill_logical(tile, 64, 64, 32, 22u);

    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 22);
    uint32_t b1 = MEM32(v1 + 0x2e);
    fill_logical(b1, 736, 736, 552, 22u);

    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    uint32_t b2 = MEM32(v2 + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);

    uint32_t a1[4] = {(48u << 16) | 64u, (3u << 16) | 8u, tile, b1 + 0x67b0u};
    hd_call_orig(&cpu, f_0042a980, 4, a1);
    hires_scroll_install();
    uint32_t a2[4] = {(48u << 16) | 64u, (3u << 16) | 8u, tile, b2 + g_hires.anchor};
    hd_call(&cpu, 0x42a980, 4, a2);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, g_hires.buf_w, 0, 0, 736, 552), 0u);
}

static void test_scroll_a8f0_strip(void) {
    uint32_t tile = heap_alloc(64u * 16u, 1);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 64; x++)
            WMEM8(tile + (uint32_t)y * 64u + (uint32_t)x, (x + y) & 1 ? (uint8_t)(x + y) : 0);

    hires_set_mode(HIRES_OFF);
    uint32_t b1 = MEM32(hd_make_view(736, 552, 23) + 0x2e);
    fill_logical(b1, 736, 736, 552, 23u);

    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    uint32_t b2 = MEM32(hd_make_view(1472, 1104, 0) + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);

    uint32_t a1[4] = {(32u << 16) | 64u, (5u << 16) | 6u, tile, b1 + 0x67b0u};
    hd_call_orig(&cpu, f_0042a8f0, 4, a1);
    hires_scroll_install();
    uint32_t a2[4] = {(32u << 16) | 64u, (5u << 16) | 6u, tile, b2 + g_hires.anchor};
    hd_call(&cpu, 0x42a8f0, 4, a2);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, g_hires.buf_w, 0, 0, 736, 552), 0u);
}

static void test_scroll_same_row_horiz(void) {
    hires_set_mode(HIRES_OFF);
    uint32_t b1 = MEM32(hd_make_view(736, 552, 27) + 0x2e);
    fill_logical(b1, 736, 736, 552, 27u);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    uint32_t b2 = MEM32(hd_make_view(1472, 1104, 0) + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);
    int P = g_hires.buf_w;
    uint32_t r = 36u, c = 48u, dx = 8u;
    uint32_t args1[4] = {
        b1 + r * 736u + c + dx, b1 + r * 736u + c, 200u, 5u,
    };
    uint32_t args2[4] = {
        b2 + r * (uint32_t)P + c + dx, b2 + r * (uint32_t)P + c, 200u, 5u,
    };
    hd_call_orig(&cpu, f_0042a760, 4, args1);
    hd_call(&cpu, 0x42a760, 4, args2);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);
}

static void test_scroll_a760_down_overlap(void) {
    hires_set_mode(HIRES_OFF);
    uint32_t b1 = MEM32(hd_make_view(736, 552, 29) + 0x2e);
    fill_logical(b1, 736, 736, 552, 29u);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    uint32_t b2 = MEM32(hd_make_view(1472, 1104, 0) + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);
    int P = g_hires.buf_w;
    uint32_t args1[4] = {b1 + 20u * 736u + 60u, b1 + 28u * 736u + 60u, 180u, 6u};
    uint32_t args2[4] = {
        b2 + 20u * (uint32_t)P + 60u, b2 + 28u * (uint32_t)P + 60u, 180u, 6u,
    };
    hd_call_orig(&cpu, f_0042a760, 4, args1);
    hd_call(&cpu, 0x42a760, 4, args2);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);
}

/* Старшие 16 бит X: uint32_t(p1>>16), не (int16_t)(p1>>16) — 0xFFD0 vs −16. */
static void test_scroll_strip_high_x(void) {
    uint32_t tile = heap_alloc(32u * 4u, 1);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 32; x++)
            WMEM8(tile + (uint32_t)y * 32u + (uint32_t)x, (uint8_t)(0xa0 + x + y));

    hires_set_mode(HIRES_OFF);
    uint32_t b1 = MEM32(hd_make_view(736, 552, 30) + 0x2e);
    fill_logical(b1, 736, 736, 552, 30u);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    uint32_t b2 = MEM32(hd_make_view(1472, 1104, 0) + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);

    uint32_t pack = (0xFFD0u << 16) | 32u;
    uint32_t a1[4] = {pack, (36u << 16) | 4u, tile, b1 + 0x67b0u};
    hd_call_orig(&cpu, f_0042a980, 4, a1);
    uint32_t a2[4] = {pack, (36u << 16) | 4u, tile, b2 + g_hires.anchor};
    hd_call(&cpu, 0x42a980, 4, a2);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, g_hires.buf_w, 0, 0, 736, 552), 0u);

    fill_logical(b1, 736, 736, 552, 31u);
    copy_world_rows(b1, 736, b2, 1472);
    uint32_t a3[4] = {pack, (38u << 16) | 4u, tile, b1 + 0x67b0u};
    hd_call_orig(&cpu, f_0042a8f0, 4, a3);
    uint32_t a4[4] = {pack, (38u << 16) | 4u, tile, b2 + g_hires.anchor};
    hd_call(&cpu, 0x42a8f0, 4, a4);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, g_hires.buf_w, 0, 0, 736, 552), 0u);
}

static void scroll_a760_one(uint32_t b1, uint32_t b2, int P,
                            uint32_t src_row, uint32_t src_col,
                            uint32_t dst_row, uint32_t dst_col,
                            uint32_t w, uint32_t rows) {
    uint32_t args1[4] = {
        b1 + src_row * 736u + src_col, b1 + dst_row * 736u + dst_col, w, rows,
    };
    uint32_t args2[4] = {
        b2 + src_row * (uint32_t)P + src_col,
        b2 + dst_row * (uint32_t)P + dst_col,
        w,
        rows,
    };
    hd_call_orig(&cpu, f_0042a760, 4, args1);
    hd_call(&cpu, 0x42a760, 4, args2);
}

static void test_scroll_a760_overlap_bidir(void) {
    hires_set_mode(HIRES_OFF);
    uint32_t b1 = MEM32(hd_make_view(736, 552, 37) + 0x2e);
    fill_logical(b1, 736, 736, 552, 37u);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    uint32_t b2 = MEM32(hd_make_view(1472, 1104, 0) + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);
    int P = g_hires.buf_w;

    /* dst выше src по строкам, overlap < height */
    scroll_a760_one(b1, b2, P, 28u, 60u, 20u, 60u, 180u, 6u);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);

    fill_logical(b1, 736, 736, 552, 38u);
    copy_world_rows(b1, 736, b2, 1472);
    /* dst ниже src, overlap < height */
    scroll_a760_one(b1, b2, P, 30u, 80u, 35u, 80u, 240u, 15u);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);

    fill_logical(b1, 736, 736, 552, 39u);
    copy_world_rows(b1, 736, b2, 1472);
    /* та же строка: dst левее и правее src */
    scroll_a760_one(b1, b2, P, 36u, 48u, 36u, 40u, 200u, 5u);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);

    fill_logical(b1, 736, 736, 552, 40u);
    copy_world_rows(b1, 736, b2, 1472);
    scroll_a760_one(b1, b2, P, 36u, 40u, 36u, 48u, 200u, 5u);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, P, 0, 0, 736, 552), 0u);
}

static void scroll_e8b0_once(uint32_t seed, int16_t dx, int16_t dy) {
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, seed);
    uint32_t b1 = MEM32(v1 + 0x2e);
    fill_logical(b1, 736, 736, 552, seed);
    WMEM16(v1 + 0x14, 400);
    WMEM16(v1 + 0x16, 100);
    WMEM16(v1 + 0x1c, 736);
    WMEM16(v1 + 0x1e, 552);
    WMEM16(v1 + 0x36, (uint16_t)dx);
    WMEM16(v1 + 0x38, (uint16_t)dy);
    WMEM16(v1 + 8, 48);
    WMEM16(v1 + 10, 36);
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    WMEM16(v2 + 0x14, 400);
    WMEM16(v2 + 0x16, 100);
    WMEM16(v2 + 0x36, (uint16_t)dx);
    WMEM16(v2 + 0x38, (uint16_t)dy);
    WMEM16(v2 + 8, 48);
    WMEM16(v2 + 10, 36);
    uint32_t b2 = MEM32(v2 + 0x2e);
    copy_world_rows(b1, 736, b2, 1472);

    WMEM32(0x66ae88, v1);
    hd_call_orig(&cpu, f_0043e8b0, 0, NULL);

    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_scroll_install();
    WMEM32(0x66ae88, v2);
    hd_call(&cpu, 0x43e8b0, 0, NULL);
    CHECK_EQ(hd_cmp_rect(b1, 736, b2, g_hires.buf_w, 0, 0, 736, 552), 0u);
    CHECK_EQ(MEM16(v2 + 0x1c), 736);
}

static void test_scroll_e8b0_deltas(void) {
    scroll_e8b0_once(25u, 8, 0);
    scroll_e8b0_once(26u, 0, 6);
    scroll_e8b0_once(32u, 12, 4);
    scroll_e8b0_once(33u, (int16_t)-8, 0);
    scroll_e8b0_once(34u, 0, (int16_t)-5);
    scroll_e8b0_once(35u, (int16_t)-6, (int16_t)-4);
}

static void test_pitch_ab80_world_src(void) {
    uint32_t scrA = heap_alloc(640u * 480u, 1);
    uint32_t scrB = heap_alloc(640u * 480u, 1);
    hires_set_mode(HIRES_OFF);
    uint32_t v1 = hd_make_view(736, 552, 12);
    uint32_t w1 = MEM32(v1 + 0x2e);
    fill_logical(w1, 736, 736, 552, 12u);
    uint32_t v2 = hd_make_view(1472, 1104, 0);
    WMEM16(v2 + 0x1c, 736);
    WMEM16(v2 + 0x1e, 552);
    uint32_t w2 = MEM32(v2 + 0x2e);
    copy_world_rows(w1, 736, w2, 1472);
    uint32_t args[9] = {
        w1 + 0x67b0u, scrA, 736u, 0u, 0u, 80u, 40u, 8u, 8u,
    };
    hd_call_orig(&cpu, f_0042ab80, 9, args);
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_blit_install();
    uint32_t args2[9] = {
        w2 + g_hires.anchor, scrB, 736u, 0u, 0u, 80u, 40u, 8u, 8u,
    };
    hd_call(&cpu, 0x42ab80, 9, args2);
    CHECK_EQ(hd_cmp_rect(scrA, 640, scrB, 640, 8, 8, 80, 40), 0u);
}

/* Цель 3D вне мирового буфера (меню): шаг строки остаётся view+0x1c. */
static void test_rowtable_non_world_target(void) {
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    uint32_t v = hd_make_view(1472, 1104, 2);
    WMEM16(v + 0x1c, 640);
    WMEM16(v + 0x1e, 480);
    uint32_t other = heap_alloc(640u * 480u, 1);
    uint32_t a[1] = { other };
    hd_call(&cpu, 0x405b30, 1, a);
    CHECK_EQ(MEM32(g_reloc_00509c58 + 479u * 4u), other);
    CHECK_EQ(MEM32(g_reloc_00509c58 + 0), other + 479u * 640u);
}

/* Стрелки 0x43a440: оригинал на 736 против замены на 1472. */
static void test_sprite_a440(void) {
    static const int pos[][2] = { {10, 10}, {40, 30}, {70, 70}, {5, 60}, {100, 20}, {90, 90}, {60, 5} };
    uint32_t total_changed = 0;
    WMEM32(0x52c020, 0x3f800000u); /* float 1.0 */
    uint32_t pr = heap_alloc(0x40, 1);
    WMEM8(pr + 0x19, 0x40); WMEM8(pr + 0x1a, 0x40);
    WMEM8(pr + 0x1b, 0xc0); WMEM8(pr + 0x1e, 0xc0);
    WMEM32(0x52c380, pr);
    uint32_t spr = heap_alloc(64u * 64u, 1);
    for (uint32_t i = 0; i < 64u * 64u; i++)
        WMEM8(spr + i, (uint8_t)((i * 7u + 3u) % 5u ? (i * 13u + 1u) & 0xffu : 0u)); /* есть нули */
    const uint32_t idx = 1, kind = 3;
    WMEM32(0x668088 + idx * 8, spr);
    WMEM16(0x66808c + idx * 8, 64);
    uint32_t rec = 0x6680b0 + (kind + idx * 0x26) * 6;
    WMEM8(rec, 20); WMEM8(rec + 1, 16);
    WMEM16(rec + 2, 4); WMEM16(rec + 4, 2);
    for (unsigned i = 0; i < sizeof pos / sizeof pos[0]; i++) {
        uint32_t v1 = hd_make_view(736, 552, 5);
        uint32_t v2 = hd_make_view(1472, 1104, 7);
        uint32_t b1 = MEM32(v1 + 0x2e), b2 = MEM32(v2 + 0x2e);
        WMEM16(v1, 128); WMEM16(v1 + 2, 128);
        WMEM16(v2, 128); WMEM16(v2 + 2, 128);
        WMEM16(v2 + 0x1c, 736);
        WMEM16(v2 + 0x1e, 552);
        fill_logical(b1, 736, 736, 552, 1);
        fill_logical(b2, 1472, 736, 552, 1);
        uint32_t snap = heap_alloc(736u * 552u, 1);
        for (int y = 0; y < 552; y++)
            for (int x = 0; x < 736; x++)
                WMEM8(snap + (uint32_t)y * 736u + (uint32_t)x, MEM8(b1 + (uint32_t)y * 736u + (uint32_t)x));
        uint32_t a[4] = { kind, (uint32_t)pos[i][0], (uint32_t)pos[i][1], idx };
        WMEM32(0x66ae88, v1);
        hd_call_orig(&cpu, f_0043a440, 4, a);
        hires_set_mode(HIRES_BIGBUF);
        hires_buf_install();
        hires_scroll_install();
        WMEM32(0x66ae88, v2);
        uint32_t a2[4] = { kind, (uint32_t)pos[i][0], (uint32_t)pos[i][1], idx };
        hd_call(&cpu, 0x43a440, 4, a2);
        CHECK_EQ(hd_cmp_rect(b1, 736, b2, g_hires.buf_w, 0, 0, 736, 552), 0u);
        CHECK_EQ(MEM16(v2 + 0x1c), 736);
        total_changed += hd_cmp_rect(snap, 736, b1, 736, 0, 0, 736, 552);
    }
    CHECK(total_changed > 100u); /* не вакуумный тест */
}

static void test_terrain_all_shapes(void) {
    hires_set_mode(HIRES_BIGBUF);
    hires_buf_install();
    hires_terrain_install();
    int nonempty = 0;
    for (int k = 0; k < 64; k++) {
        int dxmin = 99, dxmax = -99, dymin = 99, dymax = -99;
        for (uint32_t i = SHAPE_START[k]; i < SHAPE_START[k + 1]; i++) {
            if (SHAPE_PIX[i].dx < dxmin) dxmin = SHAPE_PIX[i].dx;
            if (SHAPE_PIX[i].dx > dxmax) dxmax = SHAPE_PIX[i].dx;
            if (SHAPE_PIX[i].dy < dymin) dymin = SHAPE_PIX[i].dy;
            if (SHAPE_PIX[i].dy > dymax) dymax = SHAPE_PIX[i].dy;
        }
        int has = SHAPE_START[k + 1] > SHAPE_START[k];
        if (!has) { dxmin = dymin = 0; dxmax = dymax = 0; }
        nonempty += has;
        /* anchors: corners of the logical buffer, centre, negative tile-relative coords (ax<48, ay<36) */
        int pos[][2] = {
            {-dxmin, -dymin},                   /* top-left corner pixel exactly at (0,0) */
            {735 - dxmax, 551 - dymax},         /* bottom-right corner */
            {735 - dxmax, -dymin},
            {-dxmin, 551 - dymax},
            {10, 5},                            /* tile_x < view_x, tile_y < view_y */
            {368, 276},
            {47 + k, 200 + k},
        };
        for (unsigned n = 0; n < sizeof pos / sizeof pos[0]; n++) {
            uint32_t d = hd_terrain_case_diff(&cpu, k, pos[n][0], pos[n][1], 11u + (uint32_t)k * 7u + n);
            if (d) fprintf(stderr, "shape 0x%x pos %u: %u px differ\n", k, n, d);
            CHECK_EQ(d, 0);
            /* non-vacuous: the original really drew the shape (it covers its pixel count unless values coincide) */
            if (has) CHECK(hd_terrain_last_changed() > SHAPE_START[k + 1] - SHAPE_START[k] - SHAPE_START[k + 1] / 64 - 80);
            else CHECK_EQ(hd_terrain_last_changed(), 0);
        }
    }
    CHECK_EQ(nonempty, 47);
}

static void test_terrain_fuzz(void) {
    uint32_t d = hd_terrain_fuzz_diff(&cpu, 1234u, 600);
    CHECK_EQ(d, 0);
    CHECK(hd_terrain_last_changed() > 40000);   /* many iterations really draw */
}

static void test_terrain_row_table_linear(void) {
    for (int i = 0; i < 636; i++)
        CHECK_EQ((int32_t)MEM32(0x692000u + 4u * (uint32_t)i), (i - 36) * 736);
}

int main(int argc, char **argv) {
    CHECK(argc > 1 && hd_init(&cpu, argv[1]) == 0);
    test_clear_is_same_on_same_geometry();
    test_cmp_rect_different_pitch();
    test_clear_bigbuf_matches_orig();
    test_fill_bigbuf_matches_orig();
    test_rowtable_fill_bigbuf();
    test_bounds_fill_bigbuf();
    test_window_copy_abf0();
    test_window_copy_ac50();
    test_minimap_copy();
    test_a8c0_screen_grab();
    test_picture_blit_be9a0();
    test_anchor_f5b0();
    test_scroll_row_table();
    test_scroll_a760();
    test_scroll_a820();
    test_scroll_a820_narrow();
    test_scroll_a980_strip();
    test_scroll_a8f0_strip();
    test_scroll_strip_high_x();
    test_scroll_same_row_horiz();
    test_scroll_a760_down_overlap();
    test_scroll_a760_overlap_bidir();
    test_scroll_e8b0_deltas();
    test_rowtable_non_world_target();
    test_sprite_a440();
    test_pitch_ab80_world_src();
    test_terrain_row_table_linear();
    test_terrain_all_shapes();
    test_terrain_fuzz();
    TEST_MAIN_END;
}