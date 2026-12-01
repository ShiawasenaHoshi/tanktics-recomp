#include "recomp.h"
#include "imports.h"
#include "test.h"

const char *g_game_dir = ".", *g_cd_dir = ".";
extern uint32_t k32_last_error;
void files_register(void);

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001fffc0;
    files_register();
    uint32_t written = 0x10001000;
    WMEM32(written, 0xdeadbeef);
    c.ESP = 0x001fffc0;
    WMEM32(c.ESP + 4, 0xffffffffu);
    WMEM32(c.ESP + 8, 0x10002000u);
    WMEM32(c.ESP + 12, 8u);
    WMEM32(c.ESP + 16, written);
    const ImportDef *imp = import_find("KERNEL32.dll", "WriteFile");
    CHECK(imp != NULL);
    CHECK_EQ(imp->fn(&c), 0u);
    CHECK_EQ(k32_last_error, 6u);
    CHECK_EQ(MEM32(written), 0u);
    TEST_MAIN_END;
}