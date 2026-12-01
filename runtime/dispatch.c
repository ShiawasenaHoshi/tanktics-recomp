#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "recomp.h"
#include "imports.h"
#include "trace.h"
#include "platform.h"

typedef struct { char label[64]; HostFn fn; uint8_t nargs, conv; } Thunk;
static Thunk thunks[4096];
static unsigned thunk_n = 1;                 /* 0 зарезервирован под GUEST_RETURN */

typedef struct { uint32_t addr; GuestFnPtr fn; } Override;
static Override overrides[256];
static unsigned override_n;

uint32_t thunk_new(const char *label, HostFn fn, uint8_t nargs, uint8_t conv) {
    if (thunk_n >= sizeof thunks / sizeof thunks[0]) { fprintf(stderr, "too many thunks\n"); abort(); }
    Thunk *t = &thunks[thunk_n];
    snprintf(t->label, sizeof t->label, "%s", label);
    t->fn = fn; t->nargs = nargs; t->conv = conv;
    return GUEST_RETURN + 16u * thunk_n++;
}

uint32_t thunk_for_import(const char *dll, const char *name) {
    char label[64];
    snprintf(label, sizeof label, "%s!%s", dll, name);
    for (unsigned i = 1; i < thunk_n; i++)
        if (!strcasecmp(thunks[i].label, label)) return GUEST_RETURN + 16u * i;
    const ImportDef *d = import_find(dll, name);
    return thunk_new(label, d ? d->fn : NULL, d ? d->nargs : 0, d ? d->conv : STDCALL);
}

void override_add(uint32_t addr, GuestFnPtr fn) {
    if (override_n >= sizeof overrides / sizeof overrides[0])
        fatal(NULL, "too many overrides");
    overrides[override_n].addr = addr;
    overrides[override_n++].fn = fn;
}

static void run_thunk(CPU *c, uint32_t addr) {
    uint32_t i = (addr - GUEST_RETURN) / 16u;
    if (addr == GUEST_RETURN || i >= thunk_n || (addr & 15u)) fatal(c, "dispatch to bad thunk 0x%08x", addr);
    Thunk *t = &thunks[i];
    if (!t->fn) fatal(c, "unimplemented: %s", t->label);
    diag_note_import(t->label);
    if (trace_imports_active() && !trace_imports_skip(t->label))
        fprintf(stderr, "[imp] %s\n", t->label);
    uint32_t r = t->fn(c);
    c->EAX = r;
    c->ESP += 4u + (t->conv == STDCALL ? 4u * t->nargs : 0u);
}

void dispatch(CPU *c, uint32_t addr) {
    if (addr >= GUEST_RETURN) { run_thunk(c, addr); return; }
    for (unsigned i = 0; i < override_n; i++)
        if (overrides[i].addr == addr) { overrides[i].fn(c); return; }
    unsigned lo = 0, hi = g_guest_fn_count;
    while (lo < hi) {
        unsigned mid = (lo + hi) / 2;
        if (g_guest_fns[mid].addr < addr) lo = mid + 1; else hi = mid;
    }
    if (lo < g_guest_fn_count && g_guest_fns[lo].addr == addr) { g_guest_fns[lo].fn(c); return; }
    FILE *f = fopen("re/missing_entries.txt", "a");
    if (f) { fprintf(f, "0x%08x\n", addr); fclose(f); }
    fatal(c, "dispatch: no function at 0x%08x (added to re/missing_entries.txt)", addr);
}

uint32_t guest_call(CPU *c, uint32_t fn, int argc, const uint32_t *args, int cdecl) {
    uint32_t esp0 = c->ESP;
    for (int i = argc - 1; i >= 0; i--) { c->ESP -= 4; WMEM32(c->ESP, args[i]); }
    c->ESP -= 4; WMEM32(c->ESP, GUEST_RETURN);
    dispatch(c, fn);
    if (cdecl) c->ESP = esp0;
    else if (c->ESP != esp0) fatal(c, "guest_call 0x%08x: ESP 0x%08x != 0x%08x after stdcall", fn, c->ESP, esp0);
    return c->EAX;
}