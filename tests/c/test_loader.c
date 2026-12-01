#include <string.h>
#include "recomp.h"
#include "loader.h"
#include "imports.h"
#include "test.h"

const char *g_game_dir = "", *g_cd_dir = "";
static uint32_t fake_GetVersion(CPU *c) { (void)c; return 0xC0000A04u; }
static const ImportDef defs[] = { {"KERNEL32.dll", "GetVersion", fake_GetVersion, 0, STDCALL} };

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: test_loader tankEngl.exe\n"); return 77; }
    imports_register(defs, 1);
    static CPU c;
    CHECK(mem_init() == 0);
    CHECK(loader_load(&c, argv[1]) == 0);
    CHECK_EQ(MEM16(0x400000), 0x5a4d);                     /* 'MZ' */
    CHECK_EQ(c.FS_OFFSET, 0x10000);
    CHECK_EQ(MEM32(0x10000 + 0x18), 0x10000);              /* TEB.Self */
    CHECK_EQ(MEM32(0x10000 + 0x00), 0xffffffff);           /* ExceptionList */
    CHECK_EQ(c.ESP, 0x001ffff0);
    CHECK_EQ(loader_entry(), 0x44ac70);
    uint32_t t = thunk_for_import("kernel32.dll", "GetVersion");
    CHECK(t >= 0xf0000010u);
    /* Вызов трамплина как из гостя: положить адрес возврата и выполнить. */
    c.ESP -= 4; WMEM32(c.ESP, 0x12345678);
    dispatch(&c, t);
    CHECK_EQ(c.EAX, 0xC0000A04u);
    CHECK_EQ(c.ESP, 0x001ffff0);
    TEST_MAIN_END;
}