#include "platform.h"
#include "test.h"

int main(void) {
    {
        float gx, gy;
        CHECK(plat_parse_mouse_gain("4", &gx, &gy) == 0);
        CHECK_EQ((int)(gx * 10), 40);
        CHECK_EQ((int)(gy * 10), 40);
        CHECK(plat_parse_mouse_gain("3.3,7", &gx, &gy) == 0);
        CHECK_EQ((int)(gx * 10), 33);
        CHECK_EQ((int)(gy * 10), 70);
    }
    plat_set_mouse_gain_xy(4.f, 2.f);
    CHECK_EQ(plat_scale_mouse_delta_axis(0, 10), 40);
    CHECK_EQ(plat_scale_mouse_delta_axis(1, 10), 20);
    CHECK_EQ(plat_scale_mouse_delta_axis(0, 0), 0);
    plat_set_mouse_gain_xy(3.f, 3.f);
    {
        int32_t steps[16];
        int n = plat_mouse_spread_steps(0, 200, steps, 16);
        CHECK(n >= 5);
        int sum = 0;
        for (int i = 0; i < n; i++) {
            CHECK(steps[i] <= 127 && steps[i] >= -127);
            sum += steps[i];
        }
        CHECK_EQ(sum, 600);
    }
    plat_input_reset(PLAT_INP_MOUSE);
    plat_set_mouse_gain_xy(10.f, 10.f);
    plat_mouse_note_relative(50, 0);
    CHECK_EQ(plat_mouse_take_axis(0), 127);
    CHECK_EQ(plat_mouse_take_axis(0), 127);
    CHECK_EQ(plat_mouse_take_axis(0), 127);
    CHECK(plat_mouse_take_axis(0) <= 127);
    CHECK_EQ(plat_clamp_mouse_x(5000), 639);
    CHECK_EQ(plat_clamp_mouse_x(-5), 0);
    plat_set_screen_w(1120);
    CHECK_EQ(plat_clamp_mouse_x(1000), 1000);
    CHECK_EQ(plat_clamp_mouse_x(5000), 1119);
    CHECK_EQ(plat_clamp_mouse_y(900), 479);
    plat_set_screen_w(640);
    CHECK_EQ(plat_clamp_mouse_x(700), 639);
    /* menu centred in a 1120 frame: frame x 240 is game x 0 */
    plat_set_pointer_origin_x(240);
    CHECK_EQ(plat_frame_to_game_x(240), 0);
    CHECK_EQ(plat_frame_to_game_x(560), 320);
    CHECK_EQ(plat_frame_to_game_x(100), 0);
    CHECK_EQ(plat_frame_to_game_x(1000), 639);
    plat_set_pointer_origin_x(0);
    CHECK_EQ(plat_frame_to_game_x(560), 560);
    TEST_MAIN_END;
}