#include <stdio.h>
#include <string.h>
#include "com.h"
#include "diag.h"

uint32_t ddraw_create(int version);
uint32_t dmusic_create(void);

#define MAX_OBJS 4096
#define MAX_HOSTS 512
static void *objs[MAX_OBJS];
static uint32_t slot_refs[MAX_OBJS];
static uint8_t obj_live[MAX_OBJS];
static uint32_t slot_next[MAX_OBJS];
static uint32_t nobjs = 1;
static uint32_t free_head;

static struct { void *p; uint32_t ifaces; } hosts[MAX_HOSTS];
static unsigned nhosts;

static unsigned host_find(void *p) {
    for (unsigned i = 0; i < nhosts; i++)
        if (hosts[i].p == p) return i;
    return (unsigned)-1;
}

static void host_iface_inc(void *p) {
    unsigned i = host_find(p);
    if (i == (unsigned)-1) {
        if (nhosts >= MAX_HOSTS) fatal(NULL, "com: too many host objects");
        hosts[nhosts].p = p;
        hosts[nhosts].ifaces = 1;
        nhosts++;
    } else
        hosts[i].ifaces++;
}

static void *host_iface_dec(void *p) {
    unsigned i = host_find(p);
    if (i == (unsigned)-1) return NULL;
    if (--hosts[i].ifaces > 0) return NULL;
    void *dead = hosts[i].p;
    hosts[i] = hosts[--nhosts];
    return dead;
}

static uint32_t slot_id(uint32_t guest_obj) {
    uint32_t id = MEM32(guest_obj + 4);
    return (id < nobjs && obj_live[id]) ? id : 0;
}

uint32_t com_vtable(const char *iface, const Method *m, unsigned n) {
    uint32_t vt = hostobj_alloc(4 * n);
    for (unsigned i = 0; i < n; i++) {
        char label[96];
        snprintf(label, sizeof label, "%s::%s", iface, m[i].name);
        WMEM32(vt + 4 * i, thunk_new(label, m[i].fn, m[i].nargs, STDCALL));
    }
    return vt;
}

uint32_t com_object(uint32_t vtbl, void *host) {
    uint32_t id;
    if (free_head) {
        id = free_head;
        free_head = slot_next[id];
    } else {
        if (nobjs >= MAX_OBJS) fatal(NULL, "com_object: objs[] overflow");
        id = nobjs++;
    }
    obj_live[id] = 1;
    objs[id] = host;
    slot_refs[id] = 1;
    host_iface_inc(host);
    uint32_t o = hostobj_alloc(8);
    WMEM32(o, vtbl);
    WMEM32(o + 4, id);
    return o;
}

void com_object_free(uint32_t obj) {
    uint32_t id = MEM32(obj + 4);
    if (!id || id >= nobjs || !obj_live[id]) return;
    obj_live[id] = 0;
    slot_refs[id] = 0;
    objs[id] = NULL;
    slot_next[id] = free_head;
    free_head = id;
}

void *com_host(uint32_t obj) {
    uint32_t id = MEM32(obj + 4);
    return id < nobjs && obj_live[id] ? objs[id] : NULL;
}

uint32_t com_iface_addref(uint32_t guest_obj) {
    uint32_t id = slot_id(guest_obj);
    if (!id) return 0;
    return ++slot_refs[id];
}

uint32_t com_iface_release(uint32_t guest_obj, ComHostDtor free_host) {
    uint32_t id = MEM32(guest_obj + 4);
    static int warned;
    if (!id || id >= nobjs || !obj_live[id] || !slot_refs[id]) {
        if (!warned++) fprintf(stderr, "[com] Release on inactive interface 0x%08x\n", guest_obj);
        return 0;
    }
    uint32_t n = --slot_refs[id];
    if (!n) {
        void *host = objs[id];
        com_object_free(guest_obj);
        void *gone = host_iface_dec(host);
        if (gone && free_host) free_host(gone);
    }
    return n;
}

int guid_eq(uint32_t g, uint32_t d1, uint16_t d2, uint16_t d3, const uint8_t d4[8]) {
    if (MEM32(g) != d1 || MEM16(g + 4) != d2 || MEM16(g + 6) != d3) return 0;
    for (int i = 0; i < 8; i++) if (MEM8(g + 8 + i) != d4[i]) return 0;
    return 1;
}

uint32_t com_create_instance(CPU *c, uint32_t clsid, uint32_t iid, uint32_t out) {
    (void)c; (void)iid;
    uint32_t d1 = MEM32(clsid);
    WMEM32(out, 0);
    if (d1 == 0xd7b70ee0u) { WMEM32(out, ddraw_create(2)); return 0; }
    if (d1 == 0x636b9f10u) { WMEM32(out, dmusic_create()); return 0; }
    if (d1 == 0xe436ebb3u) { fprintf(stderr, "[COM] FilterGraph -> E_FAIL (movies skipped)\n"); return 0x80004005u; }
    fprintf(stderr, "[COM] CoCreateInstance CLSID %08x -> REGDB_E_CLASSNOTREG\n", d1);
    return 0x80040154u;
}
