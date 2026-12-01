#include <stdint.h>
#include "recomp.h"
#include "imports.h"
#include "platform.h"
#include "test.h"

void user32_register(void);

static uint32_t key_state(uint32_t vk) {
    static CPU c;
    c.ESP = 0x001ffff0;
    WMEM32(c.ESP + 4, vk);
    const ImportDef *imp = import_find("USER32.dll", "GetKeyState");
    CHECK(imp != NULL);
    return imp->fn(&c);
}

static int8_t key_byte(uint32_t vk) {
    return (int8_t)(int16_t)(uint16_t)key_state(vk);
}

int main(void) {
    CHECK(mem_init() == 0);
    user32_register();
    plat_test_set_mouse(0);
    CHECK_EQ(key_byte(0x01), 0);
    CHECK_EQ(key_byte(0x02), 0);
    plat_test_set_mouse(1);
    CHECK(key_byte(0x01) < 0);
    CHECK_EQ((uint8_t)key_byte(0x01), 0x80u);
    CHECK_EQ(key_byte(0x02), 0);
    plat_test_set_mouse(3);
    CHECK_EQ((uint8_t)key_byte(0x01), 0x80u);
    CHECK_EQ((uint8_t)key_byte(0x02), 0x80u);
    plat_test_set_mouse(2);
    CHECK_EQ((uint8_t)key_byte(0x02), 0x80u);
    CHECK_EQ(key_byte(0x01), 0);
    plat_test_set_mouse(0);
    CHECK_EQ(key_byte(0x02), 0);
    plat_test_set_vk(0x11, 1);
    CHECK_EQ((uint8_t)key_byte(0x11), 0x80u);
    plat_test_set_vk(0x11, 0);
    CHECK_EQ(key_byte(0x11), 0);
    plat_test_set_vk(0x43, 1);
    CHECK_EQ((uint8_t)key_byte(0x43), 0x80u);
    plat_test_set_vk(0x43, 0);
    CHECK_EQ(key_byte(0x41), 0);
    TEST_MAIN_END;
}