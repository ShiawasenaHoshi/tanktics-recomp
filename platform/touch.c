#include "touch.h"
#include <math.h>
#include <string.h>

int touch_side_bar_buf_px(const TouchView *v) {
    if (v->geom.pillarbox) return 0;
    return v->geom.x_off;
}

static int use_overlay(const TouchView *v) {
    int bar = touch_side_bar_buf_px(v);
    return v->geom.pillarbox || bar < TOUCH_UI_BAR_NARROW_PX;
}

void touch_game_buf_rect(const TouchView *v, int *x0, int *y0, int *x1, int *y1) {
    *x0 = v->geom.x_off;
    *y0 = v->geom.y_off;
    *x1 = *x0 + v->geom.game_w;
    *y1 = *y0 + 480;
}

static int rects_overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) {
    if (aw <= 0 || ah <= 0 || bw <= 0 || bh <= 0) return 0;
    return ax < bx + bw && ax + aw > bx && ay < by + bh && ay + ah > by;
}

int touch_btn_intersects_game(const TouchView *v, const TouchBtnLayout *b) {
    if (b->overlay || b->bw <= 0 || b->bh <= 0) return 0;
    int gx0, gy0, gx1, gy1;
    touch_game_buf_rect(v, &gx0, &gy0, &gx1, &gy1);
    return rects_overlap(b->bx, b->by, b->bw, b->bh, gx0, gy0, gx1 - gx0, gy1 - gy0);
}

void touch_state_init(TouchState *s) {
    memset(s, 0, sizeof *s);
    s->cx = 320;
    s->cy = 240;
}

static void clear_out(TouchOut *o) {
    memset(o, 0, sizeof *o);
}

static void fill_round_rect(uint8_t *px, int stride, int x, int y, int w, int h, int r,
                            uint8_t r8, uint8_t g8, uint8_t b8, uint8_t a) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            int dx = i < r ? r - i : (i >= w - r ? i - (w - 1 - r) : 0);
            int dy = j < r ? r - j : (j >= h - r ? j - (h - 1 - r) : 0);
            if (dx * dx + dy * dy > r * r) continue;
            uint8_t *p = px + (y + j) * stride + (x + i) * 4;
            uint8_t ia = (uint8_t)(255 - a);
            p[0] = (uint8_t)((p[0] * ia + r8 * a) / 255);
            p[1] = (uint8_t)((p[1] * ia + g8 * a) / 255);
            p[2] = (uint8_t)((p[2] * ia + b8 * a) / 255);
        }
}

/* 5x7 font: each glyph 5 columns, bit0=top row. Covers A–Z, space. */
static const uint8_t font5x7[27][5] = {
    {0x7c, 0x12, 0x11, 0x12, 0x7c}, /* A */
    {0x7f, 0x49, 0x49, 0x49, 0x36}, /* B */
    {0x3e, 0x41, 0x41, 0x41, 0x22}, /* C */
    {0x7f, 0x41, 0x41, 0x41, 0x3e}, /* D */
    {0x7f, 0x49, 0x49, 0x49, 0x41}, /* E */
    {0x7f, 0x09, 0x09, 0x09, 0x01}, /* F */
    {0x3e, 0x41, 0x41, 0x51, 0x72}, /* G */
    {0x7f, 0x08, 0x08, 0x08, 0x7f}, /* H */
    {0x00, 0x41, 0x7f, 0x41, 0x00}, /* I */
    {0x20, 0x40, 0x41, 0x3f, 0x01}, /* J */
    {0x7f, 0x08, 0x14, 0x22, 0x41}, /* K */
    {0x7f, 0x40, 0x40, 0x40, 0x40}, /* L */
    {0x7f, 0x02, 0x0c, 0x02, 0x7f}, /* M */
    {0x7f, 0x04, 0x08, 0x10, 0x7f}, /* N */
    {0x3e, 0x41, 0x41, 0x41, 0x3e}, /* O */
    {0x7f, 0x09, 0x09, 0x09, 0x06}, /* P */
    {0x3e, 0x41, 0x51, 0x21, 0x5e}, /* Q */
    {0x7f, 0x09, 0x19, 0x29, 0x46}, /* R */
    {0x26, 0x49, 0x49, 0x49, 0x32}, /* S */
    {0x01, 0x01, 0x7f, 0x01, 0x01}, /* T */
    {0x3f, 0x40, 0x40, 0x40, 0x3f}, /* U */
    {0x1f, 0x20, 0x40, 0x20, 0x1f}, /* V */
    {0x3f, 0x40, 0x38, 0x40, 0x3f}, /* W */
    {0x63, 0x14, 0x08, 0x14, 0x63}, /* X */
    {0x07, 0x08, 0x70, 0x08, 0x07}, /* Y */
    {0x61, 0x51, 0x49, 0x45, 0x43}, /* Z */
};

static int glyph_index(char c) {
    if (c == ' ') return -1;
    if (c >= 'a' && c <= 'z') c = (char)(c - 32);
    if (c >= 'A' && c <= 'Z') return c - 'A';
    return -1;
}

static void draw_char(uint8_t *rgbx, int stride, int lim_w, int lim_h, int ox, int oy, char c, int scale,
                      uint8_t fg[3]) {
    int gi = glyph_index(c);
    if (gi < 0) return;
    for (int col = 0; col < 5; col++) {
        uint8_t bits = font5x7[gi][col];
        for (int row = 0; row < 7; row++) {
            if (!(bits & (1u << row))) continue;
            for (int sy = 0; sy < scale; sy++)
                for (int sx = 0; sx < scale; sx++) {
                    int x = ox + col * scale + sx, y = oy + row * scale + sy;
                    if (x < 0 || y < 0 || x >= lim_w || y >= lim_h) continue;
                    uint8_t *p = rgbx + (y * stride + x) * 4;
                    p[0] = fg[0];
                    p[1] = fg[1];
                    p[2] = fg[2];
                }
        }
    }
}

static void draw_label(uint8_t *rgbx, int stride, int lim_w, int lim_h, int x, int y, int max_w,
                       const char *text, int scale, uint8_t fg[3]) {
    int cx = x;
    for (const char *t = text; *t; t++) {
        if (*t == ' ') {
            cx += 3 * scale;
            continue;
        }
        draw_char(rgbx, stride, lim_w, lim_h, cx, y, *t, scale, fg);
        cx += 6 * scale;
        if (cx > x + max_w) break;
    }
}

static int bar_btn_width(int bar_w) {
    int w = bar_w - 2 * TOUCH_UI_BTN_MARGIN;
    if (w > TOUCH_UI_BTN_MAX_W) w = TOUCH_UI_BTN_MAX_W;
    if (w < 32) w = 32;
    return w;
}

static int bar_btn_x_centered(int bar_x0, int bar_w, int btn_w) {
    return bar_x0 + (bar_w - btn_w) / 2;
}

