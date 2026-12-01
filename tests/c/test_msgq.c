#include <unistd.h>
#include "recomp.h"
#include "dispatch.h"
#include "imports.h"
#include "msgq.h"
#include "test.h"

static int timer_hits;

static uint32_t timer_cb(CPU *c) {
    (void)c;
    timer_hits++;
    return 0;
}

int main(void) {
    CHECK(mem_init() == 0);
    msgq_post(0x10100, 0x200, 0, (10u << 16) | 20u);
    CHECK(msgq_peek(0x10000000, 0) == 1);
    CHECK_EQ(MEM32(0x10000004), 0x200);
    CHECK(msgq_peek(0x10000000, 1) == 1);
    CHECK(msgq_peek(0x10000000, 1) == 0);

    static CPU cpu;
    cpu.ESP = 0x001ffff0;
    timer_hits = 0;
    uint32_t cb = thunk_new("cb", timer_cb, 5, STDCALL);
    timer_add(1, cb, 0, 1);
    usleep(5000);
    timers_run(&cpu);
    CHECK(timer_hits > 0);
    CHECK_EQ(cpu.ESP, 0x001ffff0u);
    TEST_MAIN_END;
}