#pragma once
#include <stdint.h>
enum { H_FILE = 1, H_HEAP, H_MUTEX, H_EVENT, H_MODULE, H_FIND };
uint32_t handle_new(int kind, void *obj);
void *handle_get(uint32_t h, int kind);
int handle_kind(uint32_t h);
void handle_close(uint32_t h);