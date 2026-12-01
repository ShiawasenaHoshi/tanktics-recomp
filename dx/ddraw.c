#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "com.h"
#include "platform.h"

typedef struct Palette { uint8_t rgbx[256 * 4]; } Palette;
typedef struct Surface {
    uint32_t w, h, bpp, pitch, pixels, caps;
    struct Surface *back; uint32_t back_obj; Palette *pal; uint32_t self_obj;
} Surface;
typedef struct { int version; uint32_t w, h, bpp; Surface *primary; } DDraw;
typedef struct Clipper { char _; } Clipper;

static uint32_t vt_dd1, vt_dd2, vt_s1, vt_s2, vt_s3, vt_pal, vt_clip;
static Surface *g_primary;
static Present8Hook g_present8_hook;
void ddraw_set_present8_hook(Present8Hook hook) { g_present8_hook = hook; }

static const uint8_t IID_DD[8] = {0xa5, 0x21, 0x00, 0x20, 0xaf, 0x0b, 0xe5, 0x60};
static const uint8_t IID_DD2[8] = {0xa2, 0xde, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56};
static const uint8_t IID_S2[8] = {0x94, 0x41, 0xa8, 0x23, 0x03, 0xc1, 0x0e, 0x27};
static const uint8_t IID_S3[8] = {0xa1, 0xd5, 0x00, 0xaa, 0x00, 0xb8, 0xdf, 0xbb};

static uint32_t Unsupported(CPU *c) { (void)c; return 0x80004001u; }     /* E_NOTIMPL */
static uint32_t Ok(CPU *c) { (void)c; return 0; }

static void free_palette(void *p) { free(p); }
static void free_clipper(void *p) { free(p); }
static void free_surface(void *p) {
    Surface *s = p;
    if (s->pixels) hostobj_free(s->pixels, s->pitch * s->h);
    if (g_primary == s) g_primary = NULL;
    free(s);
}
static void free_ddraw(void *p) { free(p); }

static uint32_t Pal_AddRef(CPU *c) { return com_iface_addref(ARG(0)); }
static uint32_t Pal_Release(CPU *c) { return com_iface_release(ARG(0), free_palette); }
static uint32_t Clip_AddRef(CPU *c) { return com_iface_addref(ARG(0)); }
static uint32_t Clip_Release(CPU *c) { return com_iface_release(ARG(0), free_clipper); }
static uint32_t S_AddRef(CPU *c) { return com_iface_addref(ARG(0)); }
static uint32_t S_Release(CPU *c) { return com_iface_release(ARG(0), free_surface); }
static uint32_t DD_AddRef(CPU *c) { return com_iface_addref(ARG(0)); }
static uint32_t DD_Release(CPU *c) { return com_iface_release(ARG(0), free_ddraw); }

/* --- палитра --- */
static uint32_t Pal_SetEntries(CPU *c) {
    Palette *p = THIS_HOST(Palette);
    uint32_t start = ARG(2), n = ARG(3), src = ARG(4);
    for (uint32_t i = 0; i < n && start + i < 256; i++)
        for (int k = 0; k < 4; k++) p->rgbx[(start + i) * 4 + k] = MEM8(src + 4 * i + (uint32_t)k);
    return 0;
}
static uint32_t Pal_GetEntries(CPU *c) {
    Palette *p = THIS_HOST(Palette);
    uint32_t start = ARG(2), n = ARG(3), dst = ARG(4);
    for (uint32_t i = 0; i < n && start + i < 256; i++) mem_write_block(dst + 4 * i, &p->rgbx[(start + i) * 4], 4);
    return 0;
}
static uint32_t Pal_QI(CPU *c) { WMEM32(ARG(2), ARG(0)); com_iface_addref(ARG(0)); return 0; }
static const Method m_pal[] = {
    {"QueryInterface", Pal_QI, 3}, {"AddRef", Pal_AddRef, 1}, {"Release", Pal_Release, 1},
    {"GetCaps", Ok, 2}, {"GetEntries", Pal_GetEntries, 5}, {"Initialize", Ok, 4}, {"SetEntries", Pal_SetEntries, 5},
};

/* --- клиппер --- */
static uint32_t Clip_QI(CPU *c) { WMEM32(ARG(2), ARG(0)); com_iface_addref(ARG(0)); return 0; }
static const Method m_clip[] = {
    {"QueryInterface", Clip_QI, 3}, {"AddRef", Clip_AddRef, 1}, {"Release", Clip_Release, 1},
    {"GetClipList", Unsupported, 4}, {"GetHWnd", Ok, 2}, {"Initialize", Ok, 3}, {"IsClipListChanged", Ok, 2},
    {"SetClipList", Ok, 3}, {"SetHWnd", Ok, 3},
};

