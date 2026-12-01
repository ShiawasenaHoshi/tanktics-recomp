#include <stdlib.h>
#include "recomp.h"

int g_check_returns = 0;
int g_trace_calls = 0;

void diag_enter(uint32_t fn) { (void)fn; }
void diag_leave(void) {}
void diag_ret_mismatch(CPU *c, uint32_t g, uint32_t e) { (void)c; (void)g; (void)e; }
void diag_note_import(const char *name) { (void)name; }
void fatal(CPU *c, const char *fmt, ...) { (void)c; (void)fmt; abort(); }

int snip_mem_init(void) { return mem_init(); }
uint8_t *snip_mem_base(void) { return mem_base; }
CPU *snip_cpu_new(void) { return calloc(1, sizeof(CPU)); }