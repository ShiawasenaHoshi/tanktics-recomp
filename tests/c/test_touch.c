#include "touch.h"
#include "android_fb.h"
#include "test.h"

static TouchView view_dims(int ww, int wh) {
    TouchView v;
    v.win_w = ww;
    v.win_h = wh;
    android_fb_geometry(v.win_w, v.win_h, 640, &v.geom);
    return v;
}

static TouchView view_dims_w(int ww, int wh, int game_w) {
    TouchView v;
    v.win_w = ww;
    v.win_h = wh;
    android_fb_geometry(v.win_w, v.win_h, game_w, &v.geom);
    return v;
}

static int overlap(const TouchBtnLayout *a, const TouchBtnLayout *b) {
    return a->bx < b->bx + b->bw && b->bx < a->bx + a->bw && a->by < b->by + b->bh && b->by < a->by + a->bh;
}

static void btn_center_win(const TouchView *v, int confirm, TouchUiId id, float *wx, float *wy) {
    TouchBtnLayout b[TOUCH_UI_COUNT];
    touch_layout_battle(v, confirm, b);
    int bx = b[id].bx + b[id].bw / 2, by = b[id].by + b[id].bh / 2;
    *wx = (float)((bx * v->win_w + v->geom.buf_w / 2) / v->geom.buf_w);
    *wy = (float)((by * v->win_h + v->geom.buf_h / 2) / v->geom.buf_h);
}

static void check_bars_clear_of_game(const TouchView *v) {
    TouchBtnLayout rects[TOUCH_UI_COUNT];
    touch_layout_buttons(v, rects);
    for (int i = 0; i < TOUCH_UI_COUNT; i++) {
        if (rects[i].overlay) continue;
        CHECK(!touch_btn_intersects_game(v, &rects[i]));
    }
}

static void check_game_touch_not_button(const TouchView *v, int32_t gx, int32_t gy) {
    int wx, wy;
    android_fb_game_to_window(&v->geom, gx, gy, &wx, &wy);
    TouchUiId id;
    float fx = (float)wx + 0.5f;
    float fy = (float)wy + 0.5f;
    CHECK(!touch_hit_button(v, fx, fy, &id));
}

