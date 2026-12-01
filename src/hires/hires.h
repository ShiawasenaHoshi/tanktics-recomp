#pragma once
#include <stdint.h>
#include "recomp.h"

typedef enum { HIRES_OFF = 0, HIRES_BIGBUF = 1, HIRES_X2 = 2, HIRES_WIDE = 3 } HiresMode;

typedef struct {
    HiresMode mode;
    int scale;            /* 1 или 2: множитель мировых пикселей */
    int buf_w, buf_h;     /* 736×552 или 1472×1104 */
    uint32_t buf_bytes;   /* buf_w*buf_h */
    uint32_t anchor;      /* смещение якоря плиток: 36*scale*buf_w + 48*scale */
    int win_x, win_y;     /* источник окна в буфере: (216,44)*scale */
    int win_w, win_h;     /* 464*scale */
    int ext_w, ext_h;     /* логический размер обзора в полях +0x1c/+0x1e: 736×552 (OFF, BIGBUF) или 1472×1104 (X2) */
    int out_w;            /* ширина выходного кадра: 640, в HIRES_WIDE — W */
} HiresGeom;

void hires_geom(HiresMode mode, HiresGeom *g);
extern HiresGeom g_hires;              /* заполняется hires_set_mode */
void hires_set_mode(HiresMode mode);
int  hires_wide_clamp(int w);                 /* вверх до кратного 8, в [640, 1120] */
int  hires_wide_width(int win_w, int win_h);  /* W по пропорциям окна */
void hires_geom_wide(int out_w, HiresGeom *g);
void hires_set_wide(int out_w);
int  hires_parse_arg(const char *arg); /* 1 — флаг распознан */
void hires_buf_install(void);          /* буфер 1472×1104: alloc/clear/fill, таблица строк 3D */
void hires_blit_install(void);         /* якорь, копирование окна/миникарты, шаг поверхности */
void hires_scroll_install(void);       /* прокрутка мира, DAT_00626398, 0x43e8b0 */
void hires_terrain_install(void);      /* земля: 0x4bd500 по картам форм */
int hires_scroll_row_table_check(void); /* 0=ok; иначе индекс строки (0 → −1) */
void hires_sprites_install(void);      /* шаг строки для 5 писателей спрайтов/теней (sprites.c) */
/* Runs fn as one of those writers runs: view+0x1c = buf_w for the call (sprites.c; tests use it). */
void hires_sprites_with_pitch(CPU *c, void (*fn)(CPU *));
void hires_wide_install(void);         /* вид битвы шире: поля вида, область окна (wide.c) */
typedef struct { int active; int x, y, w, h; int rf; } HiresWin;  /* active: битва; окно на экране; rf: ширина правой рамки */
/* scr: экран 640x480 8 бит. world: окно w x h, шаг w. out: out_w x 480. */
void hires_compose(const uint8_t *scr, int scr_pitch, const HiresWin *win,
                   const uint8_t *world, int out_w, uint8_t *out);
void hires_snapshot_window(void);      /* снимок окна мира при копировании в экран */
void hires_present_install(void);      /* хук ddraw: кадр W×480 (compose.c) */
void hires_install(CPU *c);            /* регистрирует замены, если mode != OFF */
uint32_t hires_view(void);             /* MEM32(0x66ae88) — адрес структуры вида */