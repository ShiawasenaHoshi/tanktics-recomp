#include "hires_diff.h"
#include "loader.h"
#include "heap.h"
#include "funcs.h"
#include <stdio.h>
#include <stdlib.h>

void kernel32_register(void);
void modules_register_all(void);

int hd_init(CPU *c, const char *exe) {
    if (mem_init() != 0) return -1;
    kernel32_register();
    modules_register_all();
    return loader_load(c, exe);
}

uint32_t hd_make_view(int buf_w, int buf_h, uint32_t seed) {
    uint32_t v = heap_alloc(0x80, 1);
    uint32_t buf = heap_alloc((uint32_t)buf_w * (uint32_t)buf_h, 0);
    uint32_t n = (uint32_t)buf_w * (uint32_t)buf_h;
    for (uint32_t i = 0; i < n; i++)
        WMEM8(buf + i, (uint8_t)((i * seed * 2654435761u) >> 24));
    WMEM16(v + 0x1c, (uint16_t)buf_w);
    WMEM16(v + 0x1e, (uint16_t)buf_h);
    WMEM32(v + 0x2e, buf);
    WMEM8(v + 0x3b, 2);
    WMEM32(0x66ae88, v);
    return v;
}

static void hd_esp_check(CPU *c, uint32_t esp0, int argc) {
    uint32_t expect = esp0 - 4u * (uint32_t)argc;
    if (c->ESP != expect) {
        fprintf(stderr,
                "ESP imbalance: got 0x%08x, expected 0x%08x (esp0 0x%08x, argc %d)\n",
                c->ESP, expect, esp0, argc);
        exit(1);
    }
}

static uint32_t hd_call_common(CPU *c, int argc, const uint32_t *args, void (*run)(CPU *)) {
    uint32_t esp0 = c->ESP;
    for (int i = argc - 1; i >= 0; i--) {
        c->ESP -= 4;
        WMEM32(c->ESP, args[i]);
    }
    c->ESP -= 4;
    WMEM32(c->ESP, GUEST_RETURN);
    run(c);
    hd_esp_check(c, esp0, argc);
    c->ESP = esp0;
    return c->EAX;
}

static uint32_t hd_dispatch_addr;

static void hd_run_dispatch(CPU *c) {
    dispatch(c, hd_dispatch_addr);
}

uint32_t hd_call_orig(CPU *c, GuestFnPtr f, int argc, const uint32_t *args) {
    return hd_call_common(c, argc, args, f);
}

uint32_t hd_call(CPU *c, uint32_t addr, int argc, const uint32_t *args) {
    hd_dispatch_addr = addr;
    return hd_call_common(c, argc, args, hd_run_dispatch);
}

uint32_t hd_cmp_rect(uint32_t a, int pa, uint32_t b, int pb, int x, int y, int w, int h) {
    uint32_t diff = 0;
    for (int row = 0; row < h; row++) {
        uint32_t ra = a + (uint32_t)(y + row) * (uint32_t)pa + (uint32_t)x;
        uint32_t rb = b + (uint32_t)(y + row) * (uint32_t)pb + (uint32_t)x;
        for (int col = 0; col < w; col++) {
            if (MEM8(ra + (uint32_t)col) != MEM8(rb + (uint32_t)col))
                diff++;
        }
    }
    return diff;
}


/* ---------------- terrain ---------------- */

const uint8_t  HD_PART_B[4]    = {0, 0, 4, 4};
const uint8_t  HD_PART_N[4]    = {2, 4, 2, 3};
const uint32_t HD_PART_SLOT[4] = {0x44, 0x4c, 0x50, 0x48};