void touch_layout_buttons(const TouchView *v, TouchBtnLayout out[TOUCH_UI_COUNT]) {
    int overlay = use_overlay(v);
    int bar = touch_side_bar_buf_px(v);
    int btn_h = TOUCH_UI_BTN_MAX_H;

    memset(out, 0, sizeof(TouchBtnLayout) * TOUCH_UI_COUNT);

    if (overlay) {
        int x0 = v->geom.x_off;
        int x1 = x0 + v->geom.game_w;
        int edge = 54;
        int top = v->geom.y_off + 8;
        int bot = v->geom.y_off + 480 - 8 - btn_h;
        out[TOUCH_UI_MAGNET] = (TouchBtnLayout){x0 + 4, top, edge, btn_h, -1, 1};
        out[TOUCH_UI_ATTACK] = (TouchBtnLayout){x0 + 4, bot, edge, btn_h, -1, 1};
        int y0 = v->geom.y_off + (480 - 4 * btn_h - 3 * TOUCH_UI_BTN_GAP) / 2;
        out[TOUCH_UI_C] = (TouchBtnLayout){x1 - edge - 4, y0, edge, btn_h, 1, 1};
        y0 += btn_h + TOUCH_UI_BTN_GAP;
        out[TOUCH_UI_V] = (TouchBtnLayout){x1 - edge - 4, y0, edge, btn_h, 1, 1};
        y0 += btn_h + TOUCH_UI_BTN_GAP;
        out[TOUCH_UI_TAB] = (TouchBtnLayout){x1 - edge - 4, y0, edge, btn_h, 1, 1};
        y0 += btn_h + TOUCH_UI_BTN_GAP;
        out[TOUCH_UI_MENU] = (TouchBtnLayout){x1 - edge - 4, y0, edge, btn_h, 1, 1};
        return;
    }

    if (bar <= 0) return;

    int btn_w = bar_btn_width(bar);
    int lx = bar_btn_x_centered(0, bar, btn_w);
    int rx = bar_btn_x_centered(v->geom.x_off + v->geom.game_w, bar, btn_w);

    out[TOUCH_UI_MAGNET] = (TouchBtnLayout){lx, 36, btn_w, btn_h, -1, 0};
    out[TOUCH_UI_ATTACK] = (TouchBtnLayout){lx, 36 + btn_h + TOUCH_UI_BTN_GAP, btn_w, btn_h, -1, 0};

    int n = 4;
    int stack = n * btn_h + (n - 1) * TOUCH_UI_BTN_GAP;
    int y0 = (480 - stack) / 2;
    const TouchUiId right_ids[] = {TOUCH_UI_C, TOUCH_UI_V, TOUCH_UI_TAB, TOUCH_UI_MENU};
    for (int i = 0; i < n; i++) {
        out[right_ids[i]] = (TouchBtnLayout){rx, y0, btn_w, btn_h, 1, 0};
        y0 += btn_h + TOUCH_UI_BTN_GAP;
    }
}

void touch_layout_battle(const TouchView *v, int confirm, TouchBtnLayout out[TOUCH_UI_COUNT]) {
    int x0 = v->geom.x_off, y0 = v->geom.y_off;
    int x1 = x0 + v->geom.game_w, cx = (x0 + x1) / 2;
    memset(out, 0, sizeof(TouchBtnLayout) * TOUCH_UI_COUNT);
    out[TOUCH_UI_MENU] = (TouchBtnLayout){x1 - 66, y0 + 10, 56, 56, 1, 1};
    if (confirm) {
        out[TOUCH_UI_YES] = (TouchBtnLayout){cx - 130, y0 + 290, 120, 72, 0, 1};
        out[TOUCH_UI_NO] = (TouchBtnLayout){cx + 10, y0 + 290, 120, 72, 0, 1};
        return;
    }
    /* 2x3 grid of 76 px buttons in the panel below the radar (y >= 206, x <= 168). */
    out[TOUCH_UI_C] = (TouchBtnLayout){x0 + 6, y0 + 206, 76, 76, -1, 1};
    out[TOUCH_UI_V] = (TouchBtnLayout){x0 + 88, y0 + 206, 76, 76, -1, 1};
    out[TOUCH_UI_ATTACK] = (TouchBtnLayout){x0 + 6, y0 + 290, 76, 76, -1, 1};
    out[TOUCH_UI_TAB] = (TouchBtnLayout){x0 + 88, y0 + 290, 76, 76, -1, 1};
    out[TOUCH_UI_SELECT] = (TouchBtnLayout){x0 + 6, y0 + 374, 76, 76, -1, 1};
    out[TOUCH_UI_MAGNET] = (TouchBtnLayout){x0 + 88, y0 + 374, 76, 76, -1, 1};
}

int touch_hit_battle(const TouchView *v, int confirm, float win_x, float win_y, TouchUiId *id) {
    int bx, by;
    android_fb_window_to_buffer(&v->geom, win_x, win_y, &bx, &by);
    TouchBtnLayout rects[TOUCH_UI_COUNT];
    touch_layout_battle(v, confirm, rects);
    for (int i = 0; i < TOUCH_UI_COUNT; i++) {
        TouchBtnLayout *r = &rects[i];
        if (r->bw <= 0 || r->bh <= 0) continue;
        if (bx >= r->bx && bx < r->bx + r->bw && by >= r->by && by < r->by + r->bh) {
            *id = (TouchUiId)i;
            return 1;
        }
    }
    return 0;
}

int touch_in_stick_zone(const TouchView *v, int confirm, float win_x, float win_y) {
    if (confirm) return 0;
    int bx, by;
    android_fb_window_to_buffer(&v->geom, win_x, win_y, &bx, &by);
    if ((float)bx < (float)v->geom.x_off + 0.55f * (float)v->geom.game_w) return 0;
    if (by < v->geom.y_off + 120) return 0;
    TouchUiId id;
    if (touch_hit_battle(v, confirm, win_x, win_y, &id) && id == TOUCH_UI_MENU) return 0;
    return 1;
}

int touch_label_scale(const char *label, int btn_w, int btn_h) {
    for (int s = TOUCH_UI_FONT_SCALE; s >= 1; s--)
        if ((int)strlen(label) * 6 * s <= btn_w - 4 && 7 * s <= btn_h - 4) return s;
    return 1;
}

int touch_hit_button(const TouchView *v, float win_x, float win_y, TouchUiId *id) {
    int bx, by;
    android_fb_window_to_buffer(&v->geom, win_x, win_y, &bx, &by);
    TouchBtnLayout rects[TOUCH_UI_COUNT];
    touch_layout_buttons(v, rects);
    for (int i = 0; i < TOUCH_UI_COUNT; i++) {
        TouchBtnLayout *r = &rects[i];
        if (r->bw <= 0 || r->bh <= 0) continue;
        if (bx >= r->bx && bx < r->bx + r->bw && by >= r->by && by < r->by + r->bh) {
            *id = (TouchUiId)i;
            return 1;
        }
    }
    return 0;
}

static void btn_label(TouchUiId id, const char **t) {
    static const char *labels[TOUCH_UI_COUNT] = {
        "MAGNET", "ATTACK", "C", "V", "TAB", "MENU", "SELECT", "YES", "NO",
    };
    *t = labels[id];
}

void touch_draw_ui_buffer(uint8_t *rgbx_bits, int stride_px, const TouchView *v, unsigned pressed_mask) {
    TouchBtnLayout rects[TOUCH_UI_COUNT];
    touch_layout_buttons(v, rects);
    int lim_w = v->geom.buf_w;
    int lim_h = v->geom.buf_h;
    uint8_t fg[3] = {240, 240, 240};
    for (int i = 0; i < TOUCH_UI_COUNT; i++) {
        TouchBtnLayout *r = &rects[i];
        if (r->bw <= 0 || r->bh <= 0) continue;
        uint8_t bg[3] = {40, 40, 48};
        uint8_t hi[3] = {80, 120, 200};
        uint8_t *c = (pressed_mask & (1u << i)) ? hi : bg;
        int alpha = r->overlay ? 140 : 230;
        fill_round_rect(rgbx_bits, stride_px * 4, r->bx, r->by, r->bw, r->bh, 8, c[0], c[1], c[2],
                        (uint8_t)alpha);
        const char *label;
        btn_label((TouchUiId)i, &label);
        int scale = touch_label_scale(label, r->bw, r->bh);
        int tw = (int)strlen(label) * 6 * scale;
        int tx = r->bx + (r->bw - tw) / 2;
        int ty = r->by + (r->bh - 7 * scale) / 2;
        draw_label(rgbx_bits, stride_px, lim_w, lim_h, tx, ty, r->bw, label, scale, fg);
    }
}

static void fill_circle(uint8_t *px, int stride, int lim_w, int lim_h, int cx, int cy, int r,
                        int inner, uint8_t r8, uint8_t g8, uint8_t b8, uint8_t a) {
    for (int y = cy - r; y <= cy + r; y++) {
        if (y < 0 || y >= lim_h) continue;
        for (int x = cx - r; x <= cx + r; x++) {
            if (x < 0 || x >= lim_w) continue;
            int dx = x - cx, dy = y - cy, d2 = dx * dx + dy * dy;
            if (d2 > r * r || (inner > 0 && d2 < inner * inner)) continue;
            uint8_t *p = px + y * stride + x * 4;
            uint8_t ia = (uint8_t)(255 - a);
            p[0] = (uint8_t)((p[0] * ia + r8 * a) / 255);
            p[1] = (uint8_t)((p[1] * ia + g8 * a) / 255);
            p[2] = (uint8_t)((p[2] * ia + b8 * a) / 255);
        }
    }
}