/* --- поверхности --- */
static Surface *surface_new(uint32_t w, uint32_t h, uint32_t bpp, uint32_t caps) {
    Surface *s = calloc(1, sizeof *s);
    s->w = w; s->h = h; s->bpp = bpp; s->caps = caps;
    s->pitch = (w * bpp / 8 + 3u) & ~3u;
    s->pixels = hostobj_alloc(s->pitch * h);
    return s;
}
static uint32_t surface_obj(Surface *s, int version) {
    uint32_t vt = version == 3 ? vt_s3 : version == 2 ? vt_s2 : vt_s1;
    s->self_obj = com_object(vt, s);
    return s->self_obj;
}

static void fill_pixfmt(uint32_t pf, uint32_t bpp) {
    mem_fill(pf, 0, 32);
    WMEM32(pf, 32);
    if (bpp == 8) { WMEM32(pf + 4, 0x40 | 0x20); WMEM32(pf + 12, 8); }
    else { WMEM32(pf + 4, 0x40); WMEM32(pf + 12, bpp);
           if (bpp == 16) { WMEM32(pf + 16, 0xf800); WMEM32(pf + 20, 0x07e0); WMEM32(pf + 24, 0x001f); }
           else { WMEM32(pf + 16, 0xff0000); WMEM32(pf + 20, 0x00ff00); WMEM32(pf + 24, 0x0000ff); } }
}
static void fill_desc(uint32_t d, Surface *s, int with_ptr) {
    uint32_t size = MEM32(d) ? MEM32(d) : 0x6c;
    mem_fill(d, 0, size);
    WMEM32(d, size);
    WMEM32(d + 4, 1 | 2 | 4 | 8 | 0x1000 | (with_ptr ? 0x800 : 0));
    WMEM32(d + 8, s->h); WMEM32(d + 12, s->w); WMEM32(d + 16, s->pitch);
    if (with_ptr) WMEM32(d + 0x24, s->pixels);
    fill_pixfmt(d + 0x48, s->bpp);
    WMEM32(d + 0x68, s->caps);
}

static void present(Surface *s) {
    uint32_t bytes = s->pitch * s->h;
    uint8_t *tmp = malloc(bytes);
    mem_read_block(s->pixels, tmp, bytes);
    if (s->bpp == 8) {
        static const uint8_t gray[256 * 4];
        const uint8_t *pal = s->pal ? s->pal->rgbx : (g_primary && g_primary->pal ? g_primary->pal->rgbx : gray);
        if (!g_present8_hook || !g_present8_hook(tmp, (int)s->pitch, (int)s->w, (int)s->h, pal))
            plat_present8(tmp, (int)s->pitch, (int)s->w, (int)s->h, pal);
    } else if (s->bpp == 16) {
        int px = (int)s->w, py = (int)s->h, pitch = (int)s->pitch;
        uint16_t *rgb = malloc((size_t)px * (size_t)py * 2);
        for (int y = 0; y < py; y++) {
            const uint8_t *row = tmp + (size_t)y * (size_t)pitch;
            for (int x = 0; x < px; x++) {
                uint32_t o = (uint32_t)x * 2;
                rgb[y * px + x] = (uint16_t)(row[o] | (row[o + 1] << 8));
            }
        }
        plat_present16(rgb, px * 2, px, py);
        free(rgb);
    }
    free(tmp);
    plat_frame_done();
}

