#pragma once
#include <stdint.h>
#include "android_fb.h"
#include "stick.h"

enum {
    TOUCH_HELD_RADIUS_PX = 12,
    TOUCH_HELD_MS = 350,
    TOUCH_TAP_MAX_MS = 250,
    TOUCH_TAP_RELEASE_FRAMES = 3,
    TOUCH_UI_BAR_NARROW_PX = 60, /* buffer px; narrower bars → overlay on game edges */
    TOUCH_UI_BTN_MAX_H = 70,
    TOUCH_UI_BTN_MAX_W = 180,
    TOUCH_UI_BTN_MARGIN = 8,
    TOUCH_UI_BTN_GAP = 12,
    TOUCH_UI_FONT_SCALE = 3,
};

typedef enum {
    TOUCH_UI_MAGNET = 0,
    TOUCH_UI_ATTACK,
    TOUCH_UI_C,
    TOUCH_UI_V,
    TOUCH_UI_TAB,
    TOUCH_UI_MENU,
    TOUCH_UI_SELECT,
    TOUCH_UI_YES,
    TOUCH_UI_NO,
    TOUCH_UI_COUNT
} TouchUiId;

typedef struct {
    int win_w;
    int win_h;
    android_fb_geom geom;
} TouchView;

typedef struct {
    int bx, by, bw, bh; /* buffer coordinates */
    int side;           /* -1 left, 1 right */
    int overlay;
} TouchBtnLayout;

typedef struct TouchState TouchState;

struct TouchState {
    int32_t cx, cy;
    int active;
    int32_t down_gx, down_gy;
    uint32_t down_ms;
    int held;
    int left_down;
    int tap_release_left;
    int tap_release_right;
    uint32_t tap_release_frame;
    uint32_t tap_release_right_frame;
    int ui_active;
    TouchUiId ui_id;
    unsigned ui_pressed;
    int ptr0_id;
    int ptr1_tap_pending;
    uint32_t ptr1_down_ms;
    float ptr1_down_x, ptr1_down_y;
};

typedef struct {
    int cursor_warp;
    int warp_gx, warp_gy;
    int rel_dx, rel_dy;
    int left_down, left_up;
    int right_down, right_up;
    uint32_t vk_down, vk_up;
    int dik_down, dik_up;
    int stick_dx, stick_dy; /* joystick crane delta; never moves the cursor */
} TouchOut;

void touch_state_init(TouchState *s);

int touch_side_bar_buf_px(const TouchView *v);

void touch_layout_buttons(const TouchView *v, TouchBtnLayout out[TOUCH_UI_COUNT]);

void touch_layout_battle(const TouchView *v, int confirm, TouchBtnLayout out[TOUCH_UI_COUNT]);

int touch_hit_battle(const TouchView *v, int confirm, float win_x, float win_y, TouchUiId *id);

int touch_in_stick_zone(const TouchView *v, int confirm, float win_x, float win_y);

int touch_label_scale(const char *label, int btn_w, int btn_h); /* 1..TOUCH_UI_FONT_SCALE */

void touch_game_buf_rect(const TouchView *v, int *x0, int *y0, int *x1, int *y1);

int touch_btn_intersects_game(const TouchView *v, const TouchBtnLayout *b);

int touch_hit_button(const TouchView *v, float win_x, float win_y, TouchUiId *id);

void touch_draw_ui_buffer(uint8_t *rgbx_bits, int stride_px, const TouchView *v, unsigned pressed_mask);

void touch_on_frame(TouchState *s, uint32_t frame, uint32_t now_ms, TouchOut *o);

int touch_motion(TouchState *s, const TouchView *v, int action, int ptr_id,
                 float win_x, float win_y, int32_t gx, int32_t gy, uint32_t now_ms,
                 uint32_t frame, TouchOut *o);

int touch_ui_pointer(TouchState *s, const TouchView *v, int action,
                     float win_x, float win_y, TouchOut *o);

void touch_second_finger_tap(TouchState *s, int action, float win_x, float win_y,
                             uint32_t now_ms, uint32_t frame, TouchOut *o);

enum { TOUCH_MAX_PTR = 4 };
typedef enum { ROLE_NONE = 0, ROLE_STICK, ROLE_BUTTON, ROLE_MENU_PTR, ROLE_MENU_SECOND, ROLE_IGNORED } TouchRole;

typedef struct {
    int battle;  /* current mode, set each frame */
    int confirm; /* quit prompt pending */
    struct { int id; TouchRole role; TouchUiId btn; } ptr[TOUCH_MAX_PTR]; /* id -1 = free */
    unsigned pressed;     /* bit per TouchUiId held */
    unsigned pending_rel; /* buttons whose release is still to be emitted by touch_ctl_frame */
    Stick stick;
    TouchState legacy;    /* menu-mode behaviour */
} TouchCtl;

void touch_ctl_init(TouchCtl *t);
void touch_ctl_set_battle(TouchCtl *t, int battle);
void touch_ctl_escape(TouchCtl *t);
/* action: 0 down, 1 up, 2 cancel, 3 move; one pointer per call */
void touch_ctl_pointer(TouchCtl *t, const TouchView *v, int action, int ptr_id,
                       float win_x, float win_y, int32_t gx, int32_t gy,
                       uint32_t now_ms, uint32_t frame, TouchOut *o);
void touch_ctl_frame(TouchCtl *t, uint32_t frame, uint32_t now_ms, TouchOut *o);
void touch_draw_ctl(uint8_t *rgbx_bits, int stride_px, const TouchView *v, const TouchCtl *t);
