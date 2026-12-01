#include "recomp.h"
#include "imports.h"
#include "test.h"

static uint32_t is_bad_read(uint32_t p, uint32_t n) {
    static CPU c;
    c.ESP = 0x001ffff0;
    WMEM32(c.ESP + 4, p);
    WMEM32(c.ESP + 8, n);
    const ImportDef *imp = import_find("KERNEL32.dll", "IsBadReadPtr");
    return imp ? imp->fn(&c) : 2;
}

int main(void) {
    CHECK(mem_init() == 0);
    CHECK(mem_range_valid(0, 0));
    CHECK(!mem_range_valid(0, 1));
    CHECK(mem_range_valid(0x10000, 0x2000));
    CHECK(mem_range_valid(0x400000, 0x1000));
    CHECK(!mem_range_valid(0x300000, 0x1000));
    CHECK(!mem_range_valid(0x006fa000u - 1, 2));
    void kernel32_register(void);
    kernel32_register();
    CHECK_EQ(is_bad_read(0x00401000, 4), 0);
    CHECK_EQ(is_bad_read(0, 4), 1);
    CHECK_EQ(is_bad_read(0x300000, 4), 1);
    TEST_MAIN_END;
}