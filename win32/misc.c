#include <stdio.h>
#include <string.h>
#include "recomp.h"
#include "imports.h"
#include "msgq.h"
#include "platform.h"
#include "diag.h"
#include "com.h"

static uint32_t Ret0_(CPU *c) { (void)c; return 0; }
static uint32_t Ret1_(CPU *c) { (void)c; return 1; }
static uint32_t GetDeviceCaps_(CPU *c) {
    switch (ARG(1)) { case 8: return 640; case 10: return 480; case 12: return 8; case 14: return 1; default: return 0; }
}
static uint32_t RegNotFound_(CPU *c) { (void)c; return 2; }
static uint32_t RegCreateKeyExA_(CPU *c) { if (ARG(7)) WMEM32(ARG(7), 0x80001000u); if (ARG(8)) WMEM32(ARG(8), 1); return 0; }
static uint32_t timeSetEvent_(CPU *c) { return timer_add(ARG(0), ARG(2), ARG(3), ARG(4) & 1u); }
static uint32_t timeKillEvent_(CPU *c) { timer_kill(ARG(0)); return 0; }
static uint32_t timeGetTime_(CPU *c) {
    timers_run(c);
    return plat_ticks();
}
static uint32_t joyGetDevCapsA_(CPU *c) { (void)c; return 167; }
static uint32_t CoCreateInstance_(CPU *c) { return com_create_instance(c, ARG(0), ARG(3), ARG(4)); }

static const ImportDef defs[] = {
    {"GDI32.dll", "GetDeviceCaps", GetDeviceCaps_, 2, STDCALL},
    {"GDI32.dll", "GetStockObject", Ret1_, 1, STDCALL},
    {"GDI32.dll", "CreateCompatibleDC", Ret1_, 1, STDCALL},
    {"GDI32.dll", "SelectObject", Ret1_, 2, STDCALL},
    {"GDI32.dll", "DeleteDC", Ret1_, 1, STDCALL},
    {"GDI32.dll", "DeleteObject", Ret1_, 1, STDCALL},
    {"GDI32.dll", "BitBlt", Ret1_, 9, STDCALL},
    {"ADVAPI32.dll", "RegOpenKeyExA", RegNotFound_, 5, STDCALL},
    {"ADVAPI32.dll", "RegOpenKeyA", RegNotFound_, 3, STDCALL},
    {"ADVAPI32.dll", "RegQueryValueExA", RegNotFound_, 6, STDCALL},
    {"ADVAPI32.dll", "RegQueryInfoKeyA", RegNotFound_, 12, STDCALL},
    {"ADVAPI32.dll", "RegEnumKeyExA", RegNotFound_, 8, STDCALL},
    {"ADVAPI32.dll", "RegEnumValueA", RegNotFound_, 8, STDCALL},
    {"ADVAPI32.dll", "RegCreateKeyExA", RegCreateKeyExA_, 9, STDCALL},
    {"ADVAPI32.dll", "RegSetValueExA", Ret0_, 6, STDCALL},
    {"ADVAPI32.dll", "RegCloseKey", Ret0_, 1, STDCALL},
    {"WINMM.dll", "timeSetEvent", timeSetEvent_, 5, STDCALL},
    {"WINMM.dll", "timeKillEvent", timeKillEvent_, 1, STDCALL},
    {"WINMM.dll", "timeBeginPeriod", Ret0_, 1, STDCALL},
    {"WINMM.dll", "timeEndPeriod", Ret0_, 1, STDCALL},
    {"WINMM.dll", "timeGetTime", timeGetTime_, 0, STDCALL},
    {"WINMM.dll", "joyGetDevCapsA", joyGetDevCapsA_, 3, STDCALL},
    {"ole32.dll", "CoInitialize", Ret0_, 1, STDCALL},
    {"ole32.dll", "CoUninitialize", Ret0_, 0, STDCALL},
    {"ole32.dll", "CoCreateInstance", CoCreateInstance_, 5, STDCALL},
};

void misc_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }