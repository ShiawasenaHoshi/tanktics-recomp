#include "recomp.h"
#include "heap.h"
#include "test.h"

int main(void) {
    CHECK(mem_init() == 0);
    uint32_t a = heap_alloc(100, 1), b = heap_alloc(100, 0);
    CHECK(a >= 0x10000000u && a < 0x40000000u && (a & 7) == 0);
    CHECK(b != a);
    CHECK_EQ(heap_size(a), 100);
    CHECK_EQ(MEM32(a + 96), 0);
    WMEM32(a, 0xdeadbeef);
    uint32_t c2 = heap_realloc(a, 5000, 1);
    CHECK_EQ(MEM32(c2), 0xdeadbeef);
    CHECK_EQ(MEM32(c2 + 4996), 0);
    heap_free(b);
    uint32_t d = heap_alloc(90, 0);
    CHECK_EQ(d, b);                                   /* блок того же класса переиспользуется */
    uint32_t v = vm_alloc(0x10000);
    CHECK((v & 0xfff) == 0);
    CHECK(vm_release(v));
    CHECK_EQ(vm_alloc(0x8000), v);
    uint32_t big = heap_alloc((16u << 22) + 1u, 0);
    CHECK(big != 0);
    heap_free(big);
    TEST_MAIN_END;
}