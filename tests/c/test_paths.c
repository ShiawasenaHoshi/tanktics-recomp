#include <string.h>
#include "paths.h"
#include "test.h"

const char *g_game_dir, *g_cd_dir;

int main(int argc, char **argv) {
    if (argc < 3) return 77;
    g_game_dir = argv[1];
    g_cd_dir = argv[2];
    char h[1024];
    CHECK(path_guest_to_host("data\\tankdata.bin", h, sizeof h) == 0);
    CHECK(strstr(h, "/data/tankdata.bin") != NULL);
    CHECK(path_guest_to_host("D:\\tanktics.ico", h, sizeof h) == 0);
    CHECK(strstr(h, "TANKTICS.ICO") != NULL);
    CHECK(path_guest_to_host("C:\\TANKTICS\\DATA\\TANKDATA.BIN", h, sizeof h) == 0);
    CHECK(strstr(h, "/data/tankdata.bin") != NULL);
    path_set_cwd("C:\\TANKTICS\\");
    CHECK(path_guest_to_host("..\\data\\tankdata.bin", h, sizeof h) == 0);
    CHECK(strstr(h, "/data/tankdata.bin") != NULL);
    TEST_MAIN_END;
}