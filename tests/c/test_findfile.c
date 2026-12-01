#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "recomp.h"
#include "imports.h"
#include "test.h"

const char *g_game_dir, *g_cd_dir;
void files_register(void);

int main(int argc, char **argv) {
    if (argc < 2) {
        fprintf(stderr, "usage: test_findfile <game_dir>\n");
        return 1;
    }
    g_game_dir = argv[1];
    g_cd_dir = argv[1];
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001ffff0;
    files_register();

    char hp[1024];
    snprintf(hp, sizeof hp, "%s/fr_zero_test.dat", g_game_dir);
    FILE *f = fopen(hp, "w");
    CHECK(f != NULL);
    fputs("z", f);
    fclose(f);

    uint32_t fd = 0x10003000;
    mem_fill(fd, 0xab, 318);
    uint32_t pat = hostobj_strdup("C:\\TANKTICS\\fr_zero_test.dat");
    c.ESP = 0x001ffff0;
    WMEM32(c.ESP + 4, pat);
    WMEM32(c.ESP + 8, fd);
    const ImportDef *ff = import_find("KERNEL32.dll", "FindFirstFileA");
    CHECK(ff != NULL);
    uint32_t h = ff->fn(&c);
    CHECK(h != 0xffffffffu);
    CHECK_EQ(MEM8(fd + 36), 0);
    CHECK_EQ(MEM8(fd + 200), 0);
    unlink(hp);
    TEST_MAIN_END;
}