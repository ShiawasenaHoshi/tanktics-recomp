#pragma once
#include <stdint.h>
#include "cpu_regs.h"
void uo_LOCK(CPU *c);
void uo_UNLOCK(CPU *c);
uint32_t uo_segment(CPU *c, uint16_t seg, uint32_t off);
void uo_cpuid(CPU *c, uint32_t leaf);
uint64_t uo_rdtsc(CPU *c);
void uo_out(CPU *c, uint32_t port, uint32_t value);
uint32_t uo_swi(CPU *c, uint32_t vector);