/* Annulus of outer radius r, 6 px wide. */
static void ring(uint8_t *px, int stride, int lim_w, int lim_h, int cx, int cy, int r, uint8_t a) {
    fill_circle(px, stride, lim_w, lim_h, cx, cy, r, r - 6, 255, 255, 255, a);
}

void touch_draw_ctl(uint8_t *rgbx_bits, int stride_px, const TouchView *v, const TouchCtl *t) {
    if (!t->battle) return;
    TouchBtnLayout rects[TOUCH_UI_COUNT];
    touch_layout_battle(v, t->confirm, rects);
    int lim_w = v->geom.buf_w, lim_h = v->geom.buf_h;
    uint8_t fg[3] = {240, 240, 240};
    for (int i = 0; i < TOUCH_UI_COUNT; i++) {
        TouchBtnLayout *r = &rects[i];
        if (r->bw <= 0 || r->bh <= 0) continue;
        if (r->bx < 0 || r->by < 0 || r->bx + r->bw > lim_w || r->by + r->bh > lim_h) continue;
        uint8_t bg[3] = {40, 40, 48};
        uint8_t hi[3] = {80, 120, 200};
        uint8_t *c = (t->pressed & (1u << i)) ? hi : bg;
        fill_round_rect(rgbx_bits, stride_px * 4, r->bx, r->by, r->bw, r->bh, 8, c[0], c[1], c[2], 150);
        const char *label;
        btn_label((TouchUiId)i, &label);
        int scale = touch_label_scale(label, r->bw, r->bh);
        int tw = (int)strlen(label) * 6 * scale;
        draw_label(rgbx_bits, stride_px, lim_w, lim_h, r->bx + (r->bw - tw) / 2,
                   r->by + (r->bh - 7 * scale) / 2, r->bw, label, scale, fg);
    }
    if (t->confirm) return;
    if (t->stick.active) {
        float kx, ky;
        stick_knob(&t->stick, &kx, &ky);
        ring(rgbx_bits, stride_px * 4, lim_w, lim_h, (int)t->stick.cx, (int)t->stick.cy, STICK_R, 70);
        fill_circle(rgbx_bits, stride_px * 4, lim_w, lim_h, (int)kx, (int)ky, STICK_KNOB_R, 0,
                    255, 255, 255, 130);
    } else {
        int x0, y0, x1, y1;
        touch_game_buf_rect(v, &x0, &y0, &x1, &y1);
        ring(rgbx_bits, stride_px * 4, lim_w, lim_h, x1 - 110, y0 + 370, STICK_R, 35);
    }
}

static int dist_sq(int x0, int y0, int x1, int y1) {
    int dx = x1 - x0, dy = y1 - y0;
    return dx * dx + dy * dy;
}

static void maybe_held(TouchState *s, int32_t gx, int32_t gy, uint32_t now_ms, TouchOut *o) {
    if (s->held || !s->active || s->ui_active) return;
    if ((int32_t)(now_ms - s->down_ms) < TOUCH_HELD_MS) return;
    if (dist_sq(gx, gy, s->down_gx, s->down_gy) > TOUCH_HELD_RADIUS_PX * TOUCH_HELD_RADIUS_PX) return;
    s->held = 1;
    s->left_down = 1;
    o->left_down = 1;
}

void touch_on_frame(TouchState *s, uint32_t frame, uint32_t now_ms, TouchOut *o) {
    clear_out(o);
    maybe_held(s, s->cx, s->cy, now_ms, o);
    if (s->tap_release_left && frame >= s->tap_release_frame) {
        s->tap_release_left = 0;
        s->left_down = 0;
        o->left_up = 1;
    }
    if (s->tap_release_right && frame >= s->tap_release_right_frame) {
        s->tap_release_right = 0;
        o->right_up = 1;
    }
}

