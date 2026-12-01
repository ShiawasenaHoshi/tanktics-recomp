#include <stdio.h>
#include <string.h>
#include "recomp.h"
#include "imports.h"
#include "msgq.h"
#include "platform.h"
#include "loader.h"

typedef struct { char cls[64]; uint32_t wndproc; int32_t x, y, w, h; uint32_t style, exstyle; int alive, created; } Wnd;
static Wnd wnd;
static char cls_name[64];
static uint32_t cls_wndproc;

static uint32_t send(CPU *c, uint32_t msg, uint32_t wp, uint32_t lp) {
    uint32_t a[4] = {GUEST_HWND, msg, wp, lp};
    return guest_call(c, wnd.wndproc, 4, a, 0);
}

static void pump(CPU *c) { plat_pump(); timers_run(c); }

static uint32_t RegisterClassA_(CPU *c) {
    uint32_t wc = ARG(0);
    cls_wndproc = MEM32(wc + 4);
    mem_read_block(MEM32(wc + 36), cls_name, 63);
    cls_name[63] = 0;
    return 0xC001;
}
static uint32_t FindWindowA_(CPU *c) { (void)c; return 0; }
static uint32_t CreateWindowExA_(CPU *c) {
    wnd.exstyle = ARG(0); wnd.style = ARG(3);
    wnd.x = (int32_t)ARG(4); wnd.y = (int32_t)ARG(5); wnd.w = (int32_t)ARG(6); wnd.h = (int32_t)ARG(7);
    wnd.wndproc = cls_wndproc; wnd.alive = 1;
    uint32_t cs = hostobj_alloc(48);
    WMEM32(cs + 0, ARG(11)); WMEM32(cs + 4, ARG(10)); WMEM32(cs + 8, ARG(9)); WMEM32(cs + 12, ARG(8)); WMEM32(cs + 16, (uint32_t)wnd.h); WMEM32(cs + 20, (uint32_t)wnd.w);
    WMEM32(cs + 24, (uint32_t)wnd.y); WMEM32(cs + 28, (uint32_t)wnd.x); WMEM32(cs + 32, wnd.style);
    WMEM32(cs + 36, ARG(2)); WMEM32(cs + 40, ARG(1)); WMEM32(cs + 44, wnd.exstyle);
    if (!send(c, 0x0081, 0, cs)) return 0;
    if ((int32_t)send(c, 0x0001, 0, cs) == -1) return 0;
    return GUEST_HWND;
}
static uint32_t DefWindowProcA_(CPU *c) { return ARG(1) == 0x0081 ? 1u : 0u; }
static uint32_t DestroyWindow_(CPU *c) { send(c, 0x0002, 0, 0); wnd.alive = 0; return 1; }
static uint32_t ShowWindow_(CPU *c) {
    send(c, 0x001C, 1, 0);
    send(c, 0x0006, 1, 0);
    send(c, 0x0007, 0, 0);
    return 0;
}
static uint32_t SetWindowPos_(CPU *c) {
    if (!(ARG(6) & 1)) { wnd.w = (int32_t)ARG(4); wnd.h = (int32_t)ARG(5); }
    if (!(ARG(6) & 2)) { wnd.x = (int32_t)ARG(2); wnd.y = (int32_t)ARG(3); }
    return 1;
}
static void put_rect(uint32_t r, int32_t l, int32_t t, int32_t rr, int32_t b) {
    WMEM32(r, (uint32_t)l); WMEM32(r + 4, (uint32_t)t); WMEM32(r + 8, (uint32_t)rr); WMEM32(r + 12, (uint32_t)b);
}
static uint32_t GetWindowRect_(CPU *c) { put_rect(ARG(1), wnd.x, wnd.y, wnd.x + wnd.w, wnd.y + wnd.h); return 1; }
static uint32_t GetClientRect_(CPU *c) { put_rect(ARG(1), 0, 0, wnd.w, wnd.h); return 1; }
static uint32_t ClientToScreen_(CPU *c) {
    uint32_t p = ARG(1);
    WMEM32(p, MEM32(p) + (uint32_t)wnd.x); WMEM32(p + 4, MEM32(p + 4) + (uint32_t)wnd.y);
    return 1;
}
static uint32_t AdjustWindowRectEx_(CPU *c) { (void)c; return 1; }
static uint32_t SetWindowLongA_(CPU *c) {
    uint32_t old = 0;
    if ((int32_t)ARG(1) == -16) { old = wnd.style; wnd.style = ARG(2); }
    else if ((int32_t)ARG(1) == -20) { old = wnd.exstyle; wnd.exstyle = ARG(2); }
    else if ((int32_t)ARG(1) == -4) { old = wnd.wndproc; wnd.wndproc = ARG(2); }
    return old;
}
static uint32_t GetWindowLongA_(CPU *c) {
    int32_t i = (int32_t)ARG(1);
    return i == -16 ? wnd.style : i == -20 ? wnd.exstyle : i == -4 ? wnd.wndproc : 0;
}
static uint32_t GetSystemMetrics_(CPU *c) { uint32_t i = ARG(0); return i == 0 ? 640u : i == 1 ? 480u : 0u; }

