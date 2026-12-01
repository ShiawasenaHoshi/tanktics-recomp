#pragma once

typedef struct {
    int active;
    float cx, cy;     /* ring centre, buffer px */
    float px, py;     /* finger, buffer px */
    float accx, accy; /* fractional game-px remainder */
    int ramp;         /* frames of continuous deflection, for the speed ramp */
} Stick;

/* Top speed 11 game px/frame, reached after STICK_RAMP_FRAMES of deflection
   (starts at STICK_RAMP_START percent), so short nudges stay precise. */
enum { STICK_R = 64, STICK_KNOB_R = 28, STICK_VMAX = 11, STICK_RAMP_FRAMES = 30, STICK_RAMP_START = 30 };

void stick_press(Stick *s, float bx, float by);
void stick_move(Stick *s, float bx, float by);
void stick_release(Stick *s);
float stick_mag(const Stick *s);                       /* 0..1 after dead zone and curve */
void stick_knob(const Stick *s, float *kx, float *ky); /* knob centre, clamped to R */
void stick_step(Stick *s, int *dx, int *dy);           /* this frame's crane delta, game px */
