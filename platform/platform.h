#pragma once
#include <stdint.h>

enum { PLAT_INP_MOUSE = 0, PLAT_INP_KEYBOARD = 1 };

typedef struct {
    uint32_t ofs;
    uint32_t data;
    uint32_t time;
    uint32_t seq;
} PlatInputEvent;

void plat_input_push(int device, uint32_t ofs, uint32_t data);
int  plat_input_pop(int device, PlatInputEvent *out);
int  plat_input_peek(int device, int index, PlatInputEvent *out);
unsigned plat_input_count(int device);
void plat_input_set_capacity(int device, unsigned cap);
int  plat_input_overflow(int device);
void plat_input_clear_overflow(int device);
void plat_input_reset(int device);
typedef void (*PlatAudioFill)(int16_t *stereo, int frames, void *ud);
int  plat_audio_open(int rate, PlatAudioFill fill, void *ud);
void plat_audio_close(void);
int  plat_init(int headless);
void plat_pump(void);
void plat_wait(uint32_t timeout_ms);
uint32_t plat_ticks(void);
void plat_mouse(int32_t *x, int32_t *y, uint32_t *buttons);
void plat_warp_mouse(int32_t x, int32_t y);
/* Pointer range: x in 0..w-1 (default 640; the wide battle frame sets up to 1120), y in 0..479. */
void plat_set_screen_w(int w);
int plat_screen_w(void);
int32_t plat_clamp_mouse_x(int32_t x);
int32_t plat_clamp_mouse_y(int32_t y);
/* Where the game picture starts in the output frame (menus are centred in a wide frame).
   plat_frame_to_game_x maps a pointer x in output-frame pixels to the game's x. */
void plat_set_pointer_origin_x(int ox);
int32_t plat_frame_to_game_x(int32_t frame_x);
const uint8_t *plat_keys(void);
void plat_present8(const uint8_t *pix, int pitch, int w, int h, const uint8_t *pal_rgbx);
/* ddraw hook: возвращает 1, если сам показал кадр (plat_present8 не вызывается). */
typedef int (*Present8Hook)(const uint8_t *pix, int pitch, int w, int h, const uint8_t *pal);
void ddraw_set_present8_hook(Present8Hook hook);
void plat_present16(const uint16_t *pix, int pitch, int w, int h);
void plat_frame_done(void);
uint32_t plat_frame(void);
void plat_test_set_mouse(uint32_t buttons);
void plat_test_set_vk(uint32_t vk, int down);
void plat_test_advance_frame(void);
void plat_set_mouse_gain(float gain);
void plat_set_mouse_gain_xy(float gain_x, float gain_y);
float plat_mouse_gain(void);
float plat_mouse_gain_x(void);
float plat_mouse_gain_y(void);
int plat_parse_mouse_gain(const char *s, float *gx, float *gy);
int plat_parse_mouse_gain_argv(const char *s);
void plat_mouse_note_relative(int32_t dx, int32_t dy);
int32_t plat_mouse_take_axis(int axis);
void plat_mouse_feed_relative(int32_t dx, int32_t dy);
int32_t plat_scale_mouse_delta(int32_t delta);
int32_t plat_scale_mouse_delta_axis(int axis, int32_t delta);
int plat_mouse_spread_steps(int axis, int32_t raw, int32_t *out, int cap);