void hd_terrain_write_tile(uint32_t tile, int x, int y, int shape, const uint8_t var[4]) {
    WMEM16(tile + 0, (uint16_t)x);
    WMEM16(tile + 2, (uint16_t)y);
    WMEM8(tile + 6, (uint8_t)shape);
    for (int p = 0; p < 4; p++)
        WMEM8(tile + 0xau + (uint32_t)p, (uint8_t)(HD_PART_B[p] + (var ? (var[p] & 3) : 0)));
    WMEM8(tile + 0xe, (uint8_t)(HD_PART_N[0] | (HD_PART_N[1] << 4)));
    WMEM8(tile + 0xf, (uint8_t)(HD_PART_N[2] | (HD_PART_N[3] << 4)));
}

void hd_terrain_set_slot(uint32_t view, uint32_t view_off, uint32_t ptr) {
    WMEM32(view + view_off, ptr);
}

#define TERR_PROBE_BYTES (4u * HD_TILE_VARIANT + 0x200u)
#define TERR_LOG_W 736
#define TERR_LOG_H 552

static uint32_t terr_va, terr_vb, terr_probe[HD_SLOT_COUNT], terr_tile;

static uint32_t terr_hash(uint32_t a, uint32_t b, uint32_t c) {
    uint32_t h = a * 2654435761u ^ (b + 0x9e3779b9u) * 40503u ^ c * 2246822519u;
    h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
    return h;
}

static void terr_init_once(void) {
    if (terr_va) return;
    terr_va = hd_make_view(736, 552, 3);
    terr_vb = hd_make_view(1472, 1104, 3);
    WMEM16(terr_vb + 0x1c, 736);
    WMEM16(terr_vb + 0x1e, 552);
    for (int s = 0; s < HD_SLOT_COUNT; s++)
        terr_probe[s] = heap_alloc(TERR_PROBE_BYTES, 1);
    terr_tile = heap_alloc(0x20, 1);
}

static void terr_fill(uint32_t seed) {
    uint32_t ba = MEM32(terr_va + 0x2e), bb = MEM32(terr_vb + 0x2e);
    for (int y = 0; y < TERR_LOG_H; y++)
        for (int x = 0; x < TERR_LOG_W; x++) {
            uint8_t v = (uint8_t)terr_hash(seed, (uint32_t)x, (uint32_t)y);
            WMEM8(ba + (uint32_t)y * 736u + (uint32_t)x, v);
            WMEM8(bb + (uint32_t)y * 1472u + (uint32_t)x, v);
        }
    for (int s = 0; s < HD_SLOT_COUNT; s++) {
        for (uint32_t i = 0; i < TERR_PROBE_BYTES; i++)
            WMEM8(terr_probe[s] + i, (uint8_t)terr_hash(seed + 977u * (uint32_t)(s + 1), i, 7));
        WMEM32(terr_va + HD_SLOT_FIRST + 4u * (uint32_t)s, terr_probe[s]);
        WMEM32(terr_vb + HD_SLOT_FIRST + 4u * (uint32_t)s, terr_probe[s]);
    }
}

static uint8_t *terr_snap;
static uint32_t terr_changed;

uint32_t hd_terrain_last_changed(void) { return terr_changed; }

static uint32_t terr_run_pair(CPU *c, int vx, int vy) {
    WMEM16(terr_va + 4, (uint16_t)vx); WMEM16(terr_va + 6, (uint16_t)vy);
    WMEM16(terr_vb + 4, (uint16_t)vx); WMEM16(terr_vb + 6, (uint16_t)vy);
    uint32_t ba = MEM32(terr_va + 0x2e), bb = MEM32(terr_vb + 0x2e);
    uint32_t args_a[2] = {terr_tile, terr_va}, args_b[2] = {terr_tile, terr_vb};
    if (!terr_snap) terr_snap = malloc(TERR_LOG_W * TERR_LOG_H);
    for (uint32_t i = 0; i < TERR_LOG_W * TERR_LOG_H; i++) terr_snap[i] = MEM8(ba + i);
    WMEM32(0x66ae88, terr_va);
    hd_call_orig(c, f_004bd500, 2, args_a);
    terr_changed = 0;
    for (uint32_t i = 0; i < TERR_LOG_W * TERR_LOG_H; i++) terr_changed += terr_snap[i] != MEM8(ba + i);
    WMEM32(0x66ae88, terr_vb);
    hd_call(c, 0x4bd500, 2, args_b);
    return hd_cmp_rect(ba, 736, bb, 1472, 0, 0, TERR_LOG_W, TERR_LOG_H);
}

