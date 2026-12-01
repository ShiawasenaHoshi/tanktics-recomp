#include <stdint.h>
#include <stdio.h>
#include "hires/hires.h"
#include "dispatch.h"
#include "funcs.h"

static int wide_installed;
static int wide_logged;

/* Run fn with view+0x18 (screen width) = W: the callee derives the window from it. */
static void with_screen_w(CPU *c, void (*fn)(CPU *)) {
    uint32_t view = hires_view();
    uint16_t saved = MEM16(view + 0x18u);
    WMEM16(view + 0x18, (uint16_t)g_hires.out_w);
    fn(c);
    WMEM16(view + 0x18, saved);
}

/* Recon row 1: the view is built with literal 736/464/639; widen after the call. */
static void ov_00447bf0(CPU *c) {
    f_00447bf0(c);
    uint32_t view = hires_view();
    int extra = g_hires.out_w - 640;
    WMEM16(view + 0x1c, (uint16_t)g_hires.ext_w);
    WMEM16(view + 0x14, (uint16_t)((int16_t)MEM16(view + 0x14u) + extra));
    WMEM16(view + 0x12, (uint16_t)(g_hires.out_w - 1));
    if (!wide_logged) {
        wide_logged = 1;
        fprintf(stderr, "[wide] view +0x14=%d +0x1c=%d +0x12=%d\n",
                (int16_t)MEM16(view + 0x14u), (int16_t)MEM16(view + 0x1cu),
                (int16_t)MEM16(view + 0x12u));
    }
}

/* Recon row 2: panel show/hide recomputes the window from +0x18. */
static void ov_00447f20(CPU *c) {
    with_screen_w(c, f_00447f20);
    WMEM16(hires_view() + 0x12, (uint16_t)(g_hires.out_w - 1));
}

/* Recon row 4: region tests against +0x18 - border. */
static void ov_00448340(CPU *c) { with_screen_w(c, f_00448340); }

/* Water visibility pre-pass (0x40a820, called first by 0x46a600): its right/bottom bounds come from
   +0x18/+0x1a (screen size), which stay 640x480, so water was culled beyond the original window. */
static void ov_0040a820(CPU *c) { with_screen_w(c, f_0040a820); }

/* Recon row 5: 3D world window. Scale X so pixels per world unit match the 736 extent.
   The x1/x2 stack args are immediate pushes in 0x4059a0 (the only caller) and dead after the call. */
static void ov_00405830(CPU *c) {
    uint32_t p0 = c->ESP + 4u, p1 = c->ESP + 8u;
    int64_t num = g_hires.ext_w - 1, den = 735;
    int32_t x1 = (int32_t)MEM32(p0), x2 = (int32_t)MEM32(p1);
    WMEM32(p0, (uint32_t)(int32_t)((int64_t)x1 * num / den));
    WMEM32(p1, (uint32_t)(int32_t)((int64_t)x2 * num / den));
    f_00405830(c);
}

void hires_wide_install(void) {
    if (wide_installed)
        return;
    wide_installed = 1;
    override_add(0x447bf0u, ov_00447bf0);
    override_add(0x447f20u, ov_00447f20);
    override_add(0x448340u, ov_00448340);
    override_add(0x40a820u, ov_0040a820);
    override_add(0x405830u, ov_00405830);
}
