#include <math.h>
#include <string.h>
#include "recomp.h"
#include "test.h"

static void test_mem_little_endian(void) {
    WMEM32(0x00400000, 0x11223344);
    CHECK_EQ(MEM8(0x00400000), 0x44);
    CHECK_EQ(MEM16(0x00400002), 0x1122);
    WMEM16(0x00400001, 0xaabb);
    CHECK_EQ(MEM32(0x00400000), 0x11aabb44);
    WMEM64(0x10000003, 0x0102030405060708ull);           /* невыровненно */
    CHECK_EQ(MEM64(0x10000003), 0x0102030405060708ull);
}

static void test_blocks_and_strings(void) {
    mem_write_block(0x10000100, "hello", 6);
    CHECK_EQ(mem_strlen(0x10000100), 5);
    char buf[6];
    mem_read_block(0x10000100, buf, 6);
    CHECK(strcmp(buf, "hello") == 0);
    uint32_t s = hostobj_strdup("abc");
    CHECK(s >= 0x40000000u && s < 0x50000000u);
    CHECK_EQ(MEM8(s + 1), 'b');
}

static void test_f80_roundtrip(void) {
    f80_store(0x10000200, 3.25);
    CHECK_EQ(MEM16(0x10000208), 0x4000);                  /* знак 0, порядок 16384 */
    CHECK(f80_load(0x10000200) == 3.25);
    f80_store(0x10000210, -0.0);
    CHECK(signbit(f80_load(0x10000210)));
}

static void test_x87_round_modes(void) {
    CPU c; memset(&c, 0, sizeof c);
    c.FPUControlWord = 0x037f;                            /* RC=00 nearest */
    CHECK(x87_round(&c, 2.5) == 2.0 && x87_round(&c, 3.5) == 4.0);
    c.FPUControlWord = 0x077f;                            /* RC=01 down */
    CHECK(x87_round(&c, -1.5) == -2.0);
    c.FPUControlWord = 0x0b7f;                            /* RC=10 up */
    CHECK(x87_round(&c, 1.1) == 2.0);
    c.FPUControlWord = 0x0f7f;                            /* RC=11 chop */
    CHECK(x87_round(&c, -1.9) == -1.0);
    CHECK_EQ((uint32_t)ftrunc_i32(1e20), 0x80000000u);   /* «неопределённое целое» */
}

static void test_flag_helpers(void) {
    CHECK_EQ(op_scarry32(0x7fffffff, 1), 1);
    CHECK_EQ(op_scarry32(1, 1), 0);
    CHECK_EQ(op_sborrow32(0x80000000, 1), 1);
    CHECK_EQ(op_shl32(1, 32), 0);
    CHECK_EQ(op_sar32(0x80000000, 40), 0xffffffff);
    CHECK_EQ(op_shr8(0x80, 7), 1);
}

int main(void) {
    CHECK(mem_init() == 0);
    test_mem_little_endian();
    test_blocks_and_strings();
    test_f80_roundtrip();
    test_x87_round_modes();
    test_flag_helpers();
    TEST_MAIN_END;
}