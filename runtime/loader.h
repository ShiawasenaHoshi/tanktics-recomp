#pragma once
#include <stdint.h>
#include "cpu_regs.h"
int loader_load(CPU *c, const char *exe_path);
uint32_t loader_entry(void);
uint32_t loader_find_resource_string(uint32_t id, char *buf, uint32_t max);