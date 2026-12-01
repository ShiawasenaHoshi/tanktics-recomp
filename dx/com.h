#pragma once
#include "recomp.h"
#include "imports.h"
typedef struct { const char *name; HostFn fn; uint8_t nargs; } Method;
uint32_t com_vtable(const char *iface, const Method *m, unsigned n);
uint32_t com_object(uint32_t vtbl, void *host);
void com_object_free(uint32_t obj);
void *com_host(uint32_t obj);
typedef void (*ComHostDtor)(void *host);
uint32_t com_iface_addref(uint32_t guest_obj);
uint32_t com_iface_release(uint32_t guest_obj, ComHostDtor free_host);
typedef void (*ComHostDtor)(void *host);
uint32_t com_iface_addref(uint32_t guest_obj);
uint32_t com_iface_release(uint32_t guest_obj, ComHostDtor free_host);
int guid_eq(uint32_t g, uint32_t d1, uint16_t d2, uint16_t d3, const uint8_t d4[8]);
uint32_t com_create_instance(CPU *c, uint32_t clsid, uint32_t iid, uint32_t out);
#define THIS_HOST(T) ((T *)com_host(ARG(0)))