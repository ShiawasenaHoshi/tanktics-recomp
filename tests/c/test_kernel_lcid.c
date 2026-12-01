#include "recomp.h"
#include "imports.h"
#include "test.h"

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001ffff0;
    void kernel32_register(void);
    kernel32_register();
    uint32_t ver = 0x10004000;
    mem_fill(ver, 0, 156);
    WMEM32(ver, 156);
    c.ESP = 0x001ffff0;
    WMEM32(c.ESP + 4, ver);
    const ImportDef *gve = import_find("KERNEL32.dll", "GetVersionExA");
    CHECK(gve != NULL);
    CHECK_EQ(gve->fn(&c), 1u);
    CHECK_EQ(MEM32(ver + 12), 0x040A08AEu);
    const ImportDef *lcid = import_find("KERNEL32.dll", "GetUserDefaultLCID");
    CHECK(lcid != NULL);
    CHECK_EQ(lcid->fn(&c), 0x0409u);
    TEST_MAIN_END;
}