#pragma once
#include <stdint.h>
#include "cpu_regs.h"
#define GUEST_HWND 0x00010100u
void msgq_post(uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp);
int msgq_peek(uint32_t msg_guest, int remove);
int msgq_empty(void);
uint32_t timer_add(uint32_t delay, uint32_t cb, uint32_t user, int periodic);
void timer_kill(uint32_t id);
void timers_run(CPU *c);
uint32_t timers_next_due_ms(void);