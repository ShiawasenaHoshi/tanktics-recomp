#include "sha256.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp.h"
#include "loader.h"

static const char *EXE_SHA = "91420e7722daebd0adeb8d70aead274be577efc666f5c9a6d364848745679f87";
static uint32_t rsrc_rva;

static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

int loader_load(CPU *c, const char *exe_path) {
    FILE *f = fopen(exe_path, "rb");
    if (!f) { perror(exe_path); return -1; }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *img = malloc((size_t)n);
    if (fread(img, 1, (size_t)n, f) != (size_t)n) { fclose(f); return -1; }
    fclose(f);

    unsigned char dg[32];
    sha256(img, (size_t)n, dg);
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(hex + 2 * i, "%02x", dg[i]);
    if (strcmp(hex, EXE_SHA)) { fprintf(stderr, "unsupported exe (sha256 %s)\n", hex); return -1; }

    uint32_t pe = rd32(img + 0x3c);
    uint16_t nsec = rd16(img + pe + 6), optsz = rd16(img + pe + 20);
    const uint8_t *opt = img + pe + 24;
    uint32_t hdrsz = rd32(opt + 60);
    mem_write_block(0x400000, img, hdrsz);
    const uint8_t *sec = opt + optsz;
    for (int i = 0; i < nsec; i++, sec += 40) {
        uint32_t vsize = rd32(sec + 8), va = rd32(sec + 12), rsize = rd32(sec + 16), rptr = rd32(sec + 20);
        mem_fill(0x400000 + va, 0, vsize);
        mem_write_block(0x400000 + va, img + rptr, rsize < vsize ? rsize : vsize);
    }
    rsrc_rva = rd32(opt + 96 + 2 * 8);                    /* DataDirectory[2] = resources */

    /* Импорты: DataDirectory[1]. */
    uint32_t imp = 0x400000 + rd32(opt + 96 + 1 * 8);
    for (;; imp += 20) {
        uint32_t ilt = MEM32(imp), name = MEM32(imp + 12), iat = MEM32(imp + 16);
        if (!name) break;
        char dll[64];
        mem_read_block(0x400000 + name, dll, sizeof dll - 1);
        dll[63] = 0;
        uint32_t look = 0x400000 + (ilt ? ilt : iat), slot = 0x400000 + iat;
        for (;; look += 4, slot += 4) {
            uint32_t e = MEM32(look);
            if (!e) break;
            char fname[128];
            if (e & 0x80000000u) snprintf(fname, sizeof fname, "#%u", e & 0xffff);
            else { mem_read_block(0x400000 + e + 2, fname, sizeof fname - 1); fname[127] = 0; }
            WMEM32(slot, thunk_for_import(dll, fname));
        }
    }
    free(img);

    /* TEB/PEB. */
    mem_fill(0x10000, 0, 0x2000);
    WMEM32(0x10000 + 0x00, 0xffffffffu);                 /* ExceptionList */
    WMEM32(0x10000 + 0x04, 0x00200000u);                 /* StackBase */
    WMEM32(0x10000 + 0x08, 0x00100000u);                 /* StackLimit */
    WMEM32(0x10000 + 0x18, 0x00010000u);                 /* Self */
    WMEM32(0x10000 + 0x20, 1u);                          /* ClientId.UniqueProcess */
    WMEM32(0x10000 + 0x24, 1u);                          /* ClientId.UniqueThread */
    WMEM32(0x10000 + 0x30, 0x00011000u);                 /* PEB */
    WMEM32(0x11000 + 0x08, 0x00400000u);                 /* PEB.ImageBaseAddress */

    memset(c, 0, sizeof *c);
    c->ESP = 0x001ffff0u;
    c->FS_OFFSET = 0x10000u;
    c->FPUControlWord = 0x027f;
    return 0;
}

uint32_t loader_entry(void) { return 0x0044ac70u; }

/* Строковые ресурсы: RT_STRING (6), блок = id/16 + 1, строка = id%16, язык — первый. */
static uint32_t rsrc_find(uint32_t dir, uint32_t id) {
    uint32_t base = 0x400000 + rsrc_rva;
    uint16_t named = MEM16(base + dir + 12), ids = MEM16(base + dir + 14);
    for (uint32_t i = 0; i < (uint32_t)named + ids; i++) {
        uint32_t ent = base + dir + 16 + 8 * i;
        if (id == 0xffffffffu || MEM32(ent) == id) return MEM32(ent + 4);
    }
    return 0;
}

uint32_t loader_find_resource_string(uint32_t id, char *buf, uint32_t max) {
    if (!rsrc_rva || !max) return 0;
    uint32_t t = rsrc_find(0, 6);
    if (!(t & 0x80000000u)) return 0;
    uint32_t b = rsrc_find(t & 0x7fffffffu, id / 16 + 1);
    if (!(b & 0x80000000u)) return 0;
    uint32_t l = rsrc_find(b & 0x7fffffffu, 0xffffffffu);
    if (!l || (l & 0x80000000u)) return 0;
    uint32_t data = 0x400000 + MEM32(0x400000 + rsrc_rva + l);
    uint32_t p = data;
    for (uint32_t k = 0; k < id % 16; k++) p += 2 + 2 * MEM16(p);
    uint32_t len = MEM16(p), i;
    for (i = 0; i < len && i + 1 < max; i++) buf[i] = (char)MEM16(p + 2 + 2 * i);  /* UTF-16 → cp1252 для ASCII */
    buf[i] = 0;
    return i;
}