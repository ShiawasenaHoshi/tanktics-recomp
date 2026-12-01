#pragma once
#include <math.h>
#include <stdint.h>
#include <string.h>
#include "cpu_regs.h"

static inline float f32b(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }
static inline uint32_t b32f(float f) { uint32_t b; memcpy(&b, &f, 4); return b; }
static inline double f64b(uint64_t b) { double f; memcpy(&f, &b, 8); return f; }
static inline uint64_t b64f(double f) { uint64_t b; memcpy(&b, &f, 8); return b; }

double f80_load(uint32_t a);
void f80_store(uint32_t a, double v);
double x87_round(CPU *c, double v);
int64_t ftrunc_i64(double v);
int32_t ftrunc_i32(double v);
int16_t ftrunc_i16(double v);
void fatal_div0(CPU *c);

#define DEF_FLAGS(N, U, S) \
    static inline uint8_t op_scarry##N(U a, U b) { U r = (U)(a + b); return (uint8_t)((((a ^ r) & (b ^ r)) >> (N - 1)) & 1); } \
    static inline uint8_t op_sborrow##N(U a, U b) { U r = (U)(a - b); return (uint8_t)((((a ^ b) & (a ^ r)) >> (N - 1)) & 1); } \
    static inline U op_shl##N(U a, uint64_t s) { return s >= N ? 0 : (U)(a << s); } \
    static inline U op_shr##N(U a, uint64_t s) { return s >= N ? 0 : (U)(a >> s); } \
    static inline U op_sar##N(U a, uint64_t s) { return (U)((S)a >> (s >= N ? N - 1 : s)); } \
    static inline U op_div##N(CPU *c, U a, U b) { if (!b) fatal_div0(c); return (U)(a / b); } \
    static inline U op_rem##N(CPU *c, U a, U b) { if (!b) fatal_div0(c); return (U)(a % b); } \
    static inline U op_sdiv##N(CPU *c, U a, U b) { \
        if (!b || (b == (U)(S)(-1) && a == (U)(1ULL << (sizeof(U) * 8 - 1)))) fatal_div0(c); \
        return (U)((S)a / (S)b); } \
    static inline U op_srem##N(CPU *c, U a, U b) { \
        if (!b || (b == (U)(S)(-1) && a == (U)(1ULL << (sizeof(U) * 8 - 1)))) fatal_div0(c); \
        return (U)((S)a % (S)b); }
DEF_FLAGS(8, uint8_t, int8_t)
DEF_FLAGS(16, uint16_t, int16_t)
DEF_FLAGS(32, uint32_t, int32_t)
DEF_FLAGS(64, uint64_t, int64_t)
#undef DEF_FLAGS

static inline uint64_t op_lzcount(uint64_t v, int bits) {
    int n = 0;
    for (int i = bits - 1; i >= 0 && !((v >> i) & 1); i--) n++;
    return (uint64_t)n;
}