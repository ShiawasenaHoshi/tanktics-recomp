#include "mem.h"
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

uint8_t *mem_base;
static uint32_t hostobj_next = 0x40000000u;
int vm_range_valid(uint32_t a, uint32_t n);
#define HO_NCLASS 24
static uint32_t ho_free[HO_NCLASS];

static int open_region(uint32_t start, uint32_t end) {
    return mprotect(mem_base + start, (size_t)(end - start), PROT_READ | PROT_WRITE);
}

int mem_init(void) {
    if (mem_base) return 0;
    void *p = mmap(NULL, (size_t)1 << 32, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) { perror("mmap 4GiB"); return -1; }
    mem_base = p;
    if (open_region(0x00010000u, 0x00012000u)) return -1;   /* TEB + PEB */
    if (open_region(0x00100000u, 0x00200000u)) return -1;   /* стек */
    if (open_region(0x00400000u, 0x006fa000u)) return -1;   /* образ */
    if (open_region(0x10000000u, 0x40000000u)) return -1;   /* кучи */
    if (open_region(0x40000000u, 0x50000000u)) return -1;   /* объекты хоста */
    return 0;
}

void mem_read_block(uint32_t a, void *dst, uint32_t n) { memcpy(dst, G2H(a), n); }
void mem_write_block(uint32_t a, const void *src, uint32_t n) { memcpy(G2H(a), src, n); }
void mem_fill(uint32_t a, uint8_t v, uint32_t n) { memset(G2H(a), v, n); }
uint32_t mem_strlen(uint32_t a) { return (uint32_t)strlen((const char *)G2H(a)); }

uint32_t mem_host_to_guest(const void *p) {
    const uint8_t *q = p;
    if (!mem_base || q < mem_base || q >= mem_base + ((size_t)1 << 32)) return 0xffffffffu;
    return (uint32_t)(q - mem_base);
}

static int ho_klass(uint32_t size) {
    int k = 0;
    while ((16u << k) < size && k < HO_NCLASS) k++;
    return k;
}

int mem_open_guest_range(uint32_t start, uint32_t end) {
    if (!mem_base || start >= end) return -1;
    start &= ~0xfffu;
    end = (end + 0xfffu) & ~0xfffu;
    return mprotect(mem_base + start, (size_t)(end - start), PROT_READ | PROT_WRITE);
}

int mem_range_valid(uint32_t a, uint32_t n) {
    if (n == 0) return 1;
    if (a == 0) return 0;
    if (a + n < a) return 0;
    static const struct { uint32_t lo, hi; } reg[] = {
        {0x00010000u, 0x00012000u}, {0x00100000u, 0x00200000u}, {0x00400000u, 0x006fa000u},
        {0x10000000u, 0x40000000u}, {0x40000000u, 0x50000000u},
    };
    for (unsigned i = 0; i < sizeof reg / sizeof reg[0]; i++)
        if (a >= reg[i].lo && a + n <= reg[i].hi) return 1;
    return vm_range_valid(a, n);
}

__attribute__((weak)) int vm_range_valid(uint32_t a, uint32_t n) {
    (void)a;
    (void)n;
    return 0;
}

uint32_t hostobj_alloc(uint32_t size) {
    if (size == 0) size = 16;
    uint32_t want = (size + 15u) & ~15u;
    int k = ho_klass(want);
    if (k < HO_NCLASS && ho_free[k]) {
        uint32_t a = ho_free[k];
        ho_free[k] = MEM32(a);
        mem_fill(a, 0, want);
        return a;
    }
    uint32_t a = (hostobj_next + 15u) & ~15u;
    if ((uint64_t)a + want > 0x50000000u) { fprintf(stderr, "hostobj: out of space\n"); abort(); }
    hostobj_next = a + want;
    mem_fill(a, 0, want);
    return a;
}

void hostobj_free(uint32_t a, uint32_t size) {
    if (!a) return;
    uint32_t want = (size + 15u) & ~15u;
    int k = ho_klass(want);
    if (k < HO_NCLASS) {
        WMEM32(a, ho_free[k]);
        ho_free[k] = a;
    }
}

uint32_t hostobj_strdup(const char *s) {
    uint32_t n = (uint32_t)strlen(s) + 1, a = hostobj_alloc(n);
    mem_write_block(a, s, n);
    return a;
}