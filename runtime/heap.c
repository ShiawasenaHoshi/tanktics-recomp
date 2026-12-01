#include <stdio.h>
#include <stdlib.h>
#include "recomp.h"
#include "heap.h"

#define MAGIC 0x48454150u
#define NCLASS 24
#define VM_SLOTS 64
static uint32_t brk_ = 0x10000000u;
static uint32_t freelist[NCLASS];
static struct { uint32_t base, size; uint8_t free_; } vm_tab[VM_SLOTS];
static unsigned vm_n;

static int klass(uint32_t size) {
    if (size > 0x80000000u) return NCLASS;
    int k = 0;
    while (k < NCLASS - 1 && (16u << k) < size) k++;
    if ((16u << k) < size) return NCLASS;
    return k;
}

static uint32_t bump(uint32_t n, uint32_t align) {
    uint32_t a = (brk_ + align - 1) & ~(align - 1);
    if ((uint64_t)a + n > 0x40000000u) { fprintf(stderr, "guest heap exhausted\n"); abort(); }
    brk_ = a + n;
    return a;
}

uint32_t heap_alloc(uint32_t size, int zero) {
    if (size == 0) size = 1;
    int k = klass(size);
    uint32_t blk;
    if (k < NCLASS && freelist[k]) { blk = freelist[k]; freelist[k] = MEM32(blk); }
    else blk = bump(16u + (k < NCLASS ? (16u << k) : size), 16) + 16u;
    WMEM32(blk - 16, size);
    WMEM32(blk - 12, MAGIC);
    WMEM32(blk - 8, (uint32_t)k);
    if (zero) mem_fill(blk, 0, size);
    return blk;
}

void heap_free(uint32_t a) {
    if (!a) return;
    if (MEM32(a - 12) != MAGIC) { fprintf(stderr, "heap_free: bad block 0x%08x\n", a); return; }
    int k = (int)MEM32(a - 8);
    WMEM32(a - 12, 0);
    if (k < NCLASS) { WMEM32(a, freelist[k]); freelist[k] = a; }
}

uint32_t heap_size(uint32_t a) { return MEM32(a - 12) == MAGIC ? MEM32(a - 16) : 0xffffffffu; }

uint32_t heap_realloc(uint32_t a, uint32_t size, int zero) {
    if (!a) return heap_alloc(size, zero);
    uint32_t old = heap_size(a), n = heap_alloc(size, zero);
    uint8_t tmp[4096];
    for (uint32_t off = 0; off < old && off < size; off += sizeof tmp) {
        uint32_t chunk = old - off < sizeof tmp ? old - off : (uint32_t)sizeof tmp;
        if (chunk > size - off) chunk = size - off;
        mem_read_block(a + off, tmp, chunk);
        mem_write_block(n + off, tmp, chunk);
    }
    heap_free(a);
    return n;
}

uint32_t vm_alloc(uint32_t size) {
    uint32_t want = (size + 0xfffu) & ~0xfffu;
    for (unsigned i = 0; i < vm_n; i++) {
        if (vm_tab[i].free_ && vm_tab[i].size >= want) {
            vm_tab[i].free_ = 0;
            mem_fill(vm_tab[i].base, 0, size);
            return vm_tab[i].base;
        }
    }
    uint32_t a = bump(want, 0x1000);
    if (vm_n < VM_SLOTS) {
        vm_tab[vm_n].base = a;
        vm_tab[vm_n].size = want;
        vm_tab[vm_n].free_ = 0;
        vm_n++;
    }
    mem_open_guest_range(a, a + want);
    mem_fill(a, 0, size);
    return a;
}

int vm_range_valid(uint32_t a, uint32_t n) {
    for (unsigned i = 0; i < vm_n; i++) {
        if (vm_tab[i].free_) continue;
        uint32_t end = vm_tab[i].base + vm_tab[i].size;
        if (a >= vm_tab[i].base && a + n <= end) return 1;
    }
    return 0;
}

int vm_release(uint32_t addr) {
    uint32_t page = addr & ~0xfffu;
    for (unsigned i = 0; i < vm_n; i++) {
        if (vm_tab[i].base == page && !vm_tab[i].free_) {
            vm_tab[i].free_ = 1;
            return 1;
        }
    }
    return 0;
}