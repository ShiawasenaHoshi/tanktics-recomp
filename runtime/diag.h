#pragma once
#include <stdint.h>
#include "cpu_regs.h"

extern int g_check_returns;
extern int g_trace_calls;
typedef void (*diag_fatal_hook_fn)(const char *msg);
void diag_set_fatal_hook(diag_fatal_hook_fn fn);
void fatal(CPU *c, const char *fmt, ...) __attribute__((noreturn, format(printf, 2, 3)));
void diag_ret_mismatch(CPU *c, uint32_t got, uint32_t expected);
void diag_enter(uint32_t fn);
void diag_leave(void);
void diag_install_signal_handlers(CPU *c);
void diag_note_import(const char *name);

#define RET_CHECK(c, got, expected) do { if (g_check_returns && (uint32_t)(got) != (uint32_t)(expected)) diag_ret_mismatch((c), (got), (expected)); } while (0)
#define FN_ENTER(a) diag_enter(a)
#define FN_LEAVE() diag_leave()