#include "android_fb.h"
#include <stdint.h>
#include <string.h>

static int iround_div(int a, int b) {
    if (b <= 0) return a;
    return (a + b / 2) / b;
}

void android_fb_geometry(int win_w, int win_h, int game_w, android_fb_geom *g) {
    if (game_w < 640) game_w = 640;
    g->game_w = game_w;
    g->win_w = win_w;
    g->win_h = win_h;
    g->x_off = 0;
    g->y_off = 0;
    if (win_w <= 0 || win_h <= 0) {
        g->buf_w = game_w;
        g->buf_h = 480;
        g->pillarbox = 0;
        return;
    }
    if (win_w * 480 < win_h * game_w) {
        g->pillarbox = 1;
        g->buf_w = game_w;
        g->buf_h = iround_div(game_w * win_h, win_w);
        if (g->buf_h < 480) g->buf_h = 480;
        g->y_off = (g->buf_h - 480) / 2;
    } else {
        g->pillarbox = 0;
        g->buf_h = 480;
        g->buf_w = iround_div(480 * win_w, win_h);
        if (g->buf_w < game_w) g->buf_w = game_w;
        g->x_off = (g->buf_w - game_w) / 2;
    }
}

void android_fb_pack_rgbx(uint8_t r, uint8_t g, uint8_t b, uint8_t out[4]) {
    out[0] = r;
    out[1] = g;
    out[2] = b;
    out[3] = 0xff;
}

static int clamp_i(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

void android_fb_window_to_buffer(const android_fb_geom *g, float win_x, float win_y,
                                 int *bx, int *by) {
    *bx = iround_div((int)(win_x * (float)g->buf_w), g->win_w);
    *by = iround_div((int)(win_y * (float)g->buf_h), g->win_h);
}

void android_fb_touch_to_game(const android_fb_geom *g, float touch_x, float touch_y,
                              int32_t *gx, int32_t *gy) {
    if (g->pillarbox) {
        int bx = iround_div((int)(touch_x * (float)g->buf_w), g->win_w);
        int by = iround_div((int)(touch_y * (float)g->buf_h), g->win_h);
        *gx = clamp_i(bx, 0, g->game_w - 1);
        *gy = clamp_i(by - g->y_off, 0, 479);
    } else {
        int bx = iround_div((int)(touch_x * (float)g->buf_w), g->win_w);
        int by = iround_div((int)(touch_y * (float)g->buf_h), g->win_h);
        *gx = clamp_i(bx - g->x_off, 0, g->game_w - 1);
        *gy = clamp_i(by, 0, 479);
    }
}

void android_fb_game_to_window(const android_fb_geom *g, int32_t gx, int32_t gy,
                               int32_t *wx, int32_t *wy) {
    if (g->pillarbox) {
        *wx = iround_div(gx * g->win_w, g->buf_w);
        *wy = iround_div((gy + g->y_off) * g->win_h, g->buf_h);
    } else {
        *wx = iround_div((gx + g->x_off) * g->win_w, g->buf_w);
        *wy = iround_div(gy * g->win_h, g->buf_h);
    }
}

void android_fb_present_rgbx(uint8_t *dst_bits, int dst_stride_px, const android_fb_geom *g,
                             const uint8_t *src_rgbx) {
    int w = g->buf_w;
    int h = g->buf_h;
    for (int y = 0; y < h; y++) {
        uint8_t *row = dst_bits + y * dst_stride_px * 4;
        for (int x = 0; x < w; x++) {
            uint8_t *px = row + x * 4;
            px[0] = px[1] = px[2] = 0;
            px[3] = 0xff;
        }
    }
    for (int y = 0; y < 480; y++) {
        uint8_t *row = dst_bits + (y + g->y_off) * dst_stride_px * 4;
        const uint8_t *src = src_rgbx + y * g->game_w * 4;
        memcpy(row + g->x_off * 4, src, (size_t)g->game_w * 4);
    }
}