static uint32_t PeekMessageA_(CPU *c) { pump(c); return (uint32_t)msgq_peek(ARG(0), ARG(4) & 1u); }
static uint32_t GetMessageA_(CPU *c) {
    for (;;) {
        pump(c);
        if (msgq_peek(ARG(0), 1)) return MEM32(ARG(0) + 4) == 0x0012 ? 0u : 1u;
        plat_wait(timers_next_due_ms());
    }
}
static uint32_t WaitMessage_(CPU *c) {
    for (;;) { pump(c); if (!msgq_empty()) return 1; plat_wait(timers_next_due_ms()); }
}
static uint32_t MsgWaitForMultipleObjects_(CPU *c) {
    uint32_t deadline = plat_ticks() + ARG(3);
    for (;;) {
        pump(c);
        if (!msgq_empty()) return ARG(0);
        if (ARG(3) != 0xffffffffu && (int32_t)(plat_ticks() - deadline) >= 0) return 0x102;
        plat_wait(timers_next_due_ms());
    }
}
static uint32_t TranslateMessage_(CPU *c) {
    uint32_t m = ARG(0);
    if (MEM32(m + 4) == 0x0100) {
        uint32_t vk = MEM32(m + 8);
        if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || vk == ' ' || vk == 13)
            msgq_post(MEM32(m), 0x0102, vk >= 'A' && vk <= 'Z' ? vk + 32 : vk, MEM32(m + 12));
    }
    return 1;
}
static uint32_t DispatchMessageA_(CPU *c) {
    uint32_t m = ARG(0);
    if (!wnd.wndproc) return 0;
    uint32_t a[4] = {MEM32(m), MEM32(m + 4), MEM32(m + 8), MEM32(m + 12)};
    return guest_call(c, wnd.wndproc, 4, a, 0);
}
static uint32_t PostMessageA_(CPU *c) { msgq_post(ARG(0), ARG(1), ARG(2), ARG(3)); return 1; }
static uint32_t PostQuitMessage_(CPU *c) { msgq_post(0, 0x0012, ARG(0), 0); return 0; }
static uint32_t GetCursorPos_(CPU *c) {
    int32_t x, y; uint32_t b;
    plat_mouse(&x, &y, &b);
    WMEM32(ARG(0), (uint32_t)(x + wnd.x)); WMEM32(ARG(0) + 4, (uint32_t)(y + wnd.y));
    return 1;
}
static uint32_t SetCursorPos_(CPU *c) { plat_warp_mouse((int32_t)ARG(0) - wnd.x, (int32_t)ARG(1) - wnd.y); return 1; }
static int vk_to_dik(uint32_t vk) {
    if (vk >= 'A' && vk <= 'Z')
        return (int)(uint8_t)"\x1e\x30\x2e\x20\x12\x21\x22\x23\x17\x24\x25\x26\x32\x31\x18\x19\x10\x13\x1f\x14\x16\x2f\x11\x2d\x15\x2c"[vk - 'A'];
    if (vk >= '0' && vk <= '9')
        return (int)(uint8_t[]){0x0b, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a}[vk - '0'];
    switch (vk) {
    case 0x1b: return 0x01;
    case 0x09: return 0x0f;
    case 0x0d: return 0x1c;
    case 0x20: return 0x39;
    case 0xa2: return 0x1d;
    case 0xa3: return 0x9d;
    case 0x26: return 0xc8;
    case 0x28: return 0xd0;
    case 0x25: return 0xcb;
    case 0x27: return 0xcd;
    case 0x72: return 0x3d;
    default: return 0;
    }
}

