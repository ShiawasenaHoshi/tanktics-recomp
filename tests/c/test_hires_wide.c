#include "test.h"
#include "hires_diff.h"
#include "hires/hires.h"
#include "funcs.h"
#include "heap.h"

extern uint32_t g_reloc_0062ca08, g_reloc_0062dcc8;
const char *g_game_dir = "", *g_cd_dir = "";
static CPU cpu;

/* 0x448340 stack args: (x, y, mode, out_x*, out_y*); result in AL. The mode is the third
   stack argument (it selects the case in the callee), not EAX as the plan assumed. */

/* Same results as the original at W = 640, for every mode and a grid of points. */
static void test_448340_identity_640(void) {
    static const int xs[] = { -10, 0, 7, 8, 100, 167, 168, 400, 631, 632, 639, 640, 700, 1000 };
    static const int ys[] = { -10, 0, 8, 100, 471, 472, 479, 480, 600 };
    hires_set_wide(640);
    hires_wide_install();
    uint32_t v = hd_make_view(736, 552, 1);
    WMEM32(0x66ae88, v);
    WMEM16(v + 0x18, 640); WMEM16(v + 0x1a, 480); WMEM16(v + 0x20, 160);
    WMEM16(v + 0x1c, 736); WMEM16(v + 0x1e, 552);
    WMEM8(v + 0x40, 16); WMEM8(v + 0x3e, 16);
    WMEM8(v + 0x41, 8);
    uint32_t outp = v + 0x200;                      /* scratch inside the view block */
    for (int scroll = 0; scroll < 2; scroll++) {
        WMEM16(v + 4, (uint16_t)(scroll ? 5 : 0));
        WMEM16(v + 6, (uint16_t)(scroll ? 3 : 0));
        for (uint32_t mode = 0; mode <= 7; mode++)
            for (unsigned i = 0; i < sizeof xs / sizeof xs[0]; i++)
                for (unsigned j = 0; j < sizeof ys / sizeof ys[0]; j++) {
                    uint32_t a[5] = { (uint32_t)xs[i], (uint32_t)ys[j], mode, outp, outp + 2 };
                    WMEM32(outp, 0);
                    uint32_t r1 = hd_call_orig(&cpu, f_00448340, 5, a);
                    uint32_t o1 = MEM32(outp);
                    WMEM32(outp, 0);
                    uint32_t r2 = hd_call(&cpu, 0x448340, 5, a);
                    CHECK_EQ(r1 & 0xff, r2 & 0xff);
                    CHECK_EQ(o1, MEM32(outp));
                }
    }
}

/* Mode 2 is "inside the screen": at W = 1120, x = 700 is inside; +0x18 stays 640 afterwards. */
static void test_448340_wide_mode2(void) {
    hires_set_wide(1120);
    hires_wide_install();
    uint32_t v = hd_make_view(1472, 1104, 2);
    WMEM32(0x66ae88, v);
    WMEM16(v + 0x18, 640); WMEM16(v + 0x1a, 480); WMEM16(v + 0x20, 160);
    WMEM16(v + 4, 0); WMEM16(v + 6, 0);
    WMEM8(v + 0x41, 8);
    uint32_t outp = v + 0x200;
    uint32_t a[5] = { 700, 100, 2, outp, outp + 2 };
    uint32_t orig = hd_call_orig(&cpu, f_00448340, 5, a);
    uint32_t wide = hd_call(&cpu, 0x448340, 5, a);
    CHECK_EQ(orig & 0xff, 0);
    CHECK(wide & 0xff);
    CHECK_EQ(MEM16(v + 0x18), 640);
}

static void call_405830(uint32_t fn_or_addr, int via_dispatch, int px2_pixels, uint32_t out) {
    uint32_t a[14] = { (uint32_t)-710561, 710561, (uint32_t)-532921, 532921,
                       (uint32_t)-532921, 532921,
                       0, (uint32_t)px2_pixels << 16, 0, 551u << 16, 0, 0x3e80000u,
                       0x10000u, out };
    if (via_dispatch) hd_call(&cpu, fn_or_addr, 14, a);
    else hd_call_orig(&cpu, f_00405830, 14, a);
}

static void test_405830_wide_keeps_scale(void) {
    uint32_t v = hd_make_view(1472, 1104, 3);
    uint32_t o1 = v + 0x200, o2 = v + 0x300;
    hires_set_wide(640);
    call_405830(0, 0, 735, o1);
    call_405830(0x405830, 1, 735, o2);
    for (int k = 0; k < 12; k++) CHECK_EQ(MEM32(o1 + 4u * k), MEM32(o2 + 4u * k));   /* identity at 640 */
    hires_set_wide(1120);
    hires_wide_install();
    call_405830(0x405830, 1, 1215, o2);
    int32_t s1 = (int32_t)MEM32(o1), s2 = (int32_t)MEM32(o2);
    CHECK(s2 - s1 <= 2 && s1 - s2 <= 2);                                            /* same px per unit */
    int32_t t1 = (int32_t)MEM32(o1 + 12), t2 = (int32_t)MEM32(o2 + 12);
    CHECK_EQ(t2 - t1, 240 << 16);                                                   /* centre moved by (1215-735)/2 px */
    for (int k = 4; k < 12; k++) CHECK_EQ(MEM32(o1 + 4u * k), MEM32(o2 + 4u * k));  /* y and z untouched */
}

