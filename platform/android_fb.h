#ifndef ANDROID_FB_H
#define ANDROID_FB_H

#include <stdint.h>

typedef struct {
    int game_w;
    int win_w;
    int win_h;
    int buf_w;
    int buf_h;
    int x_off;
    int y_off;
    int pillarbox;
} android_fb_geom;

void android_fb_geometry(int win_w, int win_h, int game_w, android_fb_geom *g);
void android_fb_pack_rgbx(uint8_t r, uint8_t g, uint8_t b, uint8_t out[4]);
void android_fb_touch_to_game(const android_fb_geom *g, float touch_x, float touch_y,
                              int32_t *gx, int32_t *gy);
void android_fb_window_to_buffer(const android_fb_geom *g, float win_x, float win_y,
                                 int *bx, int *by);
void android_fb_game_to_window(const android_fb_geom *g, int32_t gx, int32_t gy,
                               int32_t *wx, int32_t *wy);
void android_fb_present_rgbx(uint8_t *dst_bits, int dst_stride_px, const android_fb_geom *g,
                             const uint8_t *src_rgbx);

#endif