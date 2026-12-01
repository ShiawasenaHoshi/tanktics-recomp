#include <stddef.h>
#include "handles.h"
static struct { int kind; void *obj; } tab[1024];

uint32_t handle_new(int kind, void *obj) {
    for (unsigned i = 1; i < 1024; i++)
        if (!tab[i].kind) { tab[i].kind = kind; tab[i].obj = obj; return 0x100u + 4u * i; }
    return 0;
}
static int idx(uint32_t h) { return (h >= 0x104u && h < 0x100u + 4096u && !(h & 3)) ? (int)((h - 0x100u) / 4u) : -1; }
void *handle_get(uint32_t h, int kind) { int i = idx(h); return (i > 0 && tab[i].kind == kind) ? tab[i].obj : NULL; }
int handle_kind(uint32_t h) { int i = idx(h); return i > 0 ? tab[i].kind : 0; }
void handle_close(uint32_t h) { int i = idx(h); if (i > 0) { tab[i].kind = 0; tab[i].obj = NULL; } }