/* Win32 SHORT: high bit set → (char) cast gives 0x80; 0x8000 alone has low byte 0. */
static uint32_t GetKeyState_(CPU *c) {
    uint32_t vk = ARG(0) & 0xffu;
    int32_t x, y;
    uint32_t b;
    plat_mouse(&x, &y, &b);
    if (vk == 0x01) return (b & 1) ? 0xffffff80u : 0u;
    if (vk == 0x02) return (b & 2) ? 0xffffff80u : 0u;
    if (vk == 0x04) return (b & 4) ? 0xffffff80u : 0u;
    if (vk == 0x11) {
        const uint8_t *k = plat_keys();
        if ((k[0x1d] & 0x80) || (k[0x9d] & 0x80)) return 0xffffff80u;
        return 0;
    }
    int dik = vk_to_dik(vk);
    if (dik && (plat_keys()[dik] & 0x80)) return 0xffffff80u;
    return 0;
}
static uint32_t SwapMouseButton_(CPU *c) { (void)c; return 0; }
static uint32_t LoadStringA_(CPU *c) {
    char buf[1024];
    uint32_t n = loader_find_resource_string(ARG(1), buf, sizeof buf);
    if (ARG(3) == 0) return 0;
    if (n >= ARG(3)) n = ARG(3) - 1;
    mem_write_block(ARG(2), buf, n);
    WMEM8(ARG(2) + n, 0);
    return n;
}
static uint32_t MessageBoxA_(CPU *c) {
    char t[512] = {0}, cap[128] = {0};
    if (ARG(1)) mem_read_block(ARG(1), t, (mem_strlen(ARG(1)) < 511) ? mem_strlen(ARG(1)) : 511);
    if (ARG(2)) mem_read_block(ARG(2), cap, (mem_strlen(ARG(2)) < 127) ? mem_strlen(ARG(2)) : 127);
    fprintf(stderr, "[MessageBox] %s: %s\n", cap, t);
    return 1;
}
static uint32_t MessageBoxW_(CPU *c) {
    char t[512]; uint32_t i = 0, p = ARG(1);
    while (p && i < 511 && MEM16(p + 2 * i)) { t[i] = (char)MEM16(p + 2 * i); i++; }
    t[i] = 0;
    fprintf(stderr, "[MessageBoxW] %s\n", t);
    return 1;
}

typedef struct { CPU *c; int from_va; uint32_t slot, va_ptr; } FmtArgs;

static uint32_t fmt_next_arg(FmtArgs *fa) {
    if (fa->from_va) return MEM32(fa->va_ptr + 4 * fa->slot++);
    return MEM32(fa->c->ESP + 4u + 4u * fa->slot++);
}

static uint32_t user_format(CPU *c, uint32_t out, uint32_t fmt, FmtArgs *fa) {
    fa->c = c;
    uint32_t o = 0;
    char buf[1024];
    for (uint32_t i = 0; MEM8(fmt + i) && o < sizeof buf - 32; i++) {
        char ch = (char)MEM8(fmt + i);
        if (ch != '%') { buf[o++] = ch; continue; }
        char spec[16] = "%"; int k = 1;
        while (k < 14) { ch = (char)MEM8(fmt + ++i); spec[k++] = ch; if (strchr("sduxXc%", ch)) break; }
        spec[k] = 0;
        if (ch == '%') { buf[o++] = '%'; continue; }
        if (ch == 's') {
            char s[256]; uint32_t a = fmt_next_arg(fa), n = mem_strlen(a);
            if (n > 255) n = 255;
            mem_read_block(a, s, n); s[n] = 0;
            o += (uint32_t)snprintf(buf + o, sizeof buf - o, spec, s);
        } else
            o += (uint32_t)snprintf(buf + o, sizeof buf - o, spec, fmt_next_arg(fa));
    }
    buf[o] = 0;
    mem_write_block(out, buf, o + 1);
    return o;
}

static uint32_t wsprintfA_(CPU *c) {
    FmtArgs fa = { c, 0, 2, 0 };
    return user_format(c, ARG(0), ARG(1), &fa);
}
static uint32_t wvsprintfA_(CPU *c) {
    FmtArgs fa = { c, 1, 0, ARG(2) };
    return user_format(c, ARG(0), ARG(1), &fa);
}

static uint32_t Ret1_(CPU *c) { (void)c; return 1; }
static uint32_t Ret0_(CPU *c) { (void)c; return 0; }
static uint32_t RetHwnd_(CPU *c) { (void)c; return GUEST_HWND; }
static uint32_t SetRect_(CPU *c) { put_rect(ARG(0), (int32_t)ARG(1), (int32_t)ARG(2), (int32_t)ARG(3), (int32_t)ARG(4)); return 1; }
static uint32_t GetDC_(CPU *c) { (void)c; return 0x00010200u; }