static uint32_t S_QI(CPU *c) {
    Surface *s = THIS_HOST(Surface);
    uint32_t iid = ARG(1), out = ARG(2);
    int v = 0;
    if (MEM32(iid) == 0x6c14db81u) v = 1;
    else if (guid_eq(iid, 0x57805885u, 0x6eec, 0x11cf, IID_S2)) v = 2;
    else if (guid_eq(iid, 0xda044e00u, 0x69b2, 0x11d0, IID_S3)) v = 3;
    if (!v) { WMEM32(out, 0); return 0x80004002u; }
    uint32_t vt = v == 3 ? vt_s3 : v == 2 ? vt_s2 : vt_s1;
    WMEM32(out, com_object(vt, s));
    return 0;
}
static uint32_t S_Lock(CPU *c) { fill_desc(ARG(2), THIS_HOST(Surface), 1); return 0; }
static uint32_t S_Unlock(CPU *c) { (void)c; return 0; }
static uint32_t S_GetSurfaceDesc(CPU *c) { fill_desc(ARG(1), THIS_HOST(Surface), 0); return 0; }
static uint32_t S_GetPixelFormat(CPU *c) { fill_pixfmt(ARG(1), THIS_HOST(Surface)->bpp); return 0; }
static uint32_t S_GetCaps(CPU *c) { WMEM32(ARG(1), THIS_HOST(Surface)->caps); return 0; }
static uint32_t S_SetPalette(CPU *c) { THIS_HOST(Surface)->pal = ARG(1) ? com_host(ARG(1)) : NULL; return 0; }
static uint32_t S_GetPalette(CPU *c) { (void)c; return 0x88760083u; }   /* DDERR_NOPALETTEATTACHED */
static uint32_t S_GetAttachedSurface(CPU *c) {
    Surface *s = THIS_HOST(Surface);
    if (!s->back) { WMEM32(ARG(2), 0); return 0x887600ffu; }   /* DDERR_NOTFOUND */
    WMEM32(ARG(2), s->back_obj);
    com_iface_addref(s->back_obj);
    return 0;
}
static void norm_rect(int32_t l, int32_t t, int32_t r, int32_t b, int32_t *x, int32_t *y, int32_t *w, int32_t *h) {
    if (r < l) { int32_t t0 = l; l = r; r = t0; }
    if (b < t) { int32_t t0 = t; t = b; b = t0; }
    *x = l; *y = t; *w = r - l; *h = b - t;
}

static void clip_to_surface(Surface *s, int32_t *x, int32_t *y, int32_t *w, int32_t *h) {
    if (*w <= 0 || *h <= 0) { *w = 0; return; }
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    if (*x + *w > (int32_t)s->w) *w = (int32_t)s->w - *x;
    if (*y + *h > (int32_t)s->h) *h = (int32_t)s->h - *y;
    if (*w <= 0 || *h <= 0) *w = 0;
}

static void copy_chunked(uint32_t src, uint32_t dst, uint32_t row_bytes) {
    uint8_t chunk[4096];
    for (uint32_t off = 0; off < row_bytes; off += sizeof chunk) {
        uint32_t n = row_bytes - off;
        if (n > sizeof chunk) n = (uint32_t)sizeof chunk;
        mem_read_block(src + off, chunk, n);
        mem_write_block(dst + off, chunk, n);
    }
}

