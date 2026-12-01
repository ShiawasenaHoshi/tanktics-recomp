#include <math.h>
#include <string.h>
#include <stdlib.h>
#include "platform.h"

static float g_gain_x = 3.3f;
static float g_gain_y = 7.0f;
static double g_rem_x, g_rem_y;
static int g_screen_w = 640;
static int g_origin_x;

void plat_set_screen_w(int w) { g_screen_w = w < 640 ? 640 : w > 1120 ? 1120 : w; }
int plat_screen_w(void) { return g_screen_w; }
int32_t plat_clamp_mouse_x(int32_t x) { return x < 0 ? 0 : x > g_screen_w - 1 ? g_screen_w - 1 : x; }
void plat_set_pointer_origin_x(int ox) { g_origin_x = ox; }
int32_t plat_frame_to_game_x(int32_t frame_x) { return plat_clamp_mouse_x(frame_x - g_origin_x); }
int32_t plat_clamp_mouse_y(int32_t y) { return y < 0 ? 0 : y > 479 ? 479 : y; }

void plat_set_mouse_gain(float gain) {
    if (gain > 0.f) {
        g_gain_x = gain;
        g_gain_y = gain;
    }
}

void plat_set_mouse_gain_xy(float gx, float gy) {
    if (gx > 0.f) g_gain_x = gx;
    if (gy > 0.f) g_gain_y = gy;
}

float plat_mouse_gain_x(void) { return g_gain_x; }
float plat_mouse_gain_y(void) { return g_gain_y; }

float plat_mouse_gain(void) { return g_gain_x; }

int plat_parse_mouse_gain(const char *s, float *gx, float *gy) {
    if (!s || !*s) return -1;
    char *end;
    float x = (float)strtod(s, &end);
    if (end == s || x <= 0.f) return -1;
    if (*end == ',') {
        float y = (float)strtod(end + 1, &end);
        if (y <= 0.f) return -1;
        *gx = x;
        *gy = y;
        return 0;
    }
    *gx = *gy = x;
    return 0;
}

int plat_parse_mouse_gain_argv(const char *s) {
    float gx, gy;
    if (plat_parse_mouse_gain(s, &gx, &gy) != 0) return -1;
    plat_set_mouse_gain_xy(gx, gy);
    return 0;
}

void plat_mouse_note_relative(int32_t dx, int32_t dy) {
    if (dx) g_rem_x += (double)dx * (double)g_gain_x;
    if (dy) g_rem_y += (double)dy * (double)g_gain_y;
}

int32_t plat_mouse_take_axis(int axis) {
    double *r = axis ? &g_rem_y : &g_rem_x;
    if (*r > -0.5 && *r < 0.5) return 0;
    int32_t step;
    if (*r > 127.0) step = 127;
    else if (*r < -127.0) step = -127;
    else step = (int32_t)(*r >= 0 ? floor(*r + 0.5) : ceil(*r - 0.5));
    *r -= (double)step;
    return step;
}

void plat_mouse_feed_relative(int32_t dx, int32_t dy) {
    plat_mouse_note_relative(dx, dy);
    int32_t sx = plat_mouse_take_axis(0);
    int32_t sy = plat_mouse_take_axis(1);
    if (sx) plat_input_push(PLAT_INP_MOUSE, 0, (uint32_t)sx);
    if (sy) plat_input_push(PLAT_INP_MOUSE, 4, (uint32_t)sy);
}

int32_t plat_scale_mouse_delta(int32_t delta) {
    return plat_scale_mouse_delta_axis(0, delta);
}

int32_t plat_scale_mouse_delta_axis(int axis, int32_t delta) {
    if (delta == 0) return 0;
    float g = axis ? g_gain_y : g_gain_x;
    double s = (double)delta * (double)g;
    if (s > 2147483647.0) return 2147483647;
    if (s < -2147483648.0) return -2147483648;
    return (int32_t)(s >= 0 ? floor(s + 0.5) : ceil(s - 0.5));
}

int plat_mouse_spread_steps(int axis, int32_t raw, int32_t *out, int cap) {
    if (cap <= 0 || raw == 0) return 0;
    float g = axis ? g_gain_y : g_gain_x;
    double acc = (double)raw * (double)g;
    int n = 0;
    while (n < cap && (acc > 0.5 || acc < -0.5)) {
        int32_t step;
        if (acc > 127.0) step = 127;
        else if (acc < -127.0) step = -127;
        else step = (int32_t)(acc >= 0 ? floor(acc + 0.5) : ceil(acc - 0.5));
        out[n++] = step;
        acc -= (double)step;
    }
    return n;
}

enum { RING_CAP = 256 };

typedef struct {
    PlatInputEvent buf[RING_CAP];
    unsigned head, tail, count;
    unsigned capacity;
    unsigned dropped;
    uint32_t seq;
} Ring;

static Ring mouse_ring, key_ring;

static Ring *ring_for(int device) {
    return device == PLAT_INP_KEYBOARD ? &key_ring : &mouse_ring;
}

void plat_input_set_capacity(int device, unsigned cap) {
    Ring *r = ring_for(device);
    if (cap < 16) cap = 16;
    if (cap > RING_CAP) cap = RING_CAP;
    r->capacity = cap;
    while (r->count > r->capacity) {
        r->head = (r->head + 1) % RING_CAP;
        r->count--;
        r->dropped++;
    }
}

void plat_input_push(int device, uint32_t ofs, uint32_t data) {
    Ring *r = ring_for(device);
    if (!r->capacity) r->capacity = 16;
    PlatInputEvent e = { ofs, data, plat_ticks(), ++r->seq };
    if (r->count >= RING_CAP) {
        r->head = (r->head + 1) % RING_CAP;
        r->count--;
        r->dropped++;
    }
    r->buf[r->tail] = e;
    r->tail = (r->tail + 1) % RING_CAP;
    r->count++;
    if (r->count > r->capacity) {
        r->head = (r->head + 1) % RING_CAP;
        r->count--;
        r->dropped++;
    }
}

int plat_input_pop(int device, PlatInputEvent *out) {
    Ring *r = ring_for(device);
    if (!r->count) return 0;
    *out = r->buf[r->head];
    r->head = (r->head + 1) % RING_CAP;
    r->count--;
    return 1;
}

int plat_input_peek(int device, int index, PlatInputEvent *out) {
    Ring *r = ring_for(device);
    if (index < 0 || (unsigned)index >= r->count) return 0;
    unsigned i = (r->head + (unsigned)index) % RING_CAP;
    *out = r->buf[i];
    return 1;
}

unsigned plat_input_count(int device) {
    return ring_for(device)->count;
}

int plat_input_overflow(int device) {
    return ring_for(device)->dropped != 0;
}

void plat_input_clear_overflow(int device) {
    ring_for(device)->dropped = 0;
}

void plat_input_reset(int device) {
    Ring *r = ring_for(device);
    memset(r, 0, sizeof *r);
    r->capacity = 16;
    if (device == PLAT_INP_MOUSE) {
        g_rem_x = g_rem_y = 0;
    }
}