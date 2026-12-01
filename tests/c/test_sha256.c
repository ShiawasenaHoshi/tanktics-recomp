#include <stdio.h>
#include <string.h>
#include "sha256.h"
#include "test.h"

int main(void) {
    unsigned char dg[32];
    sha256("abc", 3, dg);
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", dg[i]);
    hex[64] = 0;
    CHECK(strcmp(hex, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad") == 0);
    TEST_MAIN_END;
}