int touch_ui_pointer(TouchState *s, const TouchView *v, int action,
                     float win_x, float win_y, TouchOut *o) {
    clear_out(o);
    TouchUiId id;
    int hit = touch_hit_button(v, win_x, win_y, &id);
    if (action == 0) { /* down */
        if (!hit) return 0;
        s->ui_active = 1;
        s->ui_id = id;
        s->ui_pressed |= 1u << id;
        switch (id) {
        case TOUCH_UI_MAGNET:
            o->right_down = 1;
            break;
        case TOUCH_UI_ATTACK:
            o->vk_down = 0x11;
            o->dik_down = 0x1d;
            break;
        case TOUCH_UI_C:
            o->vk_down = 'C';
            o->dik_down = 0x2e;
            break;
        case TOUCH_UI_V:
            o->vk_down = 'V';
            o->dik_down = 0x2f;
            break;
        case TOUCH_UI_TAB:
            o->vk_down = 0x09;
            o->dik_down = 0x0f;
            break;
        case TOUCH_UI_MENU:
            o->vk_down = 0x1b;
            o->dik_down = 0x01;
            break;
        default:
            break;
        }
        return 1;
    }
    if (action == 2) { /* cancel */
        action = 1;
    }
    if (action == 1 && s->ui_active) { /* up */
        id = s->ui_id;
        s->ui_pressed &= ~(1u << id);
        s->ui_active = 0;
        switch (id) {
        case TOUCH_UI_MAGNET:
            o->right_up = 1;
            break;
        case TOUCH_UI_ATTACK:
            o->vk_up = 0x11;
            o->dik_up = 0x1d;
            break;
        case TOUCH_UI_C:
            o->vk_up = 'C';
            o->dik_up = 0x2e;
            break;
        case TOUCH_UI_V:
            o->vk_up = 'V';
            o->dik_up = 0x2f;
            break;
        case TOUCH_UI_TAB:
            o->vk_up = 0x09;
            o->dik_up = 0x0f;
            break;
        case TOUCH_UI_MENU:
            o->vk_up = 0x1b;
            o->dik_up = 0x01;
            break;
        default:
            break;
        }
        return 1;
    }
    return s->ui_active;
}

void touch_second_finger_tap(TouchState *s, int action, float win_x, float win_y,
                             uint32_t now_ms, uint32_t frame, TouchOut *o) {
    (void)win_x;
    (void)win_y;
    clear_out(o);
    if (action == 0) {
        s->ptr1_down_ms = now_ms;
        s->ptr1_tap_pending = 1;
    } else if (action == 1 && s->ptr1_tap_pending) {
        s->ptr1_tap_pending = 0;
        if ((int32_t)(now_ms - s->ptr1_down_ms) < TOUCH_TAP_MAX_MS) {
            o->right_down = 1;
            s->tap_release_right = 1;
            s->tap_release_right_frame = frame + TOUCH_TAP_RELEASE_FRAMES;
        }
    } else if (action == 2) {
        s->ptr1_tap_pending = 0;
    }
}

int touch_motion(TouchState *s, const TouchView *v, int action, int ptr_id,
                 float win_x, float win_y, int32_t gx, int32_t gy, uint32_t now_ms,
                 uint32_t frame, TouchOut *o) {
    (void)v;
    (void)win_x;
    (void)win_y;
    clear_out(o);

    if (action == 0) { /* DOWN */
        s->active = 1;
        s->ptr0_id = ptr_id;
        s->down_gx = gx;
        s->down_gy = gy;
        s->down_ms = now_ms;
        s->held = 0;
        o->cursor_warp = 1;
        o->warp_gx = gx;
        o->warp_gy = gy;
        s->cx = gx;
        s->cy = gy;
        return 1;
    }
    if (!s->active || ptr_id != s->ptr0_id) return 0;

    if (action == 2) action = 1;

    if (action == 3) { /* MOVE */
        maybe_held(s, gx, gy, now_ms, o);
        o->rel_dx = gx - s->cx;
        o->rel_dy = gy - s->cy;
        s->cx = gx;
        s->cy = gy;
        return 1;
    }

    if (action == 1) { /* UP */
        s->active = 0;
        int32_t dur = (int32_t)(now_ms - s->down_ms);
        int moved = dist_sq(gx, gy, s->down_gx, s->down_gy) > TOUCH_HELD_RADIUS_PX * TOUCH_HELD_RADIUS_PX;
        s->cx = gx;
        s->cy = gy;
        if (s->held) {
            s->held = 0;
            if (s->left_down) {
                s->left_down = 0;
                o->left_up = 1;
            }
        } else if (!moved && dur < TOUCH_TAP_MAX_MS) {
            o->left_down = 1;
            s->left_down = 1;
            s->tap_release_left = 1;
            s->tap_release_frame = frame + TOUCH_TAP_RELEASE_FRAMES;
        }
        return 1;
    }
    return 0;
}
/* ---- pointer router ---- */

