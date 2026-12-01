#include <string.h>
#include "recomp.h"
#include "msgq.h"
#include "platform.h"
#include "dispatch.h"

typedef struct { uint32_t hwnd, msg, wp, lp, time; } Msg;
static Msg q[256];
static unsigned qh, qt;

void msgq_post(uint32_t hwnd, uint32_t msg, uint32_t wp, uint32_t lp) {
    if (qt - qh >= 256) return;
    q[qt++ % 256] = (Msg){hwnd, msg, wp, lp, plat_ticks()};
}
int msgq_empty(void) { return qh == qt; }

int msgq_peek(uint32_t m, int remove) {
    if (qh == qt) return 0;
    Msg *e = &q[qh % 256];
    int32_t x, y; uint32_t b;
    plat_mouse(&x, &y, &b);
    WMEM32(m, e->hwnd); WMEM32(m + 4, e->msg); WMEM32(m + 8, e->wp); WMEM32(m + 12, e->lp);
    WMEM32(m + 16, e->time); WMEM32(m + 20, (uint32_t)x); WMEM32(m + 24, (uint32_t)y);
    if (remove) qh++;
    return 1;
}

typedef struct { uint32_t id, delay, cb, user, due; int periodic, live; } Timer;
static Timer timers[16];
static uint32_t next_id = 1;
static int in_timer;

uint32_t timer_add(uint32_t delay, uint32_t cb, uint32_t user, int periodic) {
    for (int i = 0; i < 16; i++)
        if (!timers[i].live) {
            timers[i] = (Timer){next_id++, delay ? delay : 1, cb, user, plat_ticks() + (delay ? delay : 1), periodic, 1};
            return timers[i].id;
        }
    return 0;
}
void timer_kill(uint32_t id) { for (int i = 0; i < 16; i++) if (timers[i].id == id) timers[i].live = 0; }

void timers_run(CPU *c) {
    if (in_timer) return;
    in_timer = 1;
    uint32_t now = plat_ticks();
    for (int i = 0; i < 16; i++) {
        Timer *t = &timers[i];
        if (!t->live || (int32_t)(now - t->due) < 0) continue;
        uint32_t args[5] = {t->id, 0, t->user, 0, 0};
        if (t->periodic) t->due = now + t->delay; else t->live = 0;
        guest_call(c, t->cb, 5, args, 0);
    }
    in_timer = 0;
}

uint32_t timers_next_due_ms(void) {
    uint32_t now = plat_ticks(), best = 50;
    for (int i = 0; i < 16; i++)
        if (timers[i].live) { int32_t d = (int32_t)(timers[i].due - now); if (d < 0) d = 0; if ((uint32_t)d < best) best = (uint32_t)d; }
    return best;
}