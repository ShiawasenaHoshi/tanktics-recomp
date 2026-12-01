#include "recomp.h"
#include "test.h"

int main(void) {
    CPU c;
    memset(&c, 0, sizeof c);
    CHECK(mem_init() == 0);
    CHECK_EQ(op_sdiv32(&c, (uint32_t)(int32_t)-7, 2u), (uint32_t)(int32_t)-3);
    CHECK_EQ(op_srem32(&c, (uint32_t)(int32_t)-7, 2u), (uint32_t)(int32_t)-1);
    CHECK_EQ(op_sdiv16(&c, (uint16_t)(int16_t)-7, 2u), (uint16_t)(int16_t)-3);
    CHECK_EQ(op_srem8(&c, (uint8_t)(int8_t)-7, 2u), (uint8_t)(int8_t)-1);
    TEST_MAIN_END;
}