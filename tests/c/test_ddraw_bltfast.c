#include "recomp.h"
#include "imports.h"
#include "com.h"
#include "test.h"

void ddraw_register(void);
uint32_t ddraw_create(int version);

static uint32_t call_method(CPU *c, uint32_t obj, unsigned idx, int argc, const uint32_t *args) {
    uint32_t a[8];
    a[0] = obj;
    for (int i = 0; i < argc; i++) a[i + 1] = args[i];
    return guest_call(c, MEM32(MEM32(obj) + 4 * idx), argc + 1, a, 0);
}

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001fffc0;
    ddraw_register();
    uint32_t dd = ddraw_create(2);
    uint32_t desc2 = hostobj_alloc(0x6c), out2 = hostobj_alloc(4);
    WMEM32(desc2, 0x6c);
    WMEM32(desc2 + 12, 8);
    WMEM32(desc2 + 8, 8);
    WMEM32(desc2 + 0x54, 16);
    CHECK_EQ(call_method(&c, dd, 6, 3, (uint32_t[]){desc2, out2, 0}), 0);
    uint32_t dst = MEM32(out2);
    uint32_t desc3 = hostobj_alloc(0x6c), out3 = hostobj_alloc(4);
    WMEM32(desc3, 0x6c);
    WMEM32(desc3 + 12, 64);
    WMEM32(desc3 + 8, 64);
    WMEM32(desc3 + 0x54, 16);
    CHECK_EQ(call_method(&c, dd, 6, 3, (uint32_t[]){desc3, out3, 0}), 0);
    uint32_t src = MEM32(out3);
    uint32_t lk_s = hostobj_alloc(0x6c);
    WMEM32(lk_s, 0x6c);
    call_method(&c, src, 25, 4, (uint32_t[]){0, lk_s, 1, 0});
    uint32_t spix = MEM32(lk_s + 0x24);
    uint32_t guard = hostobj_alloc(16);
    WMEM32(guard, 0x5a5a5a5a);
    WMEM16(spix, 0xf800);
    uint32_t srect = hostobj_alloc(16);
    WMEM32(srect, 20);
    WMEM32(srect + 8, 4);
    CHECK_EQ(call_method(&c, dst, 7, 5, (uint32_t[]){0, 0, src, srect, 0}), 0);
    CHECK_EQ(MEM32(guard), 0x5a5a5a5a);
    TEST_MAIN_END;
}