static uint32_t S_Flip(CPU *c) {
    Surface *s = THIS_HOST(Surface);
    if (s->back) {
        /* Копия back→front: стабильный lpSurface (save-under курсора не ломается при swap указателей). */
        uint32_t n = s->pitch * s->h;
        uint8_t *buf = malloc(n);
        if (buf) {
            mem_read_block(s->back->pixels, buf, n);
            mem_write_block(s->pixels, buf, n);
            free(buf);
        }
    }
    present(s);
    return 0;
}
static uint32_t S_Blt(CPU *c) {
    /* Blt(this, dstRect, src, srcRect, flags, fx). Поддержано: копирование без масштаба и DDBLT_COLORFILL (0x400). */
    Surface *d = THIS_HOST(Surface);
    uint32_t drect = ARG(1), srcobj = ARG(2), srect = ARG(3), flags = ARG(4), fx = ARG(5);
    int32_t dx = 0, dy = 0, w = (int32_t)d->w, h = (int32_t)d->h;
    if (drect) {
        int32_t l = (int32_t)MEM32(drect), t = (int32_t)MEM32(drect + 4);
        int32_t r = (int32_t)MEM32(drect + 8), b = (int32_t)MEM32(drect + 12);
        norm_rect(l, t, r, b, &dx, &dy, &w, &h);
    }
    clip_to_surface(d, &dx, &dy, &w, &h);
    if (w <= 0) return 0;
    uint32_t bpp = d->bpp / 8;
    if (flags & 0x400) {
        uint32_t color = MEM32(fx + 0x50);                       /* DDBLTFX.dwFillColor */
        for (int32_t y = 0; y < h; y++)
            for (int32_t x = 0; x < w; x++) {
                uint32_t a = d->pixels + (uint32_t)(dy + y) * d->pitch + (uint32_t)(dx + x) * bpp;
                if (bpp == 1) WMEM8(a, (uint8_t)color); else if (bpp == 2) WMEM16(a, (uint16_t)color); else WMEM32(a, color);
            }
    } else if (srcobj) {
        Surface *s = com_host(srcobj);
        if (!s) return 0;
        int32_t sx = 0, sy = 0, sw = (int32_t)w, sh = h;
        if (srect) {
            int32_t l = (int32_t)MEM32(srect), t = (int32_t)MEM32(srect + 4);
            int32_t r = (int32_t)MEM32(srect + 8), b = (int32_t)MEM32(srect + 12);
            norm_rect(l, t, r, b, &sx, &sy, &sw, &sh);
        }
        clip_to_surface(s, &sx, &sy, &sw, &sh);
        if (sw <= 0) return 0;
        if (sw < w) w = sw;
        if (sh < h) h = sh;
        uint32_t row_bytes = (uint32_t)w * bpp;
        for (int32_t y = 0; y < h; y++)
            copy_chunked(s->pixels + (uint32_t)(sy + y) * s->pitch + (uint32_t)sx * bpp,
                         d->pixels + (uint32_t)(dy + y) * d->pitch + (uint32_t)dx * bpp, row_bytes);
    }
    if (d == g_primary) present(d);
    return 0;
}
static uint32_t S_BltFast(CPU *c) {
    /* BltFast(this, x, y, src, srcRect, trans) → Blt с прямоугольником назначения. */
    Surface *d = THIS_HOST(Surface), *s = com_host(ARG(3));
    if (!s) return 0;
    uint32_t sr = ARG(4);
    int32_t dx = (int32_t)ARG(1), dy = (int32_t)ARG(2);
    int32_t sx = 0, sy = 0, w = (int32_t)s->w, h = (int32_t)s->h;
    if (sr) {
        int32_t l = (int32_t)MEM32(sr), t = (int32_t)MEM32(sr + 4);
        int32_t r = (int32_t)MEM32(sr + 8), b = (int32_t)MEM32(sr + 12);
        norm_rect(l, t, r, b, &sx, &sy, &w, &h);
    }
    clip_to_surface(s, &sx, &sy, &w, &h);
    clip_to_surface(d, &dx, &dy, &w, &h);
    if (w <= 0) return 0;
    uint32_t bpp = d->bpp / 8;
    uint32_t row_bytes = (uint32_t)w * bpp;
    for (int32_t y = 0; y < h; y++)
        copy_chunked(s->pixels + (uint32_t)(sy + y) * s->pitch + (uint32_t)sx * bpp,
                     d->pixels + (uint32_t)(dy + y) * d->pitch + (uint32_t)dx * bpp, row_bytes);
    if (d == g_primary) present(d);
    return 0;
}
static uint32_t S_GetDC(CPU *c) { WMEM32(ARG(1), 0x00010200u); return 0; }
static uint32_t S_IsLost(CPU *c) { (void)c; return 0; }

#define SURF_METHODS \
    {"QueryInterface", S_QI, 3}, {"AddRef", S_AddRef, 1}, {"Release", S_Release, 1}, \
    {"AddAttachedSurface", Ok, 2}, {"AddOverlayDirtyRect", Ok, 2}, {"Blt", S_Blt, 6}, {"BltBatch", Unsupported, 4}, \
    {"BltFast", S_BltFast, 6}, {"DeleteAttachedSurface", Ok, 3}, {"EnumAttachedSurfaces", Ok, 3}, \
    {"EnumOverlayZOrders", Ok, 4}, {"Flip", S_Flip, 3}, {"GetAttachedSurface", S_GetAttachedSurface, 3}, \
    {"GetBltStatus", Ok, 2}, {"GetCaps", S_GetCaps, 2}, {"GetClipper", Unsupported, 2}, {"GetColorKey", Unsupported, 3}, \
    {"GetDC", S_GetDC, 2}, {"GetFlipStatus", Ok, 2}, {"GetOverlayPosition", Unsupported, 3}, \
    {"GetPalette", S_GetPalette, 2}, {"GetPixelFormat", S_GetPixelFormat, 2}, {"GetSurfaceDesc", S_GetSurfaceDesc, 2}, \
    {"Initialize", Ok, 3}, {"IsLost", S_IsLost, 1}, {"Lock", S_Lock, 5}, {"ReleaseDC", Ok, 2}, {"Restore", Ok, 1}, \
    {"SetClipper", Ok, 2}, {"SetColorKey", Ok, 3}, {"SetOverlayPosition", Ok, 3}, {"SetPalette", S_SetPalette, 2}, \
    {"Unlock", S_Unlock, 2}, {"UpdateOverlay", Ok, 6}, {"UpdateOverlayDisplay", Ok, 2}, {"UpdateOverlayZOrder", Ok, 3}
