#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp.h"

int g_check_returns = 1;
int g_trace_calls = 0;
static uint32_t shadow[4096];
static int shadow_n;
static const char *recent_imports[32];
static unsigned recent_n;
static CPU *g_cpu;
static diag_fatal_hook_fn fatal_hook;

void diag_set_fatal_hook(diag_fatal_hook_fn fn) { fatal_hook = fn; }

void diag_enter(uint32_t fn) {
    if (shadow_n < 4096) shadow[shadow_n] = fn;
    shadow_n++;
    if (g_trace_calls) fprintf(stderr, "%*s> 0x%08x\n", shadow_n > 60 ? 60 : shadow_n, "", fn);
}
void diag_leave(void) { if (shadow_n > 0) shadow_n--; }
void diag_note_import(const char *name) { recent_imports[recent_n++ % 32] = name; }

static void dump(CPU *c) {
    if (c) fprintf(stderr, "EAX=%08x ECX=%08x EDX=%08x EBX=%08x ESP=%08x EBP=%08x ESI=%08x EDI=%08x\n",
                   c->EAX, c->ECX, c->EDX, c->EBX, c->ESP, c->EBP, c->ESI, c->EDI);
    fprintf(stderr, "guest call stack (innermost last):\n");
    int from = shadow_n > 24 ? shadow_n - 24 : 0;
    for (int i = from; i < shadow_n && i < 4096; i++) fprintf(stderr, "  0x%08x\n", shadow[i]);
    fprintf(stderr, "recent imports:\n");
    for (unsigned i = recent_n > 32 ? recent_n - 32 : 0; i < recent_n; i++) fprintf(stderr, "  %s\n", recent_imports[i % 32]);
}

void fatal(CPU *c, const char *fmt, ...) {
    char msg[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(msg, sizeof msg, fmt, ap);
    va_end(ap);
    fprintf(stderr, "\nFATAL: %s\n", msg);
    if (fatal_hook) fatal_hook(msg);
    dump(c ? c : g_cpu);
    abort();
}

void diag_ret_mismatch(CPU *c, uint32_t got, uint32_t expected) {
    fatal(c, "return address mismatch: popped 0x%08x, entry had 0x%08x", got, expected);
}

static void on_signal(int sig, siginfo_t *si, void *uc) {
    (void)uc;
    uint32_t g = mem_host_to_guest(si->si_addr);
    signal(SIGABRT, SIG_DFL);
    signal(SIGSEGV, SIG_DFL);
    signal(SIGBUS, SIG_DFL);
    fatal(g_cpu, "signal %d at host %p (guest 0x%08x)", sig, si->si_addr, g);
}

void diag_install_signal_handlers(CPU *c) {
    g_cpu = c;
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = on_signal;
    sa.sa_flags = SA_SIGINFO;
    sigaction(SIGSEGV, &sa, NULL);
    sigaction(SIGBUS, &sa, NULL);
}