/* mouse: 1 = left button, 2 = right button */
static const struct { uint32_t vk; int dik; int mouse; } k_btn[TOUCH_UI_COUNT] = {
    [TOUCH_UI_MAGNET] = {0, 0, 2},
    [TOUCH_UI_SELECT] = {0, 0, 1},
    [TOUCH_UI_ATTACK] = {0x11, 0x1d, 0},
    [TOUCH_UI_C] = {'C', 0x2e, 0},
    [TOUCH_UI_V] = {'V', 0x2f, 0},
    [TOUCH_UI_TAB] = {0x09, 0x0f, 0},
    [TOUCH_UI_MENU] = {0x1b, 0x01, 0},
    [TOUCH_UI_YES] = {0x59, 0x15, 0},
    [TOUCH_UI_NO] = {0x4e, 0x31, 0},
};

static void btn_emit(TouchOut *o, TouchUiId id, int down) {
    if (k_btn[id].mouse == 1) { if (down) o->left_down = 1; else o->left_up = 1; }
    else if (k_btn[id].mouse == 2) { if (down) o->right_down = 1; else o->right_up = 1; }
    else if (down) { o->vk_down = k_btn[id].vk; o->dik_down = k_btn[id].dik; }
    else { o->vk_up = k_btn[id].vk; o->dik_up = k_btn[id].dik; }
}

void touch_ctl_init(TouchCtl *t) {
    memset(t, 0, sizeof *t);
    for (int i = 0; i < TOUCH_MAX_PTR; i++) t->ptr[i].id = -1;
    touch_state_init(&t->legacy);
}

/* Entering the quit prompt: freeze stick and action buttons. Their releases go
 * out from touch_ctl_frame (one key per TouchOut), fingers become inert. */
static void ctl_set_confirm(TouchCtl *t, int on) {
    t->confirm = on;
    if (!on) return;
    stick_release(&t->stick);
    unsigned keep = (1u << TOUCH_UI_MENU) | (1u << TOUCH_UI_YES) | (1u << TOUCH_UI_NO);
    unsigned held = t->pressed & ~keep;
    t->pressed &= ~held;
    t->pending_rel |= held;
    for (int i = 0; i < TOUCH_MAX_PTR; i++)
        if (t->ptr[i].id >= 0 && t->ptr[i].role == ROLE_BUTTON && (held & (1u << t->ptr[i].btn)))
            t->ptr[i].role = ROLE_IGNORED;
}

void touch_ctl_set_battle(TouchCtl *t, int battle) {
    t->battle = battle;
    if (!battle) t->confirm = 0;
}

void touch_ctl_escape(TouchCtl *t) {
    if (t->battle) ctl_set_confirm(t, !t->confirm);
}

