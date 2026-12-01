#include "test.h"
#include "hires/hires.h"

static void test_off(void) {
    HiresGeom g; hires_geom(HIRES_OFF, &g);
    CHECK_EQ(g.buf_w, 736); CHECK_EQ(g.buf_h, 552);
    CHECK_EQ(g.buf_bytes, 0x63300u); CHECK_EQ(g.anchor, 0x67b0u);
    CHECK_EQ(g.win_x, 216); CHECK_EQ(g.win_y, 44); CHECK_EQ(g.win_w, 464);
    CHECK_EQ(g.out_w, 640);
}
static void test_bigbuf(void) {
    HiresGeom g; hires_geom(HIRES_BIGBUF, &g);
    CHECK_EQ(g.scale, 1); CHECK_EQ(g.buf_w, 1472); CHECK_EQ(g.buf_h, 1104);
    CHECK_EQ(g.buf_bytes, 0x18cc00u); CHECK_EQ(g.anchor, 36u * 1472 + 48);
    CHECK_EQ(g.win_x, 216); CHECK_EQ(g.win_w, 464);
    CHECK_EQ(g.ext_w, 736); CHECK_EQ(g.ext_h, 552);
    CHECK_EQ(g.out_w, 640);
}
static void test_x2(void) {
    HiresGeom g; hires_geom(HIRES_X2, &g);
    CHECK_EQ(g.scale, 2); CHECK_EQ(g.anchor, 72u * 1472 + 96);
    CHECK_EQ(g.win_x, 432); CHECK_EQ(g.win_y, 88); CHECK_EQ(g.win_w, 928);
    CHECK_EQ(g.ext_w, 1472); CHECK_EQ(g.ext_h, 1104);
    CHECK_EQ(g.out_w, 640);
}
static void test_set_and_parse(void) {
    hires_set_mode(HIRES_OFF);
    CHECK_EQ(g_hires.buf_w, 736); CHECK_EQ(g_hires.anchor, 0x67b0u);
    CHECK_EQ(hires_parse_arg("--hires-bigbuf"), 1); CHECK_EQ(g_hires.buf_w, 1472);
    CHECK_EQ(hires_parse_arg("--foo"), 0);
}
static void test_wide_clamp(void) {
    CHECK_EQ(hires_wide_clamp(640), 640);
    CHECK_EQ(hires_wide_clamp(600), 640);
    CHECK_EQ(hires_wide_clamp(854), 856);
    CHECK_EQ(hires_wide_clamp(1067), 1072);
    CHECK_EQ(hires_wide_clamp(1120), 1120);
    CHECK_EQ(hires_wide_clamp(1500), 1120);
}
static void test_wide_width(void) {
    CHECK_EQ(hires_wide_width(640, 480), 640);
    CHECK_EQ(hires_wide_width(1920, 1080), 856);   /* 16:9 */
    CHECK_EQ(hires_wide_width(2400, 1080), 1072);  /* 20:9 */
    CHECK_EQ(hires_wide_width(3440, 1440), 1120);  /* 21.5:9 → cap */
    CHECK_EQ(hires_wide_width(1024, 768), 640);    /* 4:3 */
    CHECK_EQ(hires_wide_width(1000, 0), 640);      /* bad window */
}
static void test_wide_geom(void) {
    HiresGeom g; hires_geom_wide(1120, &g);
    CHECK_EQ(g.mode, HIRES_WIDE); CHECK_EQ(g.scale, 1);
    CHECK_EQ(g.buf_w, 1472); CHECK_EQ(g.buf_h, 1104);
    CHECK_EQ(g.buf_bytes, 0x18cc00u); CHECK_EQ(g.anchor, 36u * 1472 + 48);
    CHECK_EQ(g.win_x, 216); CHECK_EQ(g.win_y, 44);
    CHECK_EQ(g.win_w, 944); CHECK_EQ(g.win_h, 464);
    CHECK_EQ(g.ext_w, 1216); CHECK_EQ(g.ext_h, 552);
    CHECK_EQ(g.out_w, 1120);
    hires_geom_wide(640, &g);
    CHECK_EQ(g.win_w, 464); CHECK_EQ(g.ext_w, 736); CHECK_EQ(g.out_w, 640);
    hires_geom_wide(700, &g);                       /* clamps to 704 */
    CHECK_EQ(g.out_w, 704); CHECK_EQ(g.win_w, 528); CHECK_EQ(g.ext_w, 800);
}
static void test_wide_parse(void) {
    hires_set_mode(HIRES_OFF);
    CHECK_EQ(g_hires.out_w, 640);
    CHECK_EQ(hires_parse_arg("--wide=856"), 1);
    CHECK_EQ(g_hires.mode, HIRES_WIDE); CHECK_EQ(g_hires.out_w, 856);
    CHECK_EQ(g_hires.ext_w, 952);
    CHECK_EQ(hires_parse_arg("--wide=abc"), 0);
    CHECK_EQ(hires_parse_arg("--wide="), 0);
    CHECK_EQ(g_hires.out_w, 856);                   /* unchanged by bad args */
    hires_set_mode(HIRES_BIGBUF);
    CHECK_EQ(g_hires.out_w, 640);
}
int main(void) {
    test_off(); test_bigbuf(); test_x2(); test_set_and_parse();
    test_wide_clamp(); test_wide_width(); test_wide_geom(); test_wide_parse();
    TEST_MAIN_END;
}
