#include <string.h>
#include "recomp.h"
#include "test.h"

int main(void) {
    CPU c;
    memset(&c, 0, sizeof c);
    uo_cpuid(&c, 1);
    CHECK_EQ((c.EDX >> 23) & 1, 0);
    TEST_MAIN_END;
}