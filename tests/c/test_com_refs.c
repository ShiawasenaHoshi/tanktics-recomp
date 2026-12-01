#include "recomp.h"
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

static void release_all(CPU *c, uint32_t obj) {
    while (call_method(c, obj, 2, 0, NULL)) {}
    (void)call_method(c, obj, 2, 0, NULL);
}

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001ffff0;
    ddraw_register();

    uint32_t dd1 = ddraw_create(1);
    uint32_t iid = hostobj_alloc(16);
    WMEM32(iid, 0xb3a6f3e0u);
    WMEM16(iid + 4, 0x2b43u);
    WMEM16(iid + 6, 0x11cfu);
    static const uint8_t tail[8] = {0xa2, 0xde, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56};
    mem_write_block(iid + 8, tail, 8);
    uint32_t out = hostobj_alloc(4);
    CHECK_EQ(call_method(&c, dd1, 0, 2, (uint32_t[]){iid, out}), 0);
    uint32_t dd2 = MEM32(out);
    CHECK(dd2 != 0 && dd2 != dd1);

    release_all(&c, dd2);
    release_all(&c, dd1);
    CHECK(!com_host(dd1));
    CHECK(!com_host(dd2));

    uint32_t dd = ddraw_create(2);
    uint32_t desc = hostobj_alloc(0x6c), surf_out = hostobj_alloc(4);
    WMEM32(desc, 0x6c);
    WMEM32(desc + 4, 1 | 0x20);
    WMEM32(desc + 0x14, 1);
    WMEM32(desc + 0x68, 0x200 | 0x8 | 0x10);
    CHECK_EQ(call_method(&c, dd, 21, 5, (uint32_t[]){640, 480, 8, 0, 0}), 0);
    CHECK_EQ(call_method(&c, dd, 6, 3, (uint32_t[]){desc, surf_out, 0}), 0);
    uint32_t prim = MEM32(surf_out);
    uint32_t att_out = hostobj_alloc(4);
    static const uint8_t siid[8] = {0xa2, 0xde, 0x00, 0xaa, 0x00, 0xb9, 0x33, 0x56};
    uint32_t siid_g = hostobj_alloc(16);
    WMEM32(siid_g, 0x57805885u);
    WMEM16(siid_g + 4, 0x6eec);
    WMEM16(siid_g + 6, 0x11cf);
    mem_write_block(siid_g + 8, siid, 8);
    CHECK_EQ(call_method(&c, prim, 12, 2, (uint32_t[]){siid_g, att_out}), 0);
    uint32_t back = MEM32(att_out);
    CHECK(back != 0);
    release_all(&c, back);
    release_all(&c, prim);
    release_all(&c, dd);
    CHECK(!com_host(prim));

    TEST_MAIN_END;
}
