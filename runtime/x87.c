#include "x87.h"
#include <fenv.h>
#include <stdio.h>
#include <stdlib.h>
#include "mem.h"

void fatal_div0(CPU *c) {
    (void)c;
    fprintf(stderr, "fatal: integer division by zero in guest\n");
    abort();
}

double f80_load(uint32_t a) {
    uint64_t mant = MEM64(a);
    uint16_t se = MEM16(a + 8);
    int sign = se >> 15, exp = se & 0x7fff;
    double v;
    if (exp == 0 && mant == 0) v = 0.0;
    else if (exp == 0x7fff) v = (mant << 1) ? NAN : INFINITY;
    else v = ldexp((double)mant, exp - 16383 - 63);
    return sign ? -v : v;
}

void f80_store(uint32_t a, double v) {
    uint16_t se = signbit(v) ? 0x8000 : 0;
    uint64_t mant = 0;
    if (isnan(v)) { se |= 0x7fff; mant = 0xc000000000000000ull; }
    else if (isinf(v)) { se |= 0x7fff; mant = 0x8000000000000000ull; }
    else if (v != 0.0) {
        int e;
        double m = frexp(fabs(v), &e);            /* m в [0.5, 1) */
        mant = (uint64_t)ldexp(m, 64);
        se |= (uint16_t)(e - 1 + 16383);
    }
    WMEM64(a, mant);
    WMEM16(a + 8, se);
}

double x87_round(CPU *c, double v) {
    switch ((c->FPUControlWord >> 10) & 3) {
    case 0: return nearbyint(v);                 /* режим хоста по умолчанию — к ближайшему чётному */
    case 1: return floor(v);
    case 2: return ceil(v);
    default: return trunc(v);
    }
}

int64_t ftrunc_i64(double v) { return (isnan(v) || v >= 9223372036854775808.0 || v < -9223372036854775808.0) ? INT64_MIN : (int64_t)v; }
int32_t ftrunc_i32(double v) { return (isnan(v) || v >= 2147483648.0 || v < -2147483648.0) ? INT32_MIN : (int32_t)v; }
int16_t ftrunc_i16(double v) { return (isnan(v) || v >= 32768.0 || v < -32768.0) ? INT16_MIN : (int16_t)v; }