#include <math.h>
#include <string.h>
#include "stick.h"

#define DEAD (0.12f * STICK_R)
#define FOLLOW (1.5f * STICK_R)

void stick_press(Stick *s, float bx, float by) {
    memset(s, 0, sizeof *s);
    s->active = 1;
    s->cx = s->px = bx;
    s->cy = s->py = by;
}

void stick_move(Stick *s, float bx, float by) {
    if (!s->active) return;
    s->px = bx; s->py = by;
    float dx = bx - s->cx, dy = by - s->cy, d = sqrtf(dx * dx + dy * dy);
    if (d > FOLLOW) {
        float k = (d - FOLLOW) / d;
        s->cx += dx * k; s->cy += dy * k;
    }
}

void stick_release(Stick *s) { memset(s, 0, sizeof *s); }

float stick_mag(const Stick *s) {
    if (!s->active) return 0.f;
    float dx = s->px - s->cx, dy = s->py - s->cy, d = sqrtf(dx * dx + dy * dy);
    if (d <= DEAD) return 0.f;
    float m = (d - DEAD) / (STICK_R - DEAD);
    if (m > 1.f) m = 1.f;
    return powf(m, 2.0f);
}

void stick_knob(const Stick *s, float *kx, float *ky) {
    float dx = s->px - s->cx, dy = s->py - s->cy, d = sqrtf(dx * dx + dy * dy);
    if (d > STICK_R) { dx *= STICK_R / d; dy *= STICK_R / d; }
    *kx = s->cx + dx; *ky = s->cy + dy;
}

void stick_step(Stick *s, int *dx, int *dy) {
    *dx = *dy = 0;
    float m = stick_mag(s);
    if (m <= 0.f) { s->accx = s->accy = 0.f; s->ramp = 0; return; }
    if (s->ramp < STICK_RAMP_FRAMES) s->ramp++;
    float k = (STICK_RAMP_START + (100 - STICK_RAMP_START) * (float)s->ramp / STICK_RAMP_FRAMES) / 100.f;
    float ux = s->px - s->cx, uy = s->py - s->cy, d = sqrtf(ux * ux + uy * uy);
    s->accx += ux / d * m * k * STICK_VMAX;
    s->accy += uy / d * m * k * STICK_VMAX;
    *dx = (int)s->accx; *dy = (int)s->accy;   /* truncates toward zero */
    s->accx -= (float)*dx; s->accy -= (float)*dy;
}
