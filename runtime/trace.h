#pragma once
#include <stdint.h>

void trace_imports_set_from_frame(uint32_t from_frame);
void trace_imports_set_skip_list(const char *skip_csv);
int trace_imports_active(void);
int trace_imports_skip(const char *label);
extern int g_trace_imports;