uint32_t hd_terrain_case_diff(CPU *c, int shape, int ax, int ay, uint32_t seed) {
    terr_init_once();
    terr_fill(seed);
    int vx = 40 + (int)(seed % 7u), vy = -12 + (int)(seed % 5u);
    uint8_t var[4];
    for (int p = 0; p < 4; p++) var[p] = (uint8_t)terr_hash(seed, (uint32_t)p, 99u);
    /* anchor: x = 48 + tile_x - view_x, y = tile_y - view_y + 0x24 */
    hd_terrain_write_tile(terr_tile, vx + ax - 48, vy + ay - 0x24, shape, var);
    return terr_run_pair(c, vx, vy);
}

uint32_t hd_terrain_fuzz_diff(CPU *c, uint32_t seed, int iters) {
    terr_init_once();
    uint32_t total = 0, drawn = 0;
    for (int it = 0; it < iters; it++) {
        uint32_t h = terr_hash(seed, (uint32_t)it, 1u);
        terr_fill(h);
        int vx = 20, vy = 20;
        /* random tile bytes; keep the anchor in a safe interior area */
        int ax = 150 + (int)(h % 300u), ay = 150 + (int)((h >> 9) % 250u);
        WMEM16(terr_tile + 0, (uint16_t)(vx + ax - 48));
        WMEM16(terr_tile + 2, (uint16_t)(vy + ay - 0x24));
        WMEM8(terr_tile + 6, (uint8_t)terr_hash(h, 2, 0));
        for (int k = 0xa; k <= 0xf; k++) {
            uint32_t r = terr_hash(h, (uint32_t)k, 3);
            /* bias towards valid bytes so that many iterations draw */
            uint8_t v = (uint8_t)r;
            if (k <= 0xd && (r >> 12) % 4u != 0) v = (uint8_t)((((r >> 4) % 5u) << 2) | (r & 3u));   /* valid selector */
            if (k >= 0xe && (r >> 12) % 4u != 0) v = (uint8_t)((2 + (r >> 8) % 5u) | ((2 + (r >> 16) % 5u) << 4));
            WMEM8(terr_tile + (uint32_t)k, v);
        }
        /* An invalid selector makes 0x4bd3b0 return (b&3)*0x1440, a garbage pointer that crashes even the
           original; real tiles never have it, so clear the variant bits there (the result is then 0). */
        for (int part = 0; part < 4; part++) {
            uint8_t b = MEM8(terr_tile + 0xau + (uint32_t)part);
            uint8_t nb = MEM8(terr_tile + 0xeu + (uint32_t)(part >> 1));
            uint8_t nib = (part & 1) ? (uint8_t)(nb >> 4) : (uint8_t)(nb & 0xf);
            int ok = !(b & 0x20) && b < 0x80 && (b >> 2) <= 4 && nib >= 2 && nib <= 6;
            if (!ok) WMEM8(terr_tile + 0xau + (uint32_t)part, (uint8_t)(b & ~3u));
        }
        WMEM8(terr_va + 0x3b, ((h >> 20) % 8u == 0) ? 0 : 2);
        WMEM8(terr_vb + 0x3b, MEM8(terr_va + 0x3b));
        total += terr_run_pair(c, vx, vy);
        drawn += terr_changed;
    }
    WMEM8(terr_va + 0x3b, 2);
    WMEM8(terr_vb + 0x3b, 2);
    terr_changed = drawn;   /* hd_terrain_last_changed(): pixels drawn by the original over all iterations */
    return total;
}
