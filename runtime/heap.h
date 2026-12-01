#pragma once
#include <stdint.h>
uint32_t heap_alloc(uint32_t size, int zero);
void heap_free(uint32_t a);
uint32_t heap_size(uint32_t a);
uint32_t heap_realloc(uint32_t a, uint32_t size, int zero);
uint32_t vm_alloc(uint32_t size);
int vm_release(uint32_t addr);
int vm_range_valid(uint32_t a, uint32_t n);