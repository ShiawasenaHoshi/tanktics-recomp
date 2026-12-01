#include "userops.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

void uo_LOCK(CPU *c) { (void)c; }
void uo_UNLOCK(CPU *c) { (void)c; }
uint32_t uo_segment(CPU *c, uint16_t seg, uint32_t off) { (void)c; (void)seg; return off; }

void uo_cpuid(CPU *c, uint32_t leaf) {
    /* Pentium II: GenuineIntel, family 6. */
    if (leaf == 0) { c->EAX = 1; c->EBX = 0x756e6547; c->EDX = 0x49656e69; c->ECX = 0x6c65746e; }
    else { c->EAX = 0x652; c->EBX = 0; c->ECX = 0; c->EDX = 0x0000a9ff; }
}

uint64_t uo_rdtsc(CPU *c) {
    (void)c;
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 300000000ull + (uint64_t)ts.tv_nsec * 3 / 10;
}

void uo_out(CPU *c, uint32_t port, uint32_t value) {
    (void)c;
    (void)port;
    (void)value;
    fprintf(stderr, "fatal: OUT instruction in guest\n");
    abort();
}

uint32_t uo_swi(CPU *c, uint32_t vector) {
    (void)c;
    fprintf(stderr, "fatal: software interrupt %u in guest\n", vector);
    abort();
}