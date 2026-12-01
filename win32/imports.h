#pragma once
#include <stdint.h>
#include "cpu_regs.h"
#include "mem.h"
typedef uint32_t (*HostFn)(CPU *c);
enum { STDCALL = 0, CDECL_ = 1 };
typedef struct { const char *dll; const char *name; HostFn fn; uint8_t nargs; uint8_t conv; } ImportDef;
#define ARG(n) MEM32(c->ESP + 4u + 4u * (uint32_t)(n))
const ImportDef *import_find(const char *dll, const char *name);
void imports_register(const ImportDef *defs, unsigned count);
extern const char *g_game_dir, *g_cd_dir;