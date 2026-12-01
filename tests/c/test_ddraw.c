#include "recomp.h"
#include "imports.h"
#include "com.h"
#include "test.h"

void ddraw_register(void);
uint32_t ddraw_create(int version);

static uint32_t call_method(CPU *c, uint32_t obj, unsigned idx, int argc, const uint32_t *args) {
    uint32_t a[8]; a[0] = obj;
    for (int i = 0; i < argc; i++) a[i + 1] = args[i];
    return guest_call(c, MEM32(MEM32(obj) + 4 * idx), argc + 1, a, 0);
}

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001ffff0;
    ddraw_register();
    uint32_t dd = ddraw_create(2);
    uint32_t desc = hostobj_alloc(0x6c), out = hostobj_alloc(4);
    WMEM32(desc, 0x6c); WMEM32(desc + 4, 1 | 0x20); WMEM32(desc + 0x14, 1);
    WMEM32(desc + 0x68, 0x200 | 0x8 | 0x10);                   /* primary | complex | flip */
    uint32_t a1[] = {640, 480, 8, 0, 0};
    CHECK_EQ(call_method(&c, dd, 21, 5, a1), 0);               /* SetDisplayMode(640,480,8,0,0) */
    uint32_t a2[] = {desc, out, 0};
    CHECK_EQ(call_method(&c, dd, 6, 3, a2), 0);                /* CreateSurface */
    uint32_t prim = MEM32(out);
    uint32_t lk = hostobj_alloc(0x6c);
    WMEM32(lk, 0x6c);
    uint32_t a3[] = {0, lk, 1, 0};
    CHECK_EQ(call_method(&c, prim, 25, 4, a3), 0);             /* Lock */
    CHECK_EQ(MEM32(lk + 0x10), 640);                            /* lPitch */
    uint32_t pix = MEM32(lk + 0x24);
    CHECK(pix >= 0x40000000u && pix < 0x50000000u);
    CHECK_EQ(MEM32(lk + 0x54), 8);
    uint32_t iid = hostobj_alloc(16), back_out = hostobj_alloc(4);
    WMEM32(iid, 0x57fd2168u);
    WMEM16(iid + 4, 0x9580);
    WMEM16(iid + 6, 0x11d2);
    for (int k = 0; k < 8; k++) WMEM8(iid + 8 + k, (uint8_t[]){0xa0, 0x22, 0x1c, 0x59, 0xfd, 0x25, 0x66, 0xab}[k]);
    uint32_t a_att[] = {iid, back_out};
    CHECK_EQ(call_method(&c, prim, 12, 2, a_att), 0);
    uint32_t back = MEM32(back_out);
    uint32_t blk = hostobj_alloc(0x6c);
    WMEM32(blk, 0x6c);
    CHECK_EQ(call_method(&c, back, 25, 4, (uint32_t[]){0, blk, 1, 0}), 0);
    uint32_t bpix = MEM32(blk + 0x24);
    WMEM8(bpix, 0x55);
    CHECK_EQ(call_method(&c, prim, 11, 2, (uint32_t[]){0, 0}), 0);
    WMEM32(blk, 0x6c);
    CHECK_EQ(call_method(&c, prim, 25, 4, (uint32_t[]){0, blk, 1, 0}), 0);
    CHECK_EQ(MEM8(MEM32(blk + 0x24)), 0x55);
    CHECK_EQ(c.ESP, 0x001ffff0);
    TEST_MAIN_END;
}