static const Method m_s1[] = { SURF_METHODS };
static const Method m_s2[] = { SURF_METHODS, {"GetDDInterface", Unsupported, 2}, {"PageLock", Ok, 2}, {"PageUnlock", Ok, 2} };
static const Method m_s3[] = { SURF_METHODS, {"GetDDInterface", Unsupported, 2}, {"PageLock", Ok, 2}, {"PageUnlock", Ok, 2}, {"SetSurfaceDesc", Unsupported, 3} };

/* --- IDirectDraw / IDirectDraw2 --- */
static uint32_t DD_QI(CPU *c) {
    DDraw *d = THIS_HOST(DDraw);
    uint32_t iid = ARG(1), out = ARG(2);
    if (guid_eq(iid, 0x6c14db80u, 0xa733, 0x11ce, IID_DD)) { WMEM32(out, com_object(vt_dd1, d)); return 0; }
    if (guid_eq(iid, 0xb3a6f3e0u, 0x2b43, 0x11cf, IID_DD2)) { WMEM32(out, com_object(vt_dd2, d)); return 0; }
    WMEM32(out, 0);
    fprintf(stderr, "[ddraw] QI %08x -> E_NOINTERFACE\n", MEM32(iid));
    return 0x80004002u;
}
static uint32_t DD_SetCooperativeLevel(CPU *c) { (void)c; return 0; }
static uint32_t DD_SetDisplayMode(CPU *c) { DDraw *d = THIS_HOST(DDraw); d->w = ARG(1); d->h = ARG(2); d->bpp = ARG(3); return 0; }
static uint32_t DD_GetDisplayMode(CPU *c) {
    DDraw *d = THIS_HOST(DDraw);
    Surface tmp = { .w = d->w ? d->w : 640, .h = d->h ? d->h : 480, .bpp = d->bpp ? d->bpp : 8 };
    tmp.pitch = tmp.w * tmp.bpp / 8;
    fill_desc(ARG(1), &tmp, 0);
    return 0;
}
static uint32_t DD_CreateSurface(CPU *c) {
    DDraw *d = THIS_HOST(DDraw);
    uint32_t desc = ARG(1), out = ARG(2);
    uint32_t flags = MEM32(desc + 4), caps = MEM32(desc + 0x68);
    uint32_t bpp = (flags & 0x1000) ? MEM32(desc + 0x54) : (d->bpp ? d->bpp : 8);
    if (caps & 0x200) {                                    /* первичная */
        Surface *s = surface_new(d->w ? d->w : 640, d->h ? d->h : 480, d->bpp ? d->bpp : 8, caps);
        if ((flags & 0x20) && MEM32(desc + 0x14) >= 1) {
            s->back = surface_new(s->w, s->h, s->bpp, 0x4 | 0x10);
            s->back_obj = surface_obj(s->back, 1);
        }
        g_primary = s;
        d->primary = s;
        WMEM32(out, surface_obj(s, 1));
        return 0;
    }
    uint32_t w = MEM32(desc + 12), h = MEM32(desc + 8);
    WMEM32(out, surface_obj(surface_new(w, h, bpp, caps), 1));
    return 0;
}
static uint32_t DD_CreatePalette(CPU *c) {
    Palette *p = calloc(1, sizeof *p);
    uint32_t src = ARG(2);
    if (src) mem_read_block(src, p->rgbx, 256 * 4);
    WMEM32(ARG(3), com_object(vt_pal, p));
    return 0;
}
static uint32_t DD_CreateClipper(CPU *c) {
    Clipper *k = calloc(1, sizeof *k);
    WMEM32(ARG(2), com_object(vt_clip, k));
    return 0;
}
static uint32_t DD_GetCaps(CPU *c) {
    uint32_t caps[2] = {ARG(1), ARG(2)};
    for (int i = 0; i < 2; i++) {
        uint32_t p = caps[i];
        if (!p) continue;
        uint32_t size = MEM32(p) ? MEM32(p) : 0x17c;
        mem_fill(p, 0, size);
        WMEM32(p, size);
        WMEM32(p + 4, 0x40u | 0x04000000u | 0x02000000u);
        WMEM32(p + 0x18, 4);
        WMEM32(p + 0x3c, 8u << 20);
        WMEM32(p + 0x40, 8u << 20);
    }
    return 0;
}
static uint32_t DD_EnumDisplayModes(CPU *c) {
    uint32_t ctx = ARG(3), cb = ARG(4);
    static const uint32_t bpps[] = {8, 16};
    for (int i = 0; i < 2; i++) {
        Surface tmp = { .w = 640, .h = 480, .bpp = bpps[i], .pitch = 640 * bpps[i] / 8 };
        uint32_t d = hostobj_alloc(0x6c);
        WMEM32(d, 0x6c);
        fill_desc(d, &tmp, 0);
        uint32_t args[2] = {d, ctx};
        if (guest_call(c, cb, 2, args, 0) == 0) break;     /* DDENUMRET_CANCEL */
    }
    return 0;
}
static uint32_t DD_WaitForVerticalBlank(CPU *c) { (void)c; return 0; }
static uint32_t DD_GetAvailableVidMem(CPU *c) { if (ARG(2)) WMEM32(ARG(2), 8u << 20); if (ARG(3)) WMEM32(ARG(3), 8u << 20); return 0; }

