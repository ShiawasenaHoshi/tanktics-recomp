#include <string.h>
#include "test.h"
#include "hires/hires.h"

static uint8_t scr[640 * 480], world[944 * 464], out[1120 * 480];

static uint8_t S(int x, int y) { return (uint8_t)((x * 7 + y) & 0xff); }
static uint8_t W(int x, int y) { return (uint8_t)(((x + 3 * y) & 0x7f) | 0x80); }

int main(void) {
    for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) scr[y * 640 + x] = S(x, y);
    for (int y = 0; y < 464; y++) for (int x = 0; x < 944; x++) world[y * 944 + x] = W(x, y);

    /* identity at 640: window 464 wide */
    HiresWin w640 = {1, 168, 8, 464, 464, 8};
    hires_compose(scr, 640, &w640, world, 640, out);
    /* world has pitch w; for the identity case use the first 464 columns */
    for (int y = 0; y < 480; y++) for (int x = 0; x < 640; x++) {
        uint8_t e = S(x, y);
        if (y >= 8 && y < 472 && x >= 168 && x < 632) e = world[(y - 8) * 464 + (x - 168)];
        if (out[y * 640 + x] != e) { CHECK_EQ(out[y * 640 + x], e); y = 480; break; }
    }

    uint8_t wl[944 * 464];
    for (int y = 0; y < 464; y++) for (int x = 0; x < 944; x++) wl[y * 944 + x] = W(x, y);
    HiresWin w = {1, 168, 8, 944, 464, 8};
    hires_compose(scr, 640, &w, wl, 1120, out);
    CHECK_EQ(out[50 * 1120 + 100], S(100, 50));
    CHECK_EQ(out[50 * 1120 + 1000], W(832, 42));
    CHECK_EQ(out[50 * 1120 + 1115], S(635, 50));
    CHECK_EQ(out[3 * 1120 + 900], S(168 + (900 - 168) % 464, 3));
    CHECK_EQ(out[475 * 1120 + 900], S(168 + (900 - 168) % 464, 475));

    HiresWin off = {0};
    hires_compose(scr, 640, &off, wl, 1120, out);
    CHECK_EQ(out[7 * 1120 + 239], 0);
    CHECK_EQ(out[7 * 1120 + 240 + 5], S(5, 7));
    CHECK_EQ(out[7 * 1120 + 880], 0);
    TEST_MAIN_END;
}