int main(void) {
    TouchView wide = view_dims(2992, 1344);
    TouchView mid = view_dims(2400, 1080);
    TouchView tall = view_dims(1344, 2992);

    CHECK(touch_side_bar_buf_px(&wide) >= TOUCH_UI_BAR_NARROW_PX);
    CHECK(touch_side_bar_buf_px(&mid) >= TOUCH_UI_BAR_NARROW_PX);
    CHECK(touch_side_bar_buf_px(&tall) == 0);

    check_bars_clear_of_game(&wide);
    check_bars_clear_of_game(&mid);
    check_game_touch_not_button(&wide, 320, 240);
    check_game_touch_not_button(&mid, 320, 240);

    TouchBtnLayout lr[TOUCH_UI_COUNT];
    touch_layout_buttons(&wide, lr);
    CHECK(lr[TOUCH_UI_MAGNET].bw > 0);
    CHECK(lr[TOUCH_UI_MAGNET].bx + lr[TOUCH_UI_MAGNET].bw <= wide.geom.x_off);
    CHECK(lr[TOUCH_UI_C].bx >= wide.geom.x_off + 640);
    CHECK(lr[TOUCH_UI_MAGNET].bh <= TOUCH_UI_BTN_MAX_H);

    TouchBtnLayout tr[TOUCH_UI_COUNT];
    touch_layout_buttons(&tall, tr);
    CHECK(tr[TOUCH_UI_MAGNET].overlay != 0);

    /* wide frame that exactly fills a 2:1 window: no side bars, buttons go over the map */
    TouchView exact;
    exact.win_w = 2016;
    exact.win_h = 864;
    android_fb_geometry(exact.win_w, exact.win_h, 1120, &exact.geom);
    CHECK_EQ(exact.geom.x_off, 0);
    CHECK_EQ(exact.geom.pillarbox, 0);
    TouchBtnLayout er[TOUCH_UI_COUNT];
    touch_layout_buttons(&exact, er);
    CHECK(er[TOUCH_UI_MAGNET].overlay != 0);
    CHECK(er[TOUCH_UI_C].bx + er[TOUCH_UI_C].bw <= 1120);

    TouchUiId id;
    int bx = lr[TOUCH_UI_C].bx + lr[TOUCH_UI_C].bw / 2;
    int by = lr[TOUCH_UI_C].by + lr[TOUCH_UI_C].bh / 2;
    int wx = (bx * wide.win_w + wide.geom.buf_w / 2) / wide.geom.buf_w;
    int wy = (by * wide.win_h + wide.geom.buf_h / 2) / wide.geom.buf_h;
    CHECK(touch_hit_button(&wide, (float)wx, (float)wy, &id));
    CHECK_EQ(id, TOUCH_UI_C);

    TouchState st;
    touch_state_init(&st);
    TouchOut o;
    touch_motion(&st, &wide, 0, 0, 100.f, 100.f, 200, 150, 1000, 1, &o);
    CHECK(o.cursor_warp);
    CHECK_EQ(o.warp_gx, 200);
    CHECK_EQ(o.warp_gy, 150);
    CHECK(!o.left_down);

    touch_motion(&st, &wide, 3, 0, 100.f, 100.f, 210, 160, 1100, 2, &o);
    CHECK_EQ(o.rel_dx, 10);
    CHECK_EQ(o.rel_dy, 10);

    touch_state_init(&st);
    touch_motion(&st, &wide, 0, 0, 50.f, 50.f, 100, 100, 2000, 10, &o);
    touch_motion(&st, &wide, 1, 0, 50.f, 50.f, 100, 100, 2100, 10, &o);
    CHECK(o.left_down);
    CHECK(!o.left_up);
    touch_on_frame(&st, 13, 3000, &o);
    CHECK(o.left_up);

    const int sizes[][3] = {{1600, 1200, 640}, {1920, 1080, 856}, {2400, 1080, 1072}, {2520, 1080, 1120}, {2992, 1344, 640}};
    for (unsigned k = 0; k < sizeof sizes / sizeof sizes[0]; k++) {
        TouchView tv = view_dims_w(sizes[k][0], sizes[k][1], sizes[k][2]);
        for (int confirm = 0; confirm < 2; confirm++) {
            TouchBtnLayout b[TOUCH_UI_COUNT];
            touch_layout_battle(&tv, confirm, b);
            int n = 0;
            for (int i = 0; i < TOUCH_UI_COUNT; i++) {
                if (b[i].bw <= 0) continue;
                n++;
                CHECK(b[i].bx >= tv.geom.x_off && b[i].bx + b[i].bw <= tv.geom.x_off + tv.geom.game_w);
                CHECK(b[i].by >= tv.geom.y_off && b[i].by + b[i].bh <= tv.geom.y_off + 480);
                if (i != TOUCH_UI_MENU && i != TOUCH_UI_YES && i != TOUCH_UI_NO) {
                    CHECK(b[i].by >= tv.geom.y_off + 206);
                    CHECK(b[i].bx + b[i].bw <= tv.geom.x_off + 168);
                }
                for (int j = 0; j < i; j++) if (b[j].bw > 0) CHECK(!overlap(&b[i], &b[j]));
            }
            CHECK_EQ(n, confirm ? 3 : 7);
        }
    }
    CHECK_EQ(touch_label_scale("C", 56, 56), TOUCH_UI_FONT_SCALE);
    CHECK(touch_label_scale("MAGNET", 72, 72) * 6 * 6 <= 72 - 4);
    CHECK(touch_label_scale("SELECT", 72, 72) >= 1);
    TouchView z = view_dims_w(2400, 1080, 1072);
    CHECK(touch_in_stick_zone(&z, 0, 2000.f, 800.f));
    CHECK(!touch_in_stick_zone(&z, 0, 300.f, 800.f));
    CHECK(!touch_in_stick_zone(&z, 0, 2000.f, 50.f));
    TouchUiId bid; float mx, my;
    btn_center_win(&z, 0, TOUCH_UI_MENU, &mx, &my);
    CHECK(touch_hit_battle(&z, 0, mx, my, &bid) && bid == TOUCH_UI_MENU);
    CHECK(!touch_in_stick_zone(&z, 0, mx, my));
    CHECK(!touch_in_stick_zone(&z, 1, 2000.f, 800.f));

    /* ---- pointer router ---- */
    {
    TouchCtl t; TouchOut o; float wx, wy;
    touch_ctl_init(&t);
    touch_ctl_set_battle(&t, 1);
    touch_ctl_pointer(&t, &z, 0, 7, 2000.f, 800.f, 0, 0, 0, 0, &o);
    btn_center_win(&z, 0, TOUCH_UI_MAGNET, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 8, wx, wy, 0, 0, 0, 0, &o);
    CHECK(o.right_down);
    touch_ctl_pointer(&t, &z, 3, 7, 2000.f + 64.f * z.win_w / z.geom.buf_w, 800.f, 0, 0, 0, 0, &o);
    CHECK(!o.right_down);
    touch_ctl_frame(&t, 1, 16, &o);
    CHECK(o.stick_dx > 0); CHECK_EQ(o.stick_dy, 0);                    /* speed ramps up from here */
    CHECK(o.rel_dx == 0 && !o.cursor_warp);
    touch_ctl_pointer(&t, &z, 1, 8, wx, wy, 0, 0, 0, 0, &o);
    CHECK(o.right_up);
    for (int k = 0; k < STICK_RAMP_FRAMES; k++) touch_ctl_frame(&t, 2 + k, 32, &o);
    CHECK_EQ(o.stick_dx, STICK_VMAX);                                   /* full speed after the ramp */
    touch_ctl_pointer(&t, &z, 2, 7, 0, 0, 0, 0, 0, 0, &o);
    touch_ctl_frame(&t, 3, 48, &o);
    CHECK_EQ(o.stick_dx, 0);
    btn_center_win(&z, 0, TOUCH_UI_ATTACK, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 9, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0x11);
    touch_ctl_pointer(&t, &z, 2, 9, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_up, 0x11);
    for (int k = 20; k < 24; k++) touch_ctl_pointer(&t, &z, 0, k, 300.f, 300.f, 0, 0, 0, 0, &o);
    btn_center_win(&z, 0, TOUCH_UI_C, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 30, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0);
    for (int k = 20; k < 24; k++) touch_ctl_pointer(&t, &z, 1, k, 300.f, 300.f, 0, 0, 0, 0, &o);
    btn_center_win(&z, 0, TOUCH_UI_SELECT, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 1, wx, wy, 0, 0, 0, 0, &o); CHECK(o.left_down);
    touch_ctl_pointer(&t, &z, 1, 1, wx, wy, 0, 0, 0, 0, &o); CHECK(o.left_up);
    touch_ctl_pointer(&t, &z, 0, 2, 300.f, 300.f, 150, 150, 0, 0, &o);
    CHECK(!o.left_down && !o.cursor_warp);
    touch_ctl_pointer(&t, &z, 1, 2, 300.f, 300.f, 150, 150, 0, 0, &o);
    btn_center_win(&z, 0, TOUCH_UI_MENU, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 3, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0x1b);
    touch_ctl_pointer(&t, &z, 1, 3, wx, wy, 0, 0, 0, 0, &o);
    CHECK(t.confirm);
    touch_ctl_pointer(&t, &z, 0, 11, 2000.f, 800.f, 0, 0, 0, 0, &o);
    CHECK(!t.stick.active);
    touch_ctl_pointer(&t, &z, 1, 11, 2000.f, 800.f, 0, 0, 0, 0, &o);
    btn_center_win(&z, 1, TOUCH_UI_NO, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 4, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0x4e); CHECK_EQ(o.dik_down, 0x31);
    CHECK(!t.confirm);
    touch_ctl_pointer(&t, &z, 1, 4, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_up, 0x4e);
    touch_ctl_escape(&t); CHECK(t.confirm);
    touch_ctl_set_battle(&t, 0); CHECK(!t.confirm);
    touch_ctl_pointer(&t, &z, 0, 12, 2000.f, 800.f, 900, 400, 500, 5, &o);
    CHECK(o.cursor_warp && !t.stick.active);
    touch_ctl_pointer(&t, &z, 1, 12, 2000.f, 800.f, 900, 400, 900, 6, &o);
    btn_center_win(&z, 0, TOUCH_UI_SELECT, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 13, wx, wy, 20, 440, 2000, 7, &o);
    CHECK(o.cursor_warp && !o.left_down);
    touch_ctl_pointer(&t, &z, 1, 13, wx, wy, 20, 440, 2400, 8, &o);
    touch_ctl_pointer(&t, &z, 0, 5, 1200.f, 500.f, 320, 240, 1000, 10, &o);
    CHECK(o.cursor_warp);
    touch_ctl_pointer(&t, &z, 1, 5, 1200.f, 500.f, 320, 240, 1100, 11, &o);
    CHECK(o.left_down);
    touch_ctl_set_battle(&t, 1);
    touch_ctl_pointer(&t, &z, 0, 6, 2000.f, 800.f, 0, 0, 0, 0, &o);
    touch_ctl_set_battle(&t, 0);
    touch_ctl_pointer(&t, &z, 3, 6, 2100.f, 800.f, 0, 0, 0, 0, &o);
    CHECK(!o.cursor_warp && o.rel_dx == 0);
    CHECK(t.stick.active);
    touch_ctl_pointer(&t, &z, 1, 6, 2100.f, 800.f, 0, 0, 0, 0, &o);
    CHECK(!t.stick.active);
    /* entering the prompt releases a held action button and the stick */
    touch_ctl_set_battle(&t, 1);
    btn_center_win(&z, 0, TOUCH_UI_ATTACK, &wx, &wy);
    touch_ctl_pointer(&t, &z, 0, 40, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_down, 0x11);
    touch_ctl_pointer(&t, &z, 0, 41, 2000.f, 800.f, 0, 0, 0, 0, &o); CHECK(t.stick.active);
    touch_ctl_escape(&t);
    CHECK(t.confirm && !t.stick.active);
    touch_ctl_frame(&t, 50, 100, &o); CHECK_EQ(o.vk_up, 0x11);
    touch_ctl_frame(&t, 51, 116, &o); CHECK_EQ(o.vk_up, 0);
    touch_ctl_pointer(&t, &z, 1, 40, wx, wy, 0, 0, 0, 0, &o); CHECK_EQ(o.vk_up, 0);
    touch_ctl_pointer(&t, &z, 1, 41, 2000.f, 800.f, 0, 0, 0, 0, &o);
    }

    TEST_MAIN_END;
}