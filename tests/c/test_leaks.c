#include "recomp.h"
#include "imports.h"
#include "com.h"
#include "heap.h"
#include "test.h"

void ddraw_register(void);
uint32_t ddraw_create(int);

static uint32_t call_method(CPU *c, uint32_t obj, unsigned idx, int argc, const uint32_t *args) {
    uint32_t a[8];
    a[0] = obj;
    for (int i = 0; i < argc; i++) a[i + 1] = args[i];
    return guest_call(c, MEM32(MEM32(obj) + 4 * idx), argc + 1, a, 0);
}

int main(void) {
    static CPU c;
    CHECK(mem_init() == 0);
    c.ESP = 0x001ffff0;

    uint32_t a = hostobj_alloc(64);
    hostobj_free(a, 64);
    uint32_t b = hostobj_alloc(64);
    CHECK_EQ(b, a);

    uint32_t v1 = vm_alloc(0x3000);
    CHECK(vm_release(v1));
    uint32_t v2 = vm_alloc(0x2000);
    CHECK_EQ(v2, v1);

    ddraw_register();
    uint32_t dd = ddraw_create(2);
    uint32_t pal_out = hostobj_alloc(4);
    uint32_t a_pal[] = {0, 0, pal_out, 0};
    CHECK_EQ(call_method(&c, dd, 5, 4, a_pal), 0);
    uint32_t pal = MEM32(pal_out);
    uint32_t id1 = MEM32(pal + 4);
    CHECK_EQ(call_method(&c, pal, 2, 0, NULL), 0);
    CHECK_EQ(call_method(&c, dd, 5, 4, a_pal), 0);
    uint32_t pal2 = MEM32(pal_out);
    uint32_t id2 = MEM32(pal2 + 4);
    CHECK_EQ(id2, id1);

    TEST_MAIN_END;
}