#define DD_METHODS(SDM_ARGS) \
    {"QueryInterface", DD_QI, 3}, {"AddRef", DD_AddRef, 1}, {"Release", DD_Release, 1}, \
    {"Compact", Ok, 1}, {"CreateClipper", DD_CreateClipper, 4}, {"CreatePalette", DD_CreatePalette, 5}, \
    {"CreateSurface", DD_CreateSurface, 4}, {"DuplicateSurface", Unsupported, 3}, {"EnumDisplayModes", DD_EnumDisplayModes, 5}, \
    {"EnumSurfaces", Unsupported, 5}, {"FlipToGDISurface", Ok, 1}, {"GetCaps", DD_GetCaps, 3}, \
    {"GetDisplayMode", DD_GetDisplayMode, 2}, {"GetFourCCCodes", Unsupported, 3}, {"GetGDISurface", Unsupported, 2}, \
    {"GetMonitorFrequency", Unsupported, 2}, {"GetScanLine", Unsupported, 2}, {"GetVerticalBlankStatus", Ok, 2}, \
    {"Initialize", Ok, 2}, {"RestoreDisplayMode", Ok, 1}, {"SetCooperativeLevel", DD_SetCooperativeLevel, 3}, \
    {"SetDisplayMode", DD_SetDisplayMode, SDM_ARGS}, {"WaitForVerticalBlank", DD_WaitForVerticalBlank, 3}
static const Method m_dd1[] = { DD_METHODS(4) };
static const Method m_dd2[] = { DD_METHODS(6), {"GetAvailableVidMem", DD_GetAvailableVidMem, 4} };

static void init_vtables(void) {
    if (vt_dd1) return;
    vt_dd1 = com_vtable("IDirectDraw", m_dd1, sizeof m_dd1 / sizeof m_dd1[0]);
    vt_dd2 = com_vtable("IDirectDraw2", m_dd2, sizeof m_dd2 / sizeof m_dd2[0]);
    vt_s1 = com_vtable("IDirectDrawSurface", m_s1, sizeof m_s1 / sizeof m_s1[0]);
    vt_s2 = com_vtable("IDirectDrawSurface2", m_s2, sizeof m_s2 / sizeof m_s2[0]);
    vt_s3 = com_vtable("IDirectDrawSurface3", m_s3, sizeof m_s3 / sizeof m_s3[0]);
    vt_pal = com_vtable("IDirectDrawPalette", m_pal, sizeof m_pal / sizeof m_pal[0]);
    vt_clip = com_vtable("IDirectDrawClipper", m_clip, sizeof m_clip / sizeof m_clip[0]);
}

uint32_t ddraw_create(int version) {
    init_vtables();
    DDraw *d = calloc(1, sizeof *d);
    d->version = version;
    return com_object(version == 2 ? vt_dd2 : vt_dd1, d);
}

static uint32_t DirectDrawCreate_(CPU *c) { WMEM32(ARG(1), ddraw_create(1)); return 0; }
static uint32_t DirectDrawEnumerateA_(CPU *c) {
    uint32_t args[4] = {0, hostobj_strdup("Primary Display Driver"), hostobj_strdup("display"), ARG(1)};
    guest_call(c, ARG(0), 4, args, 0);
    return 0;
}
static const ImportDef defs[] = {
    {"DDRAW.dll", "DirectDrawCreate", DirectDrawCreate_, 3, STDCALL},
    {"DDRAW.dll", "DirectDrawEnumerateA", DirectDrawEnumerateA_, 2, STDCALL},
};
void ddraw_register(void) { init_vtables(); imports_register(defs, 2); }