void touch_ctl_pointer(TouchCtl *t, const TouchView *v, int action, int ptr_id,
                       float win_x, float win_y, int32_t gx, int32_t gy,
                       uint32_t now_ms, uint32_t frame, TouchOut *o) {
    clear_out(o);
    int slot = -1;
    for (int i = 0; i < TOUCH_MAX_PTR; i++)
        if (t->ptr[i].id == ptr_id) { slot = i; break; }

    if (action == 0) {
        if (slot >= 0) return; /* duplicate down */
        for (int i = 0; i < TOUCH_MAX_PTR; i++)
            if (t->ptr[i].id < 0) { slot = i; break; }
        if (slot < 0) return; /* no free slot: ignore, nothing can get stuck */
        t->ptr[slot].id = ptr_id;
        t->ptr[slot].role = ROLE_IGNORED;
        if (t->battle) {
            TouchUiId id;
            if (touch_hit_battle(v, t->confirm, win_x, win_y, &id)) {
                t->ptr[slot].role = ROLE_BUTTON;
                t->ptr[slot].btn = id;
                t->pressed |= 1u << id;
                btn_emit(o, id, 1);
                if (id == TOUCH_UI_MENU) ctl_set_confirm(t, !t->confirm);
                else if (id == TOUCH_UI_YES || id == TOUCH_UI_NO) t->confirm = 0;
            } else if (touch_in_stick_zone(v, t->confirm, win_x, win_y) && !t->stick.active) {
                int bx, by;
                android_fb_window_to_buffer(&v->geom, win_x, win_y, &bx, &by);
                t->ptr[slot].role = ROLE_STICK;
                stick_press(&t->stick, (float)bx, (float)by);
            }
        } else {
            int menu_ptr = 0;
            for (int i = 0; i < TOUCH_MAX_PTR; i++)
                if (i != slot && t->ptr[i].id >= 0 && t->ptr[i].role == ROLE_MENU_PTR) menu_ptr = 1;
            if (!menu_ptr) {
                t->ptr[slot].role = ROLE_MENU_PTR;
                touch_motion(&t->legacy, v, 0, ptr_id, win_x, win_y, gx, gy, now_ms, frame, o);
            } else {
                int second = 0;
                for (int i = 0; i < TOUCH_MAX_PTR; i++)
                    if (i != slot && t->ptr[i].id >= 0 && t->ptr[i].role == ROLE_MENU_SECOND) second = 1;
                if (!second) {
                    t->ptr[slot].role = ROLE_MENU_SECOND;
                    touch_second_finger_tap(&t->legacy, 0, win_x, win_y, now_ms, frame, o);
                }
            }
        }
        return;
    }

    if (slot < 0) return;
    if (action == 2) action = 1; /* CANCEL is exactly UP */
    TouchRole role = t->ptr[slot].role;

    if (action == 3) {
        if (role == ROLE_STICK) {
            int bx, by;
            android_fb_window_to_buffer(&v->geom, win_x, win_y, &bx, &by);
            stick_move(&t->stick, (float)bx, (float)by);
        } else if (role == ROLE_MENU_PTR) {
            touch_motion(&t->legacy, v, 3, ptr_id, win_x, win_y, gx, gy, now_ms, frame, o);
        }
        return;
    }

    if (action == 1) {
        switch (role) {
        case ROLE_STICK:
            stick_release(&t->stick);
            break;
        case ROLE_BUTTON: {
            TouchUiId id = t->ptr[slot].btn;
            if (t->pressed & (1u << id)) {
                t->pressed &= ~(1u << id);
                btn_emit(o, id, 0);
            }
            break;
        }
        case ROLE_MENU_PTR:
            touch_motion(&t->legacy, v, 1, ptr_id, win_x, win_y, gx, gy, now_ms, frame, o);
            break;
        case ROLE_MENU_SECOND:
            touch_second_finger_tap(&t->legacy, 1, win_x, win_y, now_ms, frame, o);
            break;
        default:
            break;
        }
        t->ptr[slot].id = -1;
        t->ptr[slot].role = ROLE_NONE;
    }
}

void touch_ctl_frame(TouchCtl *t, uint32_t frame, uint32_t now_ms, TouchOut *o) {
    touch_on_frame(&t->legacy, frame, now_ms, o);
    if (t->pending_rel) {
        for (int i = 0; i < TOUCH_UI_COUNT; i++)
            if (t->pending_rel & (1u << i)) {
                t->pending_rel &= ~(1u << i);
                btn_emit(o, (TouchUiId)i, 0);
                break;
            }
    }
    if (t->stick.active) stick_step(&t->stick, &o->stick_dx, &o->stick_dy);
}
