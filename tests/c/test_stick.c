#include <math.h>
#include "stick.h"
#include "test.h"

int main(void) {
    Stick s = {0};
    int dx, dy;
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ(dy, 0);               /* inactive: nothing */

    stick_press(&s, 500, 300);
    stick_move(&s, 505, 300);                         /* 5 px < 0.12*64 = 7.68 */
    CHECK(stick_mag(&s) == 0.f);
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ(dy, 0);

    stick_move(&s, 500 + 64, 300);                    /* full right */
    CHECK(fabsf(stick_mag(&s) - 1.f) < 1e-4f);
    stick_step(&s, &dx, &dy);                         /* ramp: starts slow */
    CHECK(dx > 0 && dx < STICK_VMAX / 2); CHECK_EQ(dy, 0);
    int prev = dx;
    for (int i = 1; i < STICK_RAMP_FRAMES; i++) { stick_step(&s, &dx, &dy); CHECK(dx >= prev - 1); prev = dx; }
    stick_step(&s, &dx, &dy);                         /* ramp done: full speed */
    CHECK_EQ(dx, STICK_VMAX); CHECK_EQ(dy, 0);

    stick_move(&s, 500, 300 - 64);                    /* full up, ramp kept while deflected */
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ((int)dy, -STICK_VMAX);

    float m1, m2;                                     /* monotonic */
    stick_move(&s, 500 + 20, 300); m1 = stick_mag(&s);
    stick_move(&s, 500 + 40, 300); m2 = stick_mag(&s);
    CHECK(m1 > 0.f && m2 > m1 && m2 < 1.f);

    stick_move(&s, 500 + 30, 300);                    /* small speed accumulates */
    CHECK(stick_mag(&s) < 0.3f);                      /* half deflection is gentle */
    int sum = 0;
    for (int i = 0; i < 100; i++) { stick_step(&s, &dx, &dy); sum += dx; }
    float m = stick_mag(&s);
    CHECK(abs(sum - (int)(100.f * m * STICK_VMAX)) <= 1);

    stick_move(&s, 500 + 200, 300);                   /* beyond 1.5R: centre follows */
    CHECK(s.cx > 500.f);
    CHECK(fabsf((s.px - s.cx) - 1.5f * STICK_R) < 1e-3f);
    float kx, ky; stick_knob(&s, &kx, &ky);
    CHECK(fabsf((kx - s.cx) - STICK_R) < 1e-3f);      /* knob clamped to R */

    stick_move(&s, s.cx + 2, s.cy);                   /* back to dead zone resets the ramp */
    stick_step(&s, &dx, &dy);
    CHECK_EQ(s.ramp, 0);

    stick_release(&s);
    stick_step(&s, &dx, &dy);
    CHECK_EQ(dx, 0); CHECK_EQ(dy, 0);
    CHECK(s.accx == 0.f && s.accy == 0.f);
    TEST_MAIN_END;
}
