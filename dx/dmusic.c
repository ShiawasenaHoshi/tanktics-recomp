#include <stdlib.h>
#include "com.h"
typedef struct DMusic { char _; } DMusic;
static uint32_t vt;
static void free_dmusic(void *p) { free(p); }
static uint32_t QI(CPU *c) { WMEM32(ARG(2), ARG(0)); com_iface_addref(ARG(0)); return 0; }
static uint32_t AddRef(CPU *c) { return com_iface_addref(ARG(0)); }
static uint32_t Release(CPU *c) { return com_iface_release(ARG(0), free_dmusic); }
static const Method m[] = { {"QueryInterface", QI, 3}, {"AddRef", AddRef, 1}, {"Release", Release, 1} };
uint32_t dmusic_create(void) {
    if (!vt) vt = com_vtable("IDirectMusic", m, 3);
    DMusic *d = calloc(1, sizeof *d);
    return com_object(vt, d);
}