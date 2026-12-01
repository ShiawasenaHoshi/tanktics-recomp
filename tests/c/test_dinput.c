#include "recomp.h"
#include "imports.h"
#include "com.h"
#include "platform.h"
#include "test.h"

#define MAKEDIPROP(x) (0x80000000u | ((uint32_t)(x) & 0xffffu))

void dinput_register(void);
uint32_t dinput_create(void);

static uint32_t call_method(CPU *c, uint32_t obj, unsigned idx, int argc, const uint32_t *args) {
    uint32_t a[8]; a[0] = obj;
    for (int i = 0; i < argc; i++) a[i + 1] = args[i];
    return guest_call(c, MEM32(MEM32(obj) + 4 * idx), argc + 1, a, 0);
}

static void write_dinput_guid(uint32_t g, uint32_t d1) {
    static const uint8_t tail[8] = {0xbf, 0xc7, 0x44, 0x55, 0x53, 0x54, 0x00, 0x00};
    WMEM32(g, d1);
    WMEM16(g + 4, 0xc92e);
    WMEM16(g + 6, 0x11cf);
    for (int i = 0; i < 8; i++) WMEM8(g + 8 + i, tail[i]);
}

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001ffff0;
    dinput_register();
    uint32_t di = dinput_create();
    uint32_t guid = hostobj_alloc(16), out = hostobj_alloc(4);
    WMEM32(guid, 0x6f1d2b60u);
    WMEM16(guid + 4, 0xd5a0);
    WMEM16(guid + 6, 0x11cf);
    for (int i = 0; i < 8; i++) WMEM8(guid + 8 + i, (uint8_t[]){0xbf, 0xc7, 0x44, 0x55, 0x53, 0x54, 0x00, 0x00}[i]);
    uint32_t a1[] = {guid, out, 0};
    CHECK_EQ(call_method(&c, di, 3, 3, a1), 0);
    uint32_t dev = MEM32(out);
    uint32_t iid2 = hostobj_alloc(16), dev2_out = hostobj_alloc(4);
    write_dinput_guid(iid2, 0x5944e682u);
    uint32_t qi[] = {iid2, dev2_out};
    CHECK_EQ(call_method(&c, dev, 0, 2, qi), 0);
    uint32_t dev2 = MEM32(dev2_out);
    CHECK(dev2 != 0);
    uint32_t ffstate = hostobj_alloc(4);
    uint32_t a_ff[] = {ffstate};
    CHECK_EQ(call_method(&c, dev2, 21, 1, a_ff), 0x80004001u);
    CHECK_EQ(MEM32(ffstate), 0);
    CHECK_EQ(call_method(&c, dev2, 25, 0, NULL), 1u);
    {
        uint32_t state0 = hostobj_alloc(16);
        uint32_t a0[] = {16, state0};
        CHECK_EQ(call_method(&c, dev2, 9, 2, a0), 0);
        CHECK_EQ(MEM32(state0), 0);
        CHECK_EQ(MEM32(state0 + 4), 0);
    }
  {
    uint32_t state = hostobj_alloc(16);
    plat_test_set_mouse(1);
    uint32_t a_st[] = {16, state};
    CHECK_EQ(call_method(&c, dev2, 9, 2, a_st), 0);
    CHECK_EQ(MEM8(state + 12), 0x80);
    CHECK_EQ(MEM8(state + 13), 0);
    plat_test_set_mouse(2);
    CHECK_EQ(call_method(&c, dev2, 9, 2, a_st), 0);
    CHECK_EQ(MEM8(state + 12), 0);
    CHECK_EQ(MEM8(state + 13), 0x80);
    plat_test_set_mouse(0);
  }
    plat_input_reset(PLAT_INP_MOUSE);
    uint32_t prop_guid = hostobj_alloc(16);
    WMEM32(prop_guid, MAKEDIPROP(1));
    uint32_t pdiph = hostobj_alloc(32);
    WMEM32(pdiph, 20);
    WMEM32(pdiph + 4, 16);
    WMEM32(pdiph + 16, 32);
    uint32_t a_prop[] = {prop_guid, pdiph};
    CHECK_EQ(call_method(&c, dev2, 6, 2, a_prop), 0);
    plat_input_push(PLAT_INP_MOUSE, 0, (uint32_t)5);
    plat_input_push(PLAT_INP_MOUSE, 12, 0x80);
    plat_input_push(PLAT_INP_MOUSE, 12, 0);
    uint32_t cnt = hostobj_alloc(4);
    WMEM32(cnt, 0xffffffffu);
    uint32_t a_flush[] = {16, 0, cnt, 0};
    CHECK_EQ(call_method(&c, dev2, 10, 4, a_flush), 0);
    CHECK_EQ(MEM32(cnt), 3u);
    plat_input_push(PLAT_INP_MOUSE, 4, (uint32_t)2);
    plat_input_push(PLAT_INP_MOUSE, 12, 0x80);
    uint32_t dod = hostobj_alloc(64), want = hostobj_alloc(4);
    WMEM32(want, 2);
    uint32_t a_rd[] = {16, dod, want, 0};
    CHECK_EQ(call_method(&c, dev2, 10, 4, a_rd), 0);
    CHECK_EQ(MEM32(want), 2u);
    CHECK_EQ(MEM32(dod), 4u);
    CHECK_EQ(MEM32(dod + 4), 2u);
    CHECK_EQ(MEM32(dod + 16), 12u);
    CHECK_EQ(MEM32(dod + 20), 0x80u);
    uint32_t pk = hostobj_alloc(4);
    WMEM32(pk, 1);
    uint32_t a_pk[] = {16, dod + 32, pk, 1u};
    CHECK_EQ(call_method(&c, dev2, 10, 4, a_pk), 0);
    CHECK_EQ(MEM32(pk), 0u);
    CHECK_EQ(plat_input_count(PLAT_INP_MOUSE), 0u);
    CHECK_EQ(c.ESP, 0x001ffff0);
    TEST_MAIN_END;
}