static const ImportDef defs[] = {
    {"USER32.dll", "RegisterClassA", RegisterClassA_, 1, STDCALL},
    {"USER32.dll", "FindWindowA", FindWindowA_, 2, STDCALL},
    {"USER32.dll", "CreateWindowExA", CreateWindowExA_, 12, STDCALL},
    {"USER32.dll", "DefWindowProcA", DefWindowProcA_, 4, STDCALL},
    {"USER32.dll", "DestroyWindow", DestroyWindow_, 1, STDCALL},
    {"USER32.dll", "ShowWindow", ShowWindow_, 2, STDCALL},
    {"USER32.dll", "UpdateWindow", Ret1_, 1, STDCALL},
    {"USER32.dll", "BringWindowToTop", Ret1_, 1, STDCALL},
    {"USER32.dll", "SetWindowPos", SetWindowPos_, 7, STDCALL},
    {"USER32.dll", "LockWindowUpdate", Ret1_, 1, STDCALL},
    {"USER32.dll", "SetWindowTextA", Ret1_, 2, STDCALL},
    {"USER32.dll", "SetWindowLongA", SetWindowLongA_, 3, STDCALL},
    {"USER32.dll", "GetWindowLongA", GetWindowLongA_, 2, STDCALL},
    {"USER32.dll", "AdjustWindowRectEx", AdjustWindowRectEx_, 4, STDCALL},
    {"USER32.dll", "GetWindowRect", GetWindowRect_, 2, STDCALL},
    {"USER32.dll", "GetClientRect", GetClientRect_, 2, STDCALL},
    {"USER32.dll", "ClientToScreen", ClientToScreen_, 2, STDCALL},
    {"USER32.dll", "GetSystemMetrics", GetSystemMetrics_, 1, STDCALL},
    {"USER32.dll", "PeekMessageA", PeekMessageA_, 5, STDCALL},
    {"USER32.dll", "GetMessageA", GetMessageA_, 4, STDCALL},
    {"USER32.dll", "WaitMessage", WaitMessage_, 0, STDCALL},
    {"USER32.dll", "MsgWaitForMultipleObjects", MsgWaitForMultipleObjects_, 5, STDCALL},
    {"USER32.dll", "TranslateMessage", TranslateMessage_, 1, STDCALL},
    {"USER32.dll", "DispatchMessageA", DispatchMessageA_, 1, STDCALL},
    {"USER32.dll", "PostMessageA", PostMessageA_, 4, STDCALL},
    {"USER32.dll", "PostQuitMessage", PostQuitMessage_, 1, STDCALL},
    {"USER32.dll", "GetCursorPos", GetCursorPos_, 1, STDCALL},
    {"USER32.dll", "SetCursorPos", SetCursorPos_, 2, STDCALL},
    {"USER32.dll", "SetCapture", RetHwnd_, 1, STDCALL},
    {"USER32.dll", "ReleaseCapture", Ret1_, 0, STDCALL},
    {"USER32.dll", "ShowCursor", Ret0_, 1, STDCALL},
    {"USER32.dll", "SetCursor", Ret0_, 1, STDCALL},
    {"USER32.dll", "LoadCursorFromFileA", Ret0_, 1, STDCALL},
    {"USER32.dll", "LoadIconA", Ret1_, 2, STDCALL},
    {"USER32.dll", "LoadImageA", Ret1_, 6, STDCALL},
    {"USER32.dll", "GetKeyState", GetKeyState_, 1, STDCALL},
    {"USER32.dll", "SwapMouseButton", SwapMouseButton_, 1, STDCALL},
    {"USER32.dll", "SystemParametersInfoA", Ret1_, 4, STDCALL},
    {"USER32.dll", "LoadStringA", LoadStringA_, 4, STDCALL},
    {"USER32.dll", "MessageBoxA", MessageBoxA_, 4, STDCALL},
    {"USER32.dll", "MessageBoxW", MessageBoxW_, 4, STDCALL},
    {"USER32.dll", "wsprintfA", wsprintfA_, 0, CDECL_},
    {"USER32.dll", "wvsprintfA", wvsprintfA_, 3, STDCALL},
    {"USER32.dll", "SetRect", SetRect_, 5, STDCALL},
    {"USER32.dll", "GetDesktopWindow", RetHwnd_, 0, STDCALL},
    {"USER32.dll", "GetDC", GetDC_, 1, STDCALL},
    {"USER32.dll", "ReleaseDC", Ret1_, 2, STDCALL},
    {"USER32.dll", "GetActiveWindow", RetHwnd_, 0, STDCALL},
    {"USER32.dll", "GetLastActivePopup", RetHwnd_, 1, STDCALL},
};

void user32_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }