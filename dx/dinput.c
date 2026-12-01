#include <stdio.h>
#include <stdlib.h>
#include "com.h"
#include "platform.h"

#define MAKEDIPROP(x) (0x80000000u | ((uint32_t)(x) & 0xffffu))
#define DIGDD_PEEK      1u
#define DI_BUFFEROVERFLOW 1u

typedef struct { int is_mouse; int32_t lastx, lasty; unsigned bufsize; } Device;
typedef struct DInput { char _; } DInput;

static uint32_t vt_di, vt_di2, vt_dev, vt_dev2;

static const uint8_t IID_IUnknown[8] = {0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46};

static int di_iid(uint32_t g, uint32_t d1, uint16_t d2) {
    return MEM32(g) == d1 && MEM16(g + 4) == d2 && MEM16(g + 6) == 0x11cf;
}

static uint32_t Ok(CPU *c) { (void)c; return 0; }
static uint32_t Unsupported(CPU *c) { (void)c; return 0x80004001u; }
/* Poll: DI_NOEFFECT (1) — опрос не нужен (DirectInput device docs). */
static uint32_t Dev_Poll(CPU *c) { (void)c; return 1; }

static void free_device(void *p) { free(p); }
static void free_dinput(void *p) { free(p); }
static uint32_t Dev_AddRef(CPU *c) { return com_iface_addref(ARG(0)); }
static uint32_t Dev_Release(CPU *c) { return com_iface_release(ARG(0), free_device); }
static uint32_t DI_AddRef(CPU *c) { return com_iface_addref(ARG(0)); }
static uint32_t DI_Release(CPU *c) { return com_iface_release(ARG(0), free_dinput); }

static int inp_dev(Device *d) { return d->is_mouse ? PLAT_INP_MOUSE : PLAT_INP_KEYBOARD; }

static uint32_t Dev_GetForceFeedbackState(CPU *c) {
    uint32_t out = ARG(1);
    if (out) WMEM32(out, 0);
    return 0x80004001u;
}

static uint32_t Dev_SetProperty(CPU *c) {
    Device *d = THIS_HOST(Device);
    uint32_t guid = ARG(1), pdiph = ARG(2);
    if (guid < 0x10000u || pdiph < 0x10000u) return 0;
    if (MEM32(guid) != MAKEDIPROP(1)) return 0;
    if (MEM32(pdiph) < 20) return 0;
    uint32_t sz = MEM32(pdiph + 16);
    if (sz < 16) sz = 16;
    d->bufsize = sz;
    plat_input_set_capacity(inp_dev(d), sz);
    return 0;
}

static uint32_t Dev_GetDeviceState(CPU *c) {
    Device *d = THIS_HOST(Device);
    uint32_t n = ARG(1), out = ARG(2);
    if (d->is_mouse) {
        int32_t x, y;
        uint32_t b;
        plat_mouse(&x, &y, &b);
        mem_fill(out, 0, n);
        plat_mouse_note_relative(x - d->lastx, y - d->lasty);
        d->lastx = x;
        d->lasty = y;
        WMEM32(out, (uint32_t)plat_mouse_take_axis(0));
        WMEM32(out + 4, (uint32_t)plat_mouse_take_axis(1));
        if (n >= 16) {
            WMEM8(out + 12, (b & 1) ? 0x80 : 0);
            WMEM8(out + 13, (b & 2) ? 0x80 : 0);
        }
    } else {
        mem_write_block(out, plat_keys(), n < 256 ? n : 256);
    }
    return 0;
}

static void write_obj(uint32_t dst, uint32_t cb, const PlatInputEvent *e) {
    if (cb < 16) cb = 16;
    WMEM32(dst, e->ofs);
    WMEM32(dst + 4, e->data);
    WMEM32(dst + 8, e->time);
    WMEM32(dst + 12, e->seq);
    if (cb > 16) mem_fill(dst + 16, 0, cb - 16);
}

static uint32_t Dev_GetDeviceData(CPU *c) {
    Device *d = THIS_HOST(Device);
    uint32_t cb = ARG(1), rgdod = ARG(2), pin = ARG(3), flags = ARG(4);
    int dev = inp_dev(d);
    if (!pin) return 0x80004003u;
    uint32_t cap = MEM32(pin);
    int peek = (flags & DIGDD_PEEK) != 0;
    int overflow = plat_input_overflow(dev);

    if (rgdod == 0 && cap == 0xffffffffu) {
        WMEM32(pin, plat_input_count(dev));
        if (!peek) {
            PlatInputEvent tmp;
            while (plat_input_pop(dev, &tmp))
                ;
        }
        return overflow ? DI_BUFFEROVERFLOW : 0;
    }
    if (!rgdod) return 0x80004003u;

    unsigned avail = plat_input_count(dev);
    uint32_t n = cap < avail ? cap : (uint32_t)avail;
    for (uint32_t i = 0; i < n; i++) {
        PlatInputEvent ev;
        if (peek) {
            if (!plat_input_peek(dev, (int)i, &ev)) break;
        } else {
            if (!plat_input_pop(dev, &ev)) break;
        }
        write_obj(rgdod + i * cb, cb, &ev);
    }
    WMEM32(pin, n);
    if (overflow) plat_input_clear_overflow(dev);
    return overflow ? DI_BUFFEROVERFLOW : 0;
}

static uint32_t Dev_QI(CPU *c) {
    Device *d = THIS_HOST(Device);
    uint32_t iid = ARG(1), out = ARG(2);
    if (guid_eq(iid, 0, 0, 0, IID_IUnknown) || di_iid(iid, 0x5944e680u, 0xc92e)) {
        WMEM32(out, com_object(vt_dev, d));
        return 0;
    }
    if (di_iid(iid, 0x5944e682u, 0xc92e)) {
        WMEM32(out, com_object(vt_dev2, d));
        return 0;
    }
    WMEM32(out, 0);
    fprintf(stderr, "[dinput] QI %08x -> E_NOINTERFACE\n", MEM32(iid));
    return 0x80004002u;
}

static const Method m_dev[] = {
    {"QueryInterface", Dev_QI, 3}, {"AddRef", Dev_AddRef, 1}, {"Release", Dev_Release, 1},
    {"GetCapabilities", Ok, 2}, {"EnumObjects", Ok, 4}, {"GetProperty", Ok, 3}, {"SetProperty", Dev_SetProperty, 3},
    {"Acquire", Ok, 1}, {"Unacquire", Ok, 1}, {"GetDeviceState", Dev_GetDeviceState, 3},
    {"GetDeviceData", Dev_GetDeviceData, 5}, {"SetDataFormat", Ok, 2}, {"SetEventNotification", Ok, 2},
    {"SetCooperativeLevel", Ok, 3}, {"GetObjectInfo", Ok, 4}, {"GetDeviceInfo", Ok, 2}, {"RunControlPanel", Ok, 3},
    {"Initialize", Ok, 4},
};
static const Method m_dev2[] = {
    {"QueryInterface", Dev_QI, 3}, {"AddRef", Dev_AddRef, 1}, {"Release", Dev_Release, 1},
    {"GetCapabilities", Ok, 2}, {"EnumObjects", Ok, 4}, {"GetProperty", Ok, 3}, {"SetProperty", Dev_SetProperty, 3},
    {"Acquire", Ok, 1}, {"Unacquire", Ok, 1}, {"GetDeviceState", Dev_GetDeviceState, 3},
    {"GetDeviceData", Dev_GetDeviceData, 5}, {"SetDataFormat", Ok, 2}, {"SetEventNotification", Ok, 2},
    {"SetCooperativeLevel", Ok, 3}, {"GetObjectInfo", Ok, 4}, {"GetDeviceInfo", Ok, 2}, {"RunControlPanel", Ok, 3},
    {"Initialize", Ok, 4},
    {"CreateEffect", Unsupported, 5}, {"EnumEffects", Unsupported, 4}, {"GetEffectInfo", Unsupported, 3},
    {"GetForceFeedbackState", Dev_GetForceFeedbackState, 2}, {"SendForceFeedbackCommand", Unsupported, 2},
    {"EnumCreatedEffectObjects", Unsupported, 4}, {"Escape", Unsupported, 2},
    {"Poll", Dev_Poll, 1}, {"SendDeviceData", Unsupported, 5},
};

static uint32_t DI_FindDevice(CPU *c) { (void)c; return 0x80040154u; }

static uint32_t DI_QI(CPU *c) {
    DInput *di = THIS_HOST(DInput);
    uint32_t iid = ARG(1), out = ARG(2);
    if (guid_eq(iid, 0, 0, 0, IID_IUnknown) || di_iid(iid, 0x89521360u, 0xaa8a)) {
        WMEM32(out, ARG(0));
        com_iface_addref(ARG(0));
        return 0;
    }
    if (di_iid(iid, 0x5944e662u, 0xc92e)) {
        WMEM32(out, com_object(vt_di2, di));
        return 0;
    }
    WMEM32(out, 0);
    fprintf(stderr, "[dinput] QI %08x -> E_NOINTERFACE\n", MEM32(iid));
    return 0x80004002u;
}

static uint32_t DI_CreateDevice(CPU *c) {
    Device *d = calloc(1, sizeof *d);
    d->bufsize = 16;
    d->is_mouse = MEM32(ARG(1)) == 0x6f1d2b60u;
    if (d->is_mouse) {
        uint32_t b;
        plat_mouse(&d->lastx, &d->lasty, &b);
    }
    WMEM32(ARG(2), com_object(d->is_mouse ? vt_dev2 : vt_dev, d));
    return 0;
}

static const Method m_di[] = {
    {"QueryInterface", DI_QI, 3}, {"AddRef", DI_AddRef, 1}, {"Release", DI_Release, 1},
    {"CreateDevice", DI_CreateDevice, 4}, {"EnumDevices", Ok, 5}, {"GetDeviceStatus", Ok, 2},
    {"RunControlPanel", Ok, 3}, {"Initialize", Ok, 3},
};
static const Method m_di2[] = {
    {"QueryInterface", DI_QI, 3}, {"AddRef", DI_AddRef, 1}, {"Release", DI_Release, 1},
    {"CreateDevice", DI_CreateDevice, 4}, {"EnumDevices", Ok, 5}, {"GetDeviceStatus", Ok, 2},
    {"RunControlPanel", Ok, 3}, {"Initialize", Ok, 3},
    {"FindDevice", DI_FindDevice, 4},
};

static void init_vtables(void) {
    if (vt_di) return;
    vt_di = com_vtable("IDirectInputA", m_di, sizeof m_di / sizeof m_di[0]);
    vt_di2 = com_vtable("IDirectInput2A", m_di2, sizeof m_di2 / sizeof m_di2[0]);
    vt_dev = com_vtable("IDirectInputDeviceA", m_dev, sizeof m_dev / sizeof m_dev[0]);
    vt_dev2 = com_vtable("IDirectInputDevice2A", m_dev2, sizeof m_dev2 / sizeof m_dev2[0]);
}

uint32_t dinput_create(void) {
    init_vtables();
    DInput *di = calloc(1, sizeof *di);
    return com_object(vt_di, di);
}

static uint32_t DirectInputCreateA_(CPU *c) {
    init_vtables();
    WMEM32(ARG(2), dinput_create());
    return 0;
}
static const ImportDef defs[] = { {"DINPUT.dll", "DirectInputCreateA", DirectInputCreateA_, 4, STDCALL} };
void dinput_register(void) { imports_register(defs, 1); }