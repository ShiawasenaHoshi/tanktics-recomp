#include <stdlib.h>
#include <string.h>
#include "hires/hires.h"
#include "platform.h"

HiresGeom g_hires;

void hires_geom(HiresMode mode, HiresGeom *g) {
    g->mode = mode;
    if (mode == HIRES_OFF) {
        g->scale = 1;
        g->buf_w = 736;
        g->buf_h = 552;
    } else {
        g->scale = (mode == HIRES_X2) ? 2 : 1;
        g->buf_w = 1472;
        g->buf_h = 1104;
    }
    g->buf_bytes = (uint32_t)g->buf_w * (uint32_t)g->buf_h;
    g->anchor = (uint32_t)(36 * g->scale * g->buf_w + 48 * g->scale);
    g->win_x = 216 * g->scale;
    g->win_y = 44 * g->scale;
    g->win_w = 464 * g->scale;
    g->win_h = 464 * g->scale;
    if (mode == HIRES_X2) {
        g->ext_w = 1472;
        g->ext_h = 1104;
    } else {
        g->ext_w = 736;
        g->ext_h = 552;
    }
    g->out_w = 640;
}

void hires_set_mode(HiresMode mode) { hires_geom(mode, &g_hires); }

int hires_wide_clamp(int w) {
    w = (w + 7) & ~7;
    if (w < 640) w = 640;
    if (w > 1120) w = 1120;
    return w;
}

int hires_wide_width(int win_w, int win_h) {
    if (win_w <= 0 || win_h <= 0) return 640;
    return hires_wide_clamp((480 * win_w + win_h - 1) / win_h);
}

void hires_geom_wide(int out_w, HiresGeom *g) {
    int extra;
    hires_geom(HIRES_BIGBUF, g);
    g->mode = HIRES_WIDE;
    g->out_w = hires_wide_clamp(out_w);
    extra = g->out_w - 640;
    g->win_w = 464 + extra;
    g->ext_w = 736 + extra;
}

void hires_set_wide(int out_w) { hires_geom_wide(out_w, &g_hires); }

int hires_parse_arg(const char *arg) {
    if (!strcmp(arg, "--hires-bigbuf")) { hires_set_mode(HIRES_BIGBUF); return 1; }
    if (!strcmp(arg, "--hires2x")) { hires_set_mode(HIRES_X2); return 1; }
    if (!strncmp(arg, "--wide=", 7)) {
        char *end;
        long w = strtol(arg + 7, &end, 10);
        if (end == arg + 7 || *end != '\0') return 0;
        hires_set_wide((int)w);
        return 1;
    }
    return 0;
}

void hires_install(CPU *c) {
    (void)c;
    if (g_hires.mode != HIRES_OFF)
        hires_sprites_install();
    if (g_hires.mode != HIRES_OFF) {
        hires_buf_install();
        hires_blit_install();
        hires_scroll_install();
        hires_terrain_install();
        if (g_hires.mode == HIRES_WIDE)
            hires_wide_install();
    }
    plat_set_screen_w(g_hires.out_w);
    if (g_hires.out_w > 640)
        hires_present_install();
}

uint32_t hires_view(void) { return MEM32(0x66ae88u); }