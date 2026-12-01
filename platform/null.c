#include <time.h>
#include "platform.h"

__attribute__((weak)) void mix_service(void) {}

static uint8_t keys[256];
static uint32_t mbuttons;
static uint32_t sim_frame;

int plat_audio_open(int rate, PlatAudioFill fill, void *ud)
{
    (void)rate;
    (void)fill;
    (void)ud;
    return -1;
}

void plat_audio_close(void) {}

int plat_init(int headless) { (void)headless; return 0; }
void plat_pump(void) { mix_service(); }
void plat_wait(uint32_t ms) { struct timespec ts = { ms / 1000, (long)(ms % 1000) * 1000000L }; nanosleep(&ts, 0); }
uint32_t plat_ticks(void) { struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000); }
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
    case 0x11: case 0xa2: return 0x1d;
    case 0xa3: return 0x9d;
    case 0x72: return 0x3d;
    default: return 0;
    }
}

void plat_test_set_mouse(uint32_t buttons) { mbuttons = buttons; }
void plat_test_set_vk(uint32_t vk, int down) {
    int d = vk_to_dik(vk);
    if (d) keys[d] = down ? 0x80 : 0;
}
void plat_mouse(int32_t *x, int32_t *y, uint32_t *b) { *x = 320; *y = 240; *b = mbuttons; }
void plat_warp_mouse(int32_t x, int32_t y) { (void)x; (void)y; }
const uint8_t *plat_keys(void) { return keys; }
void plat_present8(const uint8_t *p, int pitch, int w, int h, const uint8_t *pal) { (void)p; (void)pitch; (void)w; (void)h; (void)pal; }
void plat_present16(const uint16_t *p, int pitch, int w, int h) { (void)p; (void)pitch; (void)w; (void)h; }
uint32_t plat_frame(void) { return sim_frame; }
void plat_test_advance_frame(void) { sim_frame++; }
void plat_frame_done(void) {}