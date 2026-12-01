#include <string.h>
#include "hires/hires.h"
#include "platform.h"
#include "mem.h"

void hires_compose(const uint8_t *scr, int scr_pitch, const HiresWin *win,
                   const uint8_t *world, int out_w, uint8_t *out) {
    if (!win->active) {
        int off = (out_w - 640) / 2;
        memset(out, 0, (size_t)out_w * 480);
        for (int y = 0; y < 480; y++)
            memcpy(out + (size_t)y * out_w + off, scr + (size_t)y * scr_pitch, 640);
        return;
    }
    int x = win->x, rf = win->rf;
    int tile = 640 - rf - x;
    for (int y = 0; y < 480; y++) {
        const uint8_t *s = scr + (size_t)y * scr_pitch;
        uint8_t *o = out + (size_t)y * out_w;
        memcpy(o, s, (size_t)x);
        if (y >= win->y && y < win->y + win->h) {
            memcpy(o + x, world + (size_t)(y - win->y) * win->w, (size_t)win->w);
        } else {
            for (int cx = x; cx < out_w - rf; cx++)
                o[cx] = s[x + (cx - x) % tile];
        }
        memcpy(o + out_w - rf, s + 640 - rf, (size_t)rf);
    }
}

static uint8_t g_world[1120 * 480];
static uint8_t g_out[1120 * 480];
static HiresWin g_snap;   /* окно, снятое при копировании в экран; active = снимок годен */

/* Буфер мира очищается (0x447380) после копирования окна и до показа кадра, поэтому окно
 * снимается здесь — в момент копирования 0x42abf0/0x42ac50, из полей вида. */
void hires_snapshot_window(void) {
    if (g_hires.out_w <= 640) return;
    uint32_t view = MEM32(0x66ae88u);
    g_snap.active = 0;
    if (!view) return;
    HiresWin w = {0};
    w.x = (int16_t)MEM16(view + 8);  w.y = (int16_t)MEM16(view + 0xa);
    w.w = (int16_t)MEM16(view + 0x14); w.h = (int16_t)MEM16(view + 0x16);
    int ox = (int16_t)MEM16(view + 0x2a), oy = (int16_t)MEM16(view + 0x2c);
    w.rf = 8;
    if (w.w <= 0 || w.w > 1120 || w.h <= 0 || w.h > 480 ||
        w.x < 0 || w.y < 0 || w.x + w.w > g_hires.out_w - w.rf ||
        w.y + w.h > 480 || w.x >= 640 - w.rf || ox < 0 || oy < 0 ||
        ox + w.w > g_hires.buf_w || oy + w.h > g_hires.buf_h)
        return;
    uint32_t buf = MEM32(view + 0x2e);
    for (int r = 0; r < w.h; r++)
        mem_read_block(buf + (uint32_t)((oy + r) * g_hires.buf_w + ox),
                       g_world + (size_t)r * w.w, (uint32_t)w.w);
    w.active = 1;
    g_snap = w;
}

static int present8_hook(const uint8_t *pix, int pitch, int w, int h, const uint8_t *pal) {
    if (w != 640 || h != 480) return 0;
    uint32_t view = MEM32(0x66ae88u);
    HiresWin win = g_snap;
    if (!(view && MEM8(0x66ae90u) == 1)) { g_snap.active = 0; win.active = 0; }
    /* Pointer follows the picture: whole wide frame in battle, centred 640 elsewhere. */
    plat_set_screen_w(win.active ? g_hires.out_w : 640);
    plat_set_pointer_origin_x(win.active ? 0 : (g_hires.out_w - 640) / 2);
    hires_compose(pix, pitch, &win, g_world, g_hires.out_w, g_out);
    plat_present8(g_out, g_hires.out_w, g_hires.out_w, 480, pal);
    return 1;
}

void hires_present_install(void) { ddraw_set_present8_hook(present8_hook); }
