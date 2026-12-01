#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include "recomp.h"
#include "imports.h"
#include "heap.h"
#include "handles.h"
#include "msgq.h"

uint32_t k32_last_error;
static uint32_t cmdline_a, env_a, tls_used;
static const char *cmdline = "tankEngl.exe";

void k32_set_cmdline(const char *s) { cmdline = s; }

static uint32_t now_ms(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

static uint32_t GetVersion_(CPU *c) { (void)c; return 0xC0000A04u; }
static uint32_t GetVersionExA_(CPU *c) {
    uint32_t p = ARG(0);
    /* dwBuildNumber 0x040A08AE: Win9x кладёт major/minor в старшие 16 бит (4.10), build 2222 (0x08AE) в младшие. */
    WMEM32(p + 4, 4); WMEM32(p + 8, 10); WMEM32(p + 12, 0x040A08AEu); WMEM32(p + 16, 1);
    WMEM8(p + 20, 0);
    return 1;
}
static uint32_t HeapCreate_(CPU *c) { (void)c; return handle_new(H_HEAP, NULL); }
static uint32_t HeapDestroy_(CPU *c) { handle_close(ARG(0)); return 1; }
static uint32_t HeapAlloc_(CPU *c) { return heap_alloc(ARG(2), ARG(1) & 8u); }       /* HEAP_ZERO_MEMORY = 8 */
static uint32_t HeapFree_(CPU *c) { heap_free(ARG(2)); return 1; }
static uint32_t HeapReAlloc_(CPU *c) { return heap_realloc(ARG(2), ARG(3), ARG(1) & 8u); }
static uint32_t HeapSize_(CPU *c) { return heap_size(ARG(2)); }
static uint32_t VirtualAlloc_(CPU *c) {
    uint32_t addr = ARG(0), size = ARG(1) ? ARG(1) : 0x1000u;
    if (addr) {
        mem_open_guest_range(addr, addr + size);
        return addr;
    }
    return vm_alloc(size);
}
static uint32_t VirtualFree_(CPU *c) {
    if (ARG(2) != 0x8000u) return 0;
    (void)vm_release(ARG(0));
    return 1;
}
static uint32_t VirtualProtect_(CPU *c) { if (ARG(3)) WMEM32(ARG(3), 4); return 1; }  /* PAGE_READWRITE */
static uint32_t VirtualQuery_(CPU *c) {
    uint32_t a = ARG(0), m = ARG(1);
    mem_fill(m, 0, 28);
    WMEM32(m, a & ~0xfffu); WMEM32(m + 4, a & ~0xfffu); WMEM32(m + 8, 4); WMEM32(m + 12, 0x1000);
    WMEM32(m + 16, 0x1000); WMEM32(m + 20, 4); WMEM32(m + 24, 0x20000);
    return 28;
}
static uint32_t GlobalAlloc_(CPU *c) { return heap_alloc(ARG(1), ARG(0) & 0x40u); }  /* GMEM_ZEROINIT = 0x40 */
static uint32_t GlobalLock_(CPU *c) { return ARG(0); }
static uint32_t GlobalHandle_(CPU *c) { return ARG(0); }
static uint32_t GlobalFree_(CPU *c) { heap_free(ARG(0)); return 0; }
static uint32_t GlobalMemoryStatus_(CPU *c) {
    uint32_t p = ARG(0);
    WMEM32(p, 32); WMEM32(p + 4, 30); WMEM32(p + 8, 64u << 20); WMEM32(p + 12, 48u << 20);
    WMEM32(p + 16, 128u << 20); WMEM32(p + 20, 120u << 20); WMEM32(p + 24, 2047u << 20); WMEM32(p + 28, 2000u << 20);
    return 0;
}
static uint32_t TlsAlloc_(CPU *c) { (void)c; return tls_used < 64 ? tls_used++ : 0xffffffffu; }
static uint32_t TlsSetValue_(CPU *c) { if (ARG(0) >= 64) return 0; WMEM32(0x10000 + 0xe10 + 4 * ARG(0), ARG(1)); return 1; }
static uint32_t TlsGetValue_(CPU *c) { k32_last_error = 0; return ARG(0) < 64 ? MEM32(0x10000 + 0xe10 + 4 * ARG(0)) : 0; }
static uint32_t TlsFree_(CPU *c) { (void)c; return 1; }
static uint32_t Nop1_(CPU *c) { (void)c; return 1; }
static uint32_t Nop0_(CPU *c) { (void)c; return 0; }
static uint32_t InterlockedIncrement_(CPU *c) { uint32_t v = MEM32(ARG(0)) + 1; WMEM32(ARG(0), v); return v; }
static uint32_t InterlockedDecrement_(CPU *c) { uint32_t v = MEM32(ARG(0)) - 1; WMEM32(ARG(0), v); return v; }
static uint32_t GetStartupInfoA_(CPU *c) { mem_fill(ARG(0), 0, 68); WMEM32(ARG(0), 68); return 0; }
static uint32_t GetCommandLineA_(CPU *c) { (void)c; if (!cmdline_a) cmdline_a = hostobj_strdup(cmdline); return cmdline_a; }
static uint32_t GetEnvironmentStrings_(CPU *c) { (void)c; if (!env_a) env_a = hostobj_alloc(4); return env_a; }
static uint32_t GetACP_(CPU *c) { (void)c; return 1252; }
static uint32_t GetUserDefaultLCID_(CPU *c) { (void)c; return 0x0409u; }
static uint32_t GetOEMCP_(CPU *c) { (void)c; return 437; }
static uint32_t GetCPInfo_(CPU *c) {
    uint32_t p = ARG(1);
    mem_fill(p, 0, 20); WMEM32(p, 1); WMEM8(p + 4, '?');
    return 1;
}
static uint32_t GetStdHandle_(CPU *c) { (void)c; return 0xffffffffu; }
static uint32_t GetFileType_(CPU *c) { return handle_kind(ARG(0)) == H_FILE ? 1u : 0u; }
static uint32_t GetModuleHandleA_(CPU *c) {
    if (!ARG(0)) return 0x400000u;
    char n[64]; mem_read_block(ARG(0), n, 63); n[63] = 0;
    extern uint32_t k32_module_by_name(const char *);
    return k32_module_by_name(n);
}
static uint32_t GetModuleFileNameA_(CPU *c) {
    const char *p = "C:\\TANKTICS\\tankEngl.exe";
    uint32_t n = (uint32_t)strlen(p) + 1;
    if (n > ARG(2)) n = ARG(2);
    mem_write_block(ARG(1), p, n);
    return n - 1;
}
static uint32_t GetLastError_(CPU *c) { (void)c; return k32_last_error; }
static uint32_t SetLastError_(CPU *c) { k32_last_error = ARG(0); return 0; }
static uint32_t ExitProcess_(CPU *c) { fprintf(stderr, "ExitProcess(%u)\n", ARG(0)); exit((int)ARG(0)); }
static uint32_t TerminateProcess_(CPU *c) { fprintf(stderr, "TerminateProcess(%u)\n", ARG(1)); exit((int)ARG(1)); }
static uint32_t FatalAppExitA_(CPU *c) { char m[256]; mem_read_block(ARG(1), m, 255); m[255] = 0; fatal(c, "FatalAppExit: %s", m); }
static uint32_t GetTickCount_(CPU *c) {
    timers_run(c);
    return now_ms();
}
static uint32_t GetCurrentProcess_(CPU *c) { (void)c; return 0xffffffffu; }
static uint32_t GetCurrentThread_(CPU *c) { (void)c; return 0xfffffffeu; }
static uint32_t GetCurrentId_(CPU *c) { (void)c; return 1; }
static uint32_t OutputDebugStringA_(CPU *c) { char m[512]; uint32_t n = mem_strlen(ARG(0)); if (n > 511) n = 511; mem_read_block(ARG(0), m, n); m[n] = 0; fprintf(stderr, "[guest] %s", m); return 0; }
static uint32_t IsBadReadPtr_(CPU *c) { return mem_range_valid(ARG(0), ARG(1)) ? 0 : 1; }
static uint32_t IsBadWritePtr_(CPU *c) { return mem_range_valid(ARG(0), ARG(1)) ? 0 : 1; }
static uint32_t IsBadCodePtr_(CPU *c) { return mem_range_valid(ARG(0), 1) ? 0 : 1; }
static uint32_t GetSystemInfo_(CPU *c) {
    uint32_t p = ARG(0);
    mem_fill(p, 0, 36); WMEM32(p + 4, 0x1000); WMEM32(p + 8, 0x10000); WMEM32(p + 12, 0x7ffeffff);
    WMEM32(p + 16, 1); WMEM32(p + 20, 1); WMEM32(p + 24, 586); WMEM32(p + 28, 0x10000);
    return 0;
}
static uint32_t GetLocalTime_(CPU *c) {
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    uint32_t p = ARG(0);
    WMEM16(p, (uint16_t)(tm.tm_year + 1900)); WMEM16(p + 2, (uint16_t)(tm.tm_mon + 1)); WMEM16(p + 4, (uint16_t)tm.tm_wday);
    WMEM16(p + 6, (uint16_t)tm.tm_mday); WMEM16(p + 8, (uint16_t)tm.tm_hour); WMEM16(p + 10, (uint16_t)tm.tm_min);
    WMEM16(p + 12, (uint16_t)tm.tm_sec); WMEM16(p + 14, 0);
    return 0;
}
static uint32_t GetTimeZoneInformation_(CPU *c) { mem_fill(ARG(0), 0, 172); return 0; }   /* TIME_ZONE_ID_UNKNOWN */
static uint32_t GetLocaleInfoA_(CPU *c) {
    /* LOCALE_IDEFAULTANSICODEPAGE (0x1004) → "1252", иначе пустая строка. */
    const char *v = (ARG(1) & 0xffff) == 0x1004 ? "1252" : "";
    uint32_t n = (uint32_t)strlen(v) + 1;
    if (!ARG(3)) return n;
    if (n > ARG(3)) n = ARG(3);
    mem_write_block(ARG(2), v, n);
    return n;
}
static uint32_t MultiByteToWideChar_(CPU *c) {
    uint32_t src = ARG(2), dst = ARG(4), cap = ARG(5);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = len < 0 ? mem_strlen(src) + 1 : (uint32_t)len;
    if (!cap) return n;
    for (uint32_t i = 0; i < n && i < cap; i++) WMEM16(dst + 2 * i, MEM8(src + i));
    return n < cap ? n : cap;
}
static uint32_t WideCharToMultiByte_(CPU *c) {
    uint32_t src = ARG(2), dst = ARG(4), cap = ARG(5);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = 0;
    if (len < 0) { while (MEM16(src + 2 * n)) n++; n++; } else n = (uint32_t)len;
    if (!cap) return n;
    for (uint32_t i = 0; i < n && i < cap; i++) { uint16_t w = MEM16(src + 2 * i); WMEM8(dst + i, (uint8_t)(w < 256 ? w : '?')); }
    return n < cap ? n : cap;
}
static uint32_t GetStringTypeA_(CPU *c) {     /* (lcid, type, src, len, out) */
    uint32_t src = ARG(2), out = ARG(4);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = len < 0 ? mem_strlen(src) + 1 : (uint32_t)len;
    for (uint32_t i = 0; i < n; i++) {
        uint8_t ch = MEM8(src + i);
        uint16_t t = 0;
        if (ch >= '0' && ch <= '9') t |= 0x4 | 0x80;                  /* C1_DIGIT | C1_XDIGIT */
        if ((ch | 32) >= 'a' && (ch | 32) <= 'z') t |= 0x100 | (ch < 'a' ? 0x1 : 0x2) | (((ch | 32) <= 'f') ? 0x80 : 0);
        if (ch == ' ' || (ch >= 9 && ch <= 13)) t |= 0x8 | (ch == ' ' ? 0x40 : 0);
        if (ch < 32 || ch == 127) t |= 0x20;
        if (ch > 32 && ch < 127 && !(t & 0x104)) t |= 0x10;            /* C1_PUNCT */
        WMEM16(out + 2 * i, t);
    }
    return 1;
}
static uint32_t GetStringTypeW_(CPU *c) {     /* (type, src, len, out) */
    uint32_t src = ARG(1), out = ARG(3);
    int32_t len = (int32_t)ARG(2);
    uint32_t n = 0;
    if (len < 0) { while (MEM16(src + 2 * n)) n++; n++; } else n = (uint32_t)len;
    for (uint32_t i = 0; i < n; i++) {
        uint16_t ch = MEM16(src + 2 * i), t = 0;
        if (ch >= '0' && ch <= '9') t |= 0x84;
        if ((ch | 32) >= 'a' && (ch | 32) <= 'z') t |= 0x100 | (ch < 'a' ? 0x1 : 0x2);
        if (ch == ' ' || (ch >= 9 && ch <= 13)) t |= 0x8;
        if (ch < 32) t |= 0x20;
        WMEM16(out + 2 * i, t);
    }
    return 1;
}
static uint32_t LCMapStringA_(CPU *c) {       /* (lcid, flags, src, srclen, dst, dstlen) */
    uint32_t flags = ARG(1), src = ARG(2), dst = ARG(4), cap = ARG(5);
    int32_t len = (int32_t)ARG(3);
    uint32_t n = len < 0 ? mem_strlen(src) + 1 : (uint32_t)len;
    if (!cap) return n;
    for (uint32_t i = 0; i < n && i < cap; i++) {
        uint8_t ch = MEM8(src + i);
        if ((flags & 0x100) && ch >= 'A' && ch <= 'Z') ch += 32;      /* LCMAP_LOWERCASE */
        if ((flags & 0x200) && ch >= 'a' && ch <= 'z') ch -= 32;      /* LCMAP_UPPERCASE */
        WMEM8(dst + i, ch);
    }
    return n;
}
static uint32_t CompareStringA_(CPU *c) {     /* (lcid, flags, s1, n1, s2, n2) → 1/2/3 */
    uint32_t s1 = ARG(2), s2 = ARG(4);
    int32_t n1 = (int32_t)ARG(3), n2 = (int32_t)ARG(5);
    uint32_t l1 = n1 < 0 ? mem_strlen(s1) : (uint32_t)n1, l2 = n2 < 0 ? mem_strlen(s2) : (uint32_t)n2;
    for (uint32_t i = 0; i < l1 && i < l2; i++) {
        uint8_t a = MEM8(s1 + i), b = MEM8(s2 + i);
        if (ARG(1) & 1) { if (a >= 'A' && a <= 'Z') a += 32; if (b >= 'A' && b <= 'Z') b += 32; }
        if (a != b) return a < b ? 1 : 3;
    }
    return l1 == l2 ? 2 : (l1 < l2 ? 1 : 3);
}
static uint32_t lstrcpyA_(CPU *c) { uint32_t n = mem_strlen(ARG(1)) + 1; char *t = malloc(n); mem_read_block(ARG(1), t, n); mem_write_block(ARG(0), t, n); free(t); return ARG(0); }
static uint32_t lstrcatA_(CPU *c) { uint32_t d = ARG(0) + mem_strlen(ARG(0)); uint32_t n = mem_strlen(ARG(1)) + 1; char *t = malloc(n); mem_read_block(ARG(1), t, n); mem_write_block(d, t, n); free(t); return ARG(0); }
static uint32_t RaiseException_(CPU *c) { fatal(c, "RaiseException(0x%08x)", ARG(0)); }
static uint32_t RtlUnwind_(CPU *c) { fatal(c, "RtlUnwind called"); }
static uint32_t FormatMessageA_(CPU *c) { if (ARG(4) && ARG(5)) WMEM8(ARG(4), 0); return 0; }
static uint32_t LocalFree_(CPU *c) { heap_free(ARG(0)); return 0; }
static uint32_t CreateMutexA_(CPU *c) { (void)c; k32_last_error = 0; return handle_new(H_MUTEX, NULL); }
static uint32_t WaitForSingleObject_(CPU *c) { (void)c; return 0; }       /* WAIT_OBJECT_0 */
static uint32_t SetEnvironmentVariableA_(CPU *c) { (void)c; return 1; }
static uint32_t CreateProcessA_(CPU *c) { (void)c; k32_last_error = 2; return 0; }
static uint32_t Sleep_(CPU *c) { struct timespec ts = { ARG(0) / 1000, (long)(ARG(0) % 1000) * 1000000L }; nanosleep(&ts, NULL); return 0; }

static uint32_t LoadLibraryA_(CPU *c) {
    char n[128]; uint32_t len = mem_strlen(ARG(0)); if (len > 127) len = 127;
    mem_read_block(ARG(0), n, len); n[len] = 0;
    return k32_module_by_name(n);
}
static const char *module_dll(uint32_t h) {
    static const char *names[] = {"KERNEL32.dll", "USER32.dll", "DDRAW.dll", "DINPUT.dll", "DMUSIC.dll", "GDI32.dll", "WINMM.dll"};
    for (unsigned i = 0; i < 7; i++) if (h == 0x0fff0000u - 0x10000u * i) return names[i];
    return NULL;
}
static uint32_t GetProcAddress_(CPU *c) {
    const char *dll = ARG(0) == 0x400000u ? "tankEngl.exe" : module_dll(ARG(0));
    if (!dll || ARG(1) < 0x10000u) return 0;
    char n[128]; uint32_t len = mem_strlen(ARG(1)); if (len > 127) len = 127;
    mem_read_block(ARG(1), n, len); n[len] = 0;
    if (!import_find(dll, n)) return 0;
    return thunk_for_import(dll, n);
}

/* Фиктивные HMODULE для DLL, которые гость грузит динамически. Адреса вне отображённой памяти:
   гость использует их только как ключи для GetProcAddress. */
static const char *k32_mods[] = { "KERNEL32", "USER32", "DDRAW", "DINPUT", "DMUSIC", "GDI32", "WINMM" };

uint32_t k32_module_by_name(const char *n) {
    char base[64];
    size_t k = 0;
    for (; n[k] && n[k] != '.' && k < sizeof base - 1; k++) base[k] = n[k];
    base[k] = 0;
    for (unsigned i = 0; i < sizeof k32_mods / sizeof k32_mods[0]; i++)
        if (!strcasecmp(base, k32_mods[i])) return 0x0fff0000u - 0x10000u * i;
    return 0;
}

static const ImportDef defs[] = {
    {"KERNEL32.dll", "GetVersion", GetVersion_, 0, STDCALL},
    {"KERNEL32.dll", "GetVersionExA", GetVersionExA_, 1, STDCALL},
    {"KERNEL32.dll", "HeapCreate", HeapCreate_, 3, STDCALL},
    {"KERNEL32.dll", "HeapDestroy", HeapDestroy_, 1, STDCALL},
    {"KERNEL32.dll", "HeapAlloc", HeapAlloc_, 3, STDCALL},
    {"KERNEL32.dll", "HeapFree", HeapFree_, 3, STDCALL},
    {"KERNEL32.dll", "HeapReAlloc", HeapReAlloc_, 4, STDCALL},
    {"KERNEL32.dll", "HeapSize", HeapSize_, 3, STDCALL},
    {"KERNEL32.dll", "VirtualAlloc", VirtualAlloc_, 4, STDCALL},
    {"KERNEL32.dll", "VirtualFree", VirtualFree_, 3, STDCALL},
    {"KERNEL32.dll", "VirtualProtect", VirtualProtect_, 4, STDCALL},
    {"KERNEL32.dll", "VirtualQuery", VirtualQuery_, 3, STDCALL},
    {"KERNEL32.dll", "GlobalAlloc", GlobalAlloc_, 2, STDCALL},
    {"KERNEL32.dll", "GlobalLock", GlobalLock_, 1, STDCALL},
    {"KERNEL32.dll", "GlobalHandle", GlobalHandle_, 1, STDCALL},
    {"KERNEL32.dll", "GlobalFree", GlobalFree_, 1, STDCALL},
    {"KERNEL32.dll", "GlobalMemoryStatus", GlobalMemoryStatus_, 1, STDCALL},
    {"KERNEL32.dll", "TlsAlloc", TlsAlloc_, 0, STDCALL},
    {"KERNEL32.dll", "TlsSetValue", TlsSetValue_, 2, STDCALL},
    {"KERNEL32.dll", "TlsGetValue", TlsGetValue_, 1, STDCALL},
    {"KERNEL32.dll", "TlsFree", TlsFree_, 1, STDCALL},
    {"KERNEL32.dll", "InitializeCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "EnterCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "LeaveCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "DeleteCriticalSection", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "InterlockedIncrement", InterlockedIncrement_, 1, STDCALL},
    {"KERNEL32.dll", "InterlockedDecrement", InterlockedDecrement_, 1, STDCALL},
    {"KERNEL32.dll", "GetStartupInfoA", GetStartupInfoA_, 1, STDCALL},
    {"KERNEL32.dll", "GetCommandLineA", GetCommandLineA_, 0, STDCALL},
    {"KERNEL32.dll", "GetEnvironmentStrings", GetEnvironmentStrings_, 0, STDCALL},
    {"KERNEL32.dll", "GetEnvironmentStringsW", Nop0_, 0, STDCALL},
    {"KERNEL32.dll", "FreeEnvironmentStringsA", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "FreeEnvironmentStringsW", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "GetACP", GetACP_, 0, STDCALL},
    {"KERNEL32.dll", "GetOEMCP", GetOEMCP_, 0, STDCALL},
    {"KERNEL32.dll", "GetCPInfo", GetCPInfo_, 2, STDCALL},
    {"KERNEL32.dll", "GetStdHandle", GetStdHandle_, 1, STDCALL},
    {"KERNEL32.dll", "GetFileType", GetFileType_, 1, STDCALL},
    {"KERNEL32.dll", "SetHandleCount", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "SetStdHandle", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "GetModuleHandleA", GetModuleHandleA_, 1, STDCALL},
    {"KERNEL32.dll", "GetModuleFileNameA", GetModuleFileNameA_, 3, STDCALL},
    {"KERNEL32.dll", "GetLastError", GetLastError_, 0, STDCALL},
    {"KERNEL32.dll", "SetLastError", SetLastError_, 1, STDCALL},
    {"KERNEL32.dll", "ExitProcess", ExitProcess_, 1, STDCALL},
    {"KERNEL32.dll", "TerminateProcess", TerminateProcess_, 2, STDCALL},
    {"KERNEL32.dll", "FatalAppExitA", FatalAppExitA_, 2, STDCALL},
    {"KERNEL32.dll", "SetUnhandledExceptionFilter", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "UnhandledExceptionFilter", Nop0_, 1, STDCALL},
    {"KERNEL32.dll", "SetConsoleCtrlHandler", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "SetPriorityClass", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "GetTickCount", GetTickCount_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentProcess", GetCurrentProcess_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentThread", GetCurrentThread_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentThreadId", GetCurrentId_, 0, STDCALL},
    {"KERNEL32.dll", "GetCurrentProcessId", GetCurrentId_, 0, STDCALL},
    {"KERNEL32.dll", "OutputDebugStringA", OutputDebugStringA_, 1, STDCALL},
    {"KERNEL32.dll", "IsBadReadPtr", IsBadReadPtr_, 2, STDCALL},
    {"KERNEL32.dll", "IsBadWritePtr", IsBadWritePtr_, 2, STDCALL},
    {"KERNEL32.dll", "IsBadCodePtr", IsBadCodePtr_, 1, STDCALL},
    {"KERNEL32.dll", "GetSystemInfo", GetSystemInfo_, 1, STDCALL},
    {"KERNEL32.dll", "GetLocalTime", GetLocalTime_, 1, STDCALL},
    {"KERNEL32.dll", "GetTimeZoneInformation", GetTimeZoneInformation_, 1, STDCALL},
    {"KERNEL32.dll", "GetLocaleInfoA", GetLocaleInfoA_, 4, STDCALL},
    {"KERNEL32.dll", "GetLocaleInfoW", Nop0_, 4, STDCALL},
    {"KERNEL32.dll", "GetUserDefaultLCID", GetUserDefaultLCID_, 0, STDCALL},
    {"KERNEL32.dll", "IsValidLocale", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "IsValidCodePage", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "EnumSystemLocalesA", Nop1_, 2, STDCALL},
    {"KERNEL32.dll", "MultiByteToWideChar", MultiByteToWideChar_, 6, STDCALL},
    {"KERNEL32.dll", "WideCharToMultiByte", WideCharToMultiByte_, 8, STDCALL},
    {"KERNEL32.dll", "GetStringTypeA", GetStringTypeA_, 5, STDCALL},
    {"KERNEL32.dll", "GetStringTypeW", GetStringTypeW_, 4, STDCALL},
    {"KERNEL32.dll", "LCMapStringA", LCMapStringA_, 6, STDCALL},
    {"KERNEL32.dll", "LCMapStringW", Nop0_, 6, STDCALL},
    {"KERNEL32.dll", "CompareStringA", CompareStringA_, 6, STDCALL},
    {"KERNEL32.dll", "CompareStringW", Nop0_, 6, STDCALL},
    {"KERNEL32.dll", "lstrcpyA", lstrcpyA_, 2, STDCALL},
    {"KERNEL32.dll", "lstrcatA", lstrcatA_, 2, STDCALL},
    {"KERNEL32.dll", "RaiseException", RaiseException_, 4, STDCALL},
    {"KERNEL32.dll", "RtlUnwind", RtlUnwind_, 4, STDCALL},
    {"KERNEL32.dll", "FormatMessageA", FormatMessageA_, 7, STDCALL},
    {"KERNEL32.dll", "LocalFree", LocalFree_, 1, STDCALL},
    {"KERNEL32.dll", "CreateMutexA", CreateMutexA_, 3, STDCALL},
    {"KERNEL32.dll", "ReleaseMutex", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "WaitForSingleObject", WaitForSingleObject_, 2, STDCALL},
    {"KERNEL32.dll", "SetEnvironmentVariableA", SetEnvironmentVariableA_, 2, STDCALL},
    {"KERNEL32.dll", "CreateProcessA", CreateProcessA_, 10, STDCALL},
    {"KERNEL32.dll", "Sleep", Sleep_, 1, STDCALL},
    {"KERNEL32.dll", "LoadLibraryA", LoadLibraryA_, 1, STDCALL},
    {"KERNEL32.dll", "FreeLibrary", Nop1_, 1, STDCALL},
    {"KERNEL32.dll", "GetProcAddress", GetProcAddress_, 2, STDCALL},
};

void kernel32_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }