#pragma once
#include <stdint.h>
#include "cpu_regs.h"

#define GUEST_RETURN 0xf0000000u
typedef void (*GuestFnPtr)(CPU *c);
typedef struct { uint32_t addr; GuestFnPtr fn; } GuestFn;
extern const GuestFn g_guest_fns[];
extern const unsigned g_guest_fn_count;

#include "imports.h"
uint32_t thunk_new(const char *label, HostFn fn, uint8_t nargs, uint8_t conv);
uint32_t thunk_for_import(const char *dll, const char *name);
void override_add(uint32_t addr, GuestFnPtr fn);
void dispatch(CPU *c, uint32_t addr);
uint32_t guest_call(CPU *c, uint32_t fn, int argc, const uint32_t *args, int cdecl);