/* 0x4bd180 clamps x to out_w-1: a rect at x = 900 survives at W = 1120. */
static void test_bounds_fill_wide(void) {
    hires_set_wide(1120);
    hires_buf_install();
    uint32_t v = hd_make_view(1472, 1104, 3);
    uint32_t buf = MEM32(v + 0x2e);
    uint32_t args[5] = { 900u, 100u, 50u, 10u, 7u };
    for (uint32_t i = 0; i < 1472u * 1104u; i++) WMEM8(buf + i, 0);
    hd_call(&cpu, 0x4bd180, 5, args);
    CHECK_EQ(MEM8(buf + g_hires.anchor + 100u * 1472u + 900u), 7);
    CHECK_EQ(MEM8(buf + g_hires.anchor + 109u * 1472u + 949u), 7);
    CHECK_EQ(MEM8(buf + g_hires.anchor + 100u * 1472u + 950u), 0);
    CHECK_EQ(MEM8(buf + g_hires.anchor + 100u * 1472u + 1000u), 0);
}

/* The dirty-tile list is relocated; its init (0x40dbd0) points the write pointer at it. */
static void test_dirty_list_init(void) {
    hires_set_wide(1120);
    hires_buf_install();
    CHECK(g_reloc_0062ca08 != 0x62ca08u);
    CHECK_EQ(g_reloc_0062dcc8, g_reloc_0062ca08 + 4800u * 4u);
    /* The init only resets the counter when the first entry is non-zero (a pending tile). */
    uint32_t tile = heap_alloc(16, 1);
    WMEM32(g_reloc_0062ca08, tile);
    WMEM32(g_reloc_0062ca08 + 4u, 0);
    WMEM32(0x62dccc, 0);
    WMEM16(g_reloc_0062dcc8, 1);
    hd_call(&cpu, 0x40dbd0, 0, NULL);
    CHECK_EQ(MEM32(0x62dccc), g_reloc_0062ca08);
    CHECK_EQ(MEM16(g_reloc_0062dcc8), 0);
}

/* Every pitch writer (0x46c380, 0x46bf60, 0x46bb10, 0x46b920, 0x46b750) ends with 0x46c9a0, which
   rebuilds the main 3D projection in 0x46a120 (camera centre and 0x4059a0, both from view+0x1c).
   Inside the writer's wrapper +0x1c holds the physical pitch, so the world projection must still
   come out as with the logical width; otherwise 3D objects stay stretched until the next camera
   scroll. 0x46a120 is the only +0x1c reader in 0x46c9a0; the rest of it needs trig tables. */
static void call_46a120(CPU *c) { guest_call(c, 0x46a120u, 0, NULL, 1); }
static void writer_epilogue(CPU *c) { hires_sprites_with_pitch(c, call_46a120); c->ESP += 4u; }

static void snap_projection(uint32_t out[14]) {
    for (int k = 0; k < 12; k++) out[k] = MEM32(0x526d30u + 4u * (uint32_t)k);
    out[12] = MEM32(0x52c584u);
    out[13] = MEM32(0x52c5a4u);
}

static void test_writer_restores_world_projection(void) {
    hires_set_wide(1120);
    hires_wide_install();
    hires_sprites_install();
    uint32_t v = hd_make_view(1472, 1104, 5);
    WMEM16(v + 0x1c, (uint16_t)g_hires.ext_w);
    WMEM16(v + 0x1e, 552);
    WMEM16(v + 4, 300); WMEM16(v + 6, 200);
    WMEM16(v + 0x14, 944); WMEM16(v + 0x16, 464);
    WMEM16(v + 0x2a, 216); WMEM16(v + 0x2c, 44);
    WMEM16(v + 0, 128); WMEM16(v + 0xc, 64); WMEM16(v + 0xe, 32);  /* map size, tile geometry (0x448650) */
    WMEM8(v + 0x3c, 1); WMEM8(v + 0x40, 16);
    uint32_t ref[14], ref2[14], got[14];
    hd_call(&cpu, 0x46a120, 0, NULL);
    snap_projection(ref);
    hd_call(&cpu, 0x46a120, 0, NULL);
    snap_projection(ref2);
    for (int k = 0; k < 14; k++) CHECK_EQ(ref[k], ref2[k]);                 /* deterministic */
    hd_call_orig(&cpu, writer_epilogue, 0, NULL);
    snap_projection(got);
    CHECK_EQ(MEM16(v + 0x1c), (uint16_t)g_hires.ext_w);
    for (int k = 0; k < 14; k++) CHECK_EQ(ref[k], got[k]);
}

int main(int argc, char **argv) {
    CHECK(argc > 1 && hd_init(&cpu, argv[1]) == 0);
    test_448340_identity_640();
    test_448340_wide_mode2();
    test_405830_wide_keeps_scale();
    test_bounds_fill_wide();
    test_dirty_list_init();
    test_writer_restores_world_projection();
    TEST_MAIN_END;
}
