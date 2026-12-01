#include "android_fb.h"
#include "test.h"

int main(void) {
    uint8_t px[4];
    android_fb_pack_rgbx(0xaa, 0xbb, 0xcc, px);
    CHECK_EQ(px[0], 0xaa);
    CHECK_EQ(px[1], 0xbb);
    CHECK_EQ(px[2], 0xcc);
    CHECK_EQ(px[3], 0xff);

    android_fb_geom g;
    android_fb_geometry(2992, 1344, 640, &g);
    CHECK_EQ(g.pillarbox, 0);
    CHECK_EQ(g.buf_h, 480);
    CHECK_EQ(g.buf_w, 1069);
    CHECK_EQ(g.x_off, 214);
    CHECK_EQ(g.y_off, 0);

    int32_t gx, gy, wx, wy;
    android_fb_game_to_window(&g, 320, 240, &wx, &wy);
    android_fb_touch_to_game(&g, (float)wx, (float)wy, &gx, &gy);
    CHECK_EQ(gx, 320);
    CHECK_EQ(gy, 240);

    android_fb_game_to_window(&g, 150, 180, &wx, &wy);
    android_fb_touch_to_game(&g, (float)wx, (float)wy, &gx, &gy);
    CHECK_EQ(gx, 150);
    CHECK_EQ(gy, 180);

    android_fb_touch_to_game(&g, 20.f, 672.f, &gx, &gy);
    CHECK_EQ(gx, 0);

    android_fb_geometry(1344, 2992, 640, &g);
    CHECK_EQ(g.pillarbox, 1);
    CHECK_EQ(g.buf_w, 640);
    CHECK_EQ(g.buf_h, 1425);
    CHECK_EQ(g.y_off, 472);
    CHECK_EQ(g.x_off, 0);

    android_fb_geometry(2400, 1080, 1072, &g);
    CHECK_EQ(g.x_off, 0);          /* no side bars: the frame fills the width */
    CHECK_EQ(g.buf_w, 1072);
    CHECK_EQ(g.game_w, 1072);
    android_fb_touch_to_game(&g, 2399.f, 540.f, &gx, &gy);
    CHECK_EQ(gx, 1071);
    android_fb_touch_to_game(&g, 0.f, 0.f, &gx, &gy);
    CHECK_EQ(gx, 0);

    TEST_MAIN_END;
}