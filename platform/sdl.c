/*
 * Live control (--control): line commands on stdin (O_NONBLOCK), replies on fd 3 if
 * open else stdout. Test harness opens fd 3 before spawn; game keeps stderr for logs.
 */
#include <SDL.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "platform.h"
#include "msgq.h"
#include "diag.h"
#include "mixer.h"

extern const char *g_script;
extern int g_control;
extern int g_headless;
static SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static uint32_t frame;
static int32_t mx = 320, my = 240;
static int32_t prev_mx = 320, prev_my = 240;
static uint32_t mbuttons;
static uint8_t dik[256];
static uint32_t rgba[1120 * 480];
static int frame_w = 640;

typedef struct { uint32_t frame; char cmd[12]; int a, b; char path[256]; } Step;
static Step steps[256];
static int nsteps, next_step;

static void load_script(void) {
    if (!g_script) return;
    FILE *f = fopen(g_script, "r");
    if (!f) { perror(g_script); exit(2); }
    char line[512];
    while (fgets(line, sizeof line, f) && nsteps < 256) {
        Step *s = &steps[nsteps];
        if (line[0] == '#' || sscanf(line, "%u %11s", &s->frame, s->cmd) != 2) continue;
        if (!strcmp(s->cmd, "move")) sscanf(line, "%*u %*s %d %d", &s->a, &s->b);
        else if (!strcmp(s->cmd, "key") || !strcmp(s->cmd, "keydown") || !strcmp(s->cmd, "keyup"))
            sscanf(line, "%*u %*s %i", &s->a);
        else if (!strcmp(s->cmd, "dump")) sscanf(line, "%*u %*s %255s", s->path);
        nsteps++;
    }
    fclose(f);
}

static void dump_bmp(const char *path) {
    SDL_Surface *s = SDL_CreateRGBSurfaceFrom(rgba, frame_w, 480, 32, frame_w * 4, 0x00ff0000, 0x0000ff00, 0x000000ff, 0);
    if (SDL_SaveBMP(s, path)) fprintf(stderr, "dump %s: %s\n", path, SDL_GetError());
    else fprintf(stderr, "[script] frame %u dumped to %s\n", frame, path);
    SDL_FreeSurface(s);
}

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
    case 0x25: return 0xcb;
    case 0x26: return 0xc8;
    case 0x27: return 0xcd;
    case 0x28: return 0xd0;
    case 0x72: return 0x3d;
    default: return 0;
    }
}

static void vk_key(uint32_t vk, int down) {
    int d = vk_to_dik(vk);
    if (d) {
        dik[d] = down ? 0x80 : 0;
        plat_input_push(PLAT_INP_KEYBOARD, (uint32_t)d, down ? 0x80u : 0u);
    }
    msgq_post(GUEST_HWND, down ? 0x100u : 0x101u, vk, 0);
}

static void dik_key(int d, int down) {
    if (d < 0 || d > 255) return;
    dik[d] = down ? 0x80 : 0;
    plat_input_push(PLAT_INP_KEYBOARD, (uint32_t)d, down ? 0x80u : 0u);
}

static void di_motion(int32_t nx, int32_t ny);

typedef struct { uint32_t not_before; char cmd[12]; char raw[512]; int a, b; char path[256]; } CtlStep;
static CtlStep ctl_q[256];
static int ctl_n, ctl_next;
static uint32_t ctl_wait_skew;
static int ctl_reply_fd = -1;
static char ctl_stdin_buf[4096];
static size_t ctl_stdin_len;

static void ctl_write(const char *s) {
    int fd = ctl_reply_fd >= 0 ? ctl_reply_fd : STDOUT_FILENO;
    size_t n = strlen(s);
    if (n) write(fd, s, n);
    write(fd, "\n", 1);
}

static void ctl_on_fatal(const char *msg) {
    char line[600];
    snprintf(line, sizeof line, "fatal %s", msg);
    ctl_write(line);
}

static void ctl_init_stdio(void) {
    int fl = fcntl(STDIN_FILENO, F_GETFL);
    if (fl >= 0) fcntl(STDIN_FILENO, F_SETFL, fl | O_NONBLOCK);
    if (fcntl(3, F_GETFL) >= 0) ctl_reply_fd = 3;
    diag_set_fatal_hook(ctl_on_fatal);
}

static void ctl_enqueue_line(char *line) {
    char *p = line;
    while (*p == ' ' || *p == '\t') p++;
    if (!*p || *p == '#') return;
    size_t n = strlen(p);
    while (n && (p[n - 1] == '\n' || p[n - 1] == '\r' || p[n - 1] == ' ')) p[--n] = 0;
    if (!n) return;

    char cmd[12];
    if (sscanf(p, "%11s", cmd) != 1) { ctl_write("err parse"); return; }
    if (!strcmp(cmd, "wait")) {
        unsigned w = 0;
        if (sscanf(p, "wait %u", &w) != 1) {
            ctl_write("err bad wait");
            return;
        }
        ctl_wait_skew += w;
        char wok[80];
        snprintf(wok, sizeof wok, "ok %u wait %u", frame, w);
        ctl_write(wok);
        return;
    }
    if (ctl_next == ctl_n) ctl_next = ctl_n = 0;          /* очередь пуста — начать с начала */
    else if (ctl_n >= 256 && ctl_next > 0) {              /* сдвинуть невыполненный хвост в начало */
        memmove(ctl_q, ctl_q + ctl_next, (size_t)(ctl_n - ctl_next) * sizeof ctl_q[0]);
        ctl_n -= ctl_next;
        ctl_next = 0;
    }
    if (ctl_n >= 256) { ctl_write("err control queue full"); return; }
    /* Пауза отсчитывается от момента выполнения предыдущей команды в очереди, а не от текущего кадра. */
    uint32_t base = frame;
    if (ctl_n > ctl_next && ctl_q[ctl_n - 1].not_before > base) base = ctl_q[ctl_n - 1].not_before;
    CtlStep *s = &ctl_q[ctl_n++];
    snprintf(s->raw, sizeof s->raw, "%s", p);
    s->not_before = base + ctl_wait_skew;
    ctl_wait_skew = 0;
    snprintf(s->cmd, sizeof s->cmd, "%s", cmd);
    s->a = s->b = 0;
    s->path[0] = 0;
    if (!strcmp(cmd, "move")) { if (sscanf(p, "%*s %d %d", &s->a, &s->b) != 2) { ctl_n--; ctl_write("err bad move"); return; } }
    else if (!strcmp(cmd, "keydown") || !strcmp(cmd, "keyup") || !strcmp(cmd, "key"))
        sscanf(p, "%*s %i", &s->a);
    else if (!strcmp(cmd, "dump")) { if (sscanf(p, "%*s %255s", s->path) != 1) { ctl_n--; ctl_write("err bad dump"); return; } }
    else if (!strcmp(cmd, "frame") || !strcmp(cmd, "quit") || !strcmp(cmd, "down") || !strcmp(cmd, "up")
             || !strcmp(cmd, "rdown") || !strcmp(cmd, "rup")) { }
    else { ctl_n--; ctl_write("err unknown command"); }
}

static void ctl_poll_stdin(void) {
    for (;;) {
        char chunk[256];
        ssize_t r = read(STDIN_FILENO, chunk, sizeof chunk - 1);
        if (r < 0) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) break;
            if (errno == EINTR) continue;
            break;
        }
        if (r == 0) break;
        chunk[r] = 0;
        if (ctl_stdin_len + (size_t)r >= sizeof ctl_stdin_buf - 1) {
            ctl_stdin_len = 0;
            ctl_write("err stdin line too long");
            continue;
        }
        memcpy(ctl_stdin_buf + ctl_stdin_len, chunk, (size_t)r);
        ctl_stdin_len += (size_t)r;
        ctl_stdin_buf[ctl_stdin_len] = 0;
        char *nl;
        while ((nl = strchr(ctl_stdin_buf, '\n'))) {
            *nl = 0;
            ctl_enqueue_line(ctl_stdin_buf);
            size_t rest = ctl_stdin_len - (size_t)(nl + 1 - ctl_stdin_buf);
            memmove(ctl_stdin_buf, nl + 1, rest);
            ctl_stdin_len = rest;
            ctl_stdin_buf[ctl_stdin_len] = 0;
        }
    }
}

static int exec_input_cmd(const char *cmd, int a, int b, const char *path, int key_is_dik) {
    uint32_t lp = ((uint32_t)my << 16) | (uint32_t)mx;
    if (!strcmp(cmd, "move")) {
        a = plat_clamp_mouse_x(a);
        b = plat_clamp_mouse_y(b);
        di_motion(a, b);
        mx = a;
        my = b;
        msgq_post(GUEST_HWND, 0x200, mbuttons, ((uint32_t)my << 16) | (uint32_t)mx);
    } else if (!strcmp(cmd, "down")) {
        mbuttons |= 1;
        plat_input_push(PLAT_INP_MOUSE, 12, 0x80);
        msgq_post(GUEST_HWND, 0x201, 1, lp);
    } else if (!strcmp(cmd, "up")) {
        mbuttons &= ~1u;
        plat_input_push(PLAT_INP_MOUSE, 12, 0);
        msgq_post(GUEST_HWND, 0x202, 0, lp);
    } else if (!strcmp(cmd, "rdown")) {
        mbuttons |= 2;
        plat_input_push(PLAT_INP_MOUSE, 13, 0x80);
        msgq_post(GUEST_HWND, 0x204, 2, lp);
    } else if (!strcmp(cmd, "rup")) {
        mbuttons &= ~2u;
        plat_input_push(PLAT_INP_MOUSE, 13, 0);
        msgq_post(GUEST_HWND, 0x205, 0, lp);
    } else if (!strcmp(cmd, "keydown")) {
        if (key_is_dik) dik_key(a, 1);
        else vk_key((uint32_t)a, 1);
    } else if (!strcmp(cmd, "keyup")) {
        if (key_is_dik) dik_key(a, 0);
        else vk_key((uint32_t)a, 0);
    } else if (!strcmp(cmd, "key")) {
        if (key_is_dik) { dik_key(a, 1); dik_key(a, 0); }
        else { vk_key((uint32_t)a, 1); vk_key((uint32_t)a, 0); }
    } else if (!strcmp(cmd, "dump")) {
        dump_bmp(path);
        return 2;
    } else if (!strcmp(cmd, "quit"))
        return 1;
    else if (!strcmp(cmd, "frame"))
        return 0;
    else
        return -1;
    return 0;
}

static void ctl_run(void) {
    ctl_poll_stdin();
    while (ctl_next < ctl_n && ctl_q[ctl_next].not_before <= frame) {
        CtlStep *s = &ctl_q[ctl_next++];
        int rc = exec_input_cmd(s->cmd, s->a, s->b, s->path, 1);
        if (rc == -1) { ctl_write("err internal"); continue; }
        if (rc == 2) {
            char line[600];
            snprintf(line, sizeof line, "dumped %u %s", frame, s->path);
            ctl_write(line);
        }
        char ok[600];
        snprintf(ok, sizeof ok, "ok %u %s", frame, s->raw);
        ctl_write(ok);
        if (rc == 1) exit(0);
    }
}

static void di_motion(int32_t nx, int32_t ny) {
    plat_mouse_feed_relative(nx - prev_mx, ny - prev_my);
    prev_mx = nx;
    prev_my = ny;
}

static void run_script(void) {
    while (next_step < nsteps && steps[next_step].frame <= frame) {
        Step *s = &steps[next_step++];
        int rc = exec_input_cmd(s->cmd, s->a, s->b, s->path, 0);
        if (rc == 1) { fprintf(stderr, "[script] quit at frame %u\n", frame); exit(0); }
    }
}

static PlatAudioFill sdl_audio_fill;
static void *sdl_audio_ud;
static SDL_AudioDeviceID sdl_audio_dev;

static void sdl_audio_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    if (!sdl_audio_fill) return;
    int frames = len / (int)(2 * sizeof(int16_t));
    sdl_audio_fill((int16_t *)stream, frames, sdl_audio_ud);
}

int plat_audio_open(int rate, PlatAudioFill fill, void *ud)
{
    if (g_headless) return -1;
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) return -1;
    sdl_audio_fill = fill;
    sdl_audio_ud = ud;
    SDL_AudioSpec want, have;
    SDL_zero(want);
    want.freq = rate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 1024;
    want.callback = sdl_audio_cb;
    sdl_audio_dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (!sdl_audio_dev) return -1;
    SDL_PauseAudioDevice(sdl_audio_dev, 0);
    return 0;
}

void plat_audio_close(void)
{
    if (sdl_audio_dev) {
        SDL_CloseAudioDevice(sdl_audio_dev);
        sdl_audio_dev = 0;
    }
    sdl_audio_fill = NULL;
    sdl_audio_ud = NULL;
}

int plat_init(int headless) {
    if (headless) SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    /* SDL turns SIGINT/SIGTERM into a quit event, which the game does not act on:
       Ctrl+C and `timeout` would not stop it. Keep the default (terminate). */
    SDL_SetHint(SDL_HINT_NO_SIGNAL_HANDLERS, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_TIMER)) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return -1; }
    win = SDL_CreateWindow("Tanktics", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, 1280, 960,
                           SDL_WINDOW_RESIZABLE | (headless ? SDL_WINDOW_HIDDEN : 0));
    ren = SDL_CreateRenderer(win, -1, headless ? SDL_RENDERER_SOFTWARE : SDL_RENDERER_ACCELERATED);
    SDL_RenderSetLogicalSize(ren, 640, 480);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 640, 480);
    load_script();
    if (g_control) ctl_init_stdio();
    return 0;
}

static int sdl_to_dik(SDL_Scancode s) {
    switch (s) {
    case SDL_SCANCODE_ESCAPE: return 0x01; case SDL_SCANCODE_RETURN: return 0x1c; case SDL_SCANCODE_SPACE: return 0x39;
    case SDL_SCANCODE_TAB: return 0x0f;
    case SDL_SCANCODE_LCTRL: return 0x1d; case SDL_SCANCODE_RCTRL: return 0x9d;
    case SDL_SCANCODE_UP: return 0xc8; case SDL_SCANCODE_DOWN: return 0xd0; case SDL_SCANCODE_LEFT: return 0xcb; case SDL_SCANCODE_RIGHT: return 0xcd;
    case SDL_SCANCODE_F3: return 0x3d; case SDL_SCANCODE_F8: return 0x42; case SDL_SCANCODE_F9: return 0x43;
    default: return (s >= SDL_SCANCODE_A && s <= SDL_SCANCODE_Z) ? "\x1e\x30\x2e\x20\x12\x21\x22\x23\x17\x24\x25\x26\x32\x31\x18\x19\x10\x13\x1f\x14\x16\x2f\x11\x2d\x15\x2c"[s - SDL_SCANCODE_A] : 0;
    }
}
static uint32_t sdl_to_vk(SDL_Keycode k) {
    if (k >= 'a' && k <= 'z') return (uint32_t)(k - 32);
    if (k >= '0' && k <= '9') return (uint32_t)k;
    switch (k) {
    case SDLK_ESCAPE: return 0x1b; case SDLK_RETURN: return 0x0d; case SDLK_SPACE: return 0x20;
    case SDLK_TAB: return 0x09;
    case SDLK_LCTRL: return 0xa2; case SDLK_RCTRL: return 0xa3;
    case SDLK_UP: return 0x26; case SDLK_DOWN: return 0x28; case SDLK_LEFT: return 0x25; case SDLK_RIGHT: return 0x27;
    case SDLK_F3: return 0x72; case SDLK_F8: return 0x77; case SDLK_F9: return 0x78; default: return 0;
    }
}

void plat_pump(void) {
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        uint32_t lp = ((uint32_t)my << 16) | (uint32_t)mx;
        switch (e.type) {
        case SDL_QUIT: msgq_post(GUEST_HWND, 0x12, 0, 0); break;
        case SDL_MOUSEMOTION:
            mx = plat_frame_to_game_x(e.motion.x);
            my = plat_clamp_mouse_y(e.motion.y);
            di_motion(mx, my);
            msgq_post(GUEST_HWND, 0x200, mbuttons, ((uint32_t)my << 16) | (uint32_t)mx);
            break;
        case SDL_MOUSEBUTTONDOWN:
            if (e.button.button == SDL_BUTTON_LEFT) {
                mbuttons |= 1;
                plat_input_push(PLAT_INP_MOUSE, 12, 0x80);
                msgq_post(GUEST_HWND, 0x201, 1, lp);
            } else if (e.button.button == SDL_BUTTON_RIGHT) {
                mbuttons |= 2;
                plat_input_push(PLAT_INP_MOUSE, 13, 0x80);
                msgq_post(GUEST_HWND, 0x204, 2, lp);
            }
            break;
        case SDL_MOUSEBUTTONUP:
            if (e.button.button == SDL_BUTTON_LEFT) {
                mbuttons &= ~1u;
                plat_input_push(PLAT_INP_MOUSE, 12, 0);
                msgq_post(GUEST_HWND, 0x202, 0, lp);
            } else if (e.button.button == SDL_BUTTON_RIGHT) {
                mbuttons &= ~2u;
                plat_input_push(PLAT_INP_MOUSE, 13, 0);
                msgq_post(GUEST_HWND, 0x205, 0, lp);
            }
            break;
        case SDL_KEYDOWN: case SDL_KEYUP: {
            int d = sdl_to_dik(e.key.keysym.scancode);
            if (d) {
                dik[d] = e.type == SDL_KEYDOWN ? 0x80 : 0;
                plat_input_push(PLAT_INP_KEYBOARD, (uint32_t)d, e.type == SDL_KEYDOWN ? 0x80u : 0u);
            }
            uint32_t vk = sdl_to_vk(e.key.keysym.sym);
            if (vk) msgq_post(GUEST_HWND, e.type == SDL_KEYDOWN ? 0x100 : 0x101, vk, 0);
            break; }
        }
    }
    if (g_control) ctl_poll_stdin();
    run_script();
    mix_service();
}

void plat_wait(uint32_t ms) { SDL_WaitEventTimeout(NULL, (int)ms); }
uint32_t plat_ticks(void) { return SDL_GetTicks(); }
void plat_mouse(int32_t *x, int32_t *y, uint32_t *b) { *x = mx; *y = my; *b = mbuttons; }
void plat_warp_mouse(int32_t x, int32_t y) {
    mx = x;
    my = y;
    prev_mx = x;
    prev_my = y;
}
void plat_test_set_mouse(uint32_t buttons) { mbuttons = buttons; }
void plat_test_set_vk(uint32_t vk, int down) { vk_key(vk, down); }
const uint8_t *plat_keys(void) { return dik; }

static void show(void) {
    SDL_UpdateTexture(tex, NULL, rgba, frame_w * 4);
    SDL_RenderClear(ren);
    SDL_RenderCopy(ren, tex, NULL, NULL);
    SDL_RenderPresent(ren);
}

static void set_frame_w(int w) {
    if (w > 1120) w = 1120;
    if (w == frame_w) return;
    frame_w = w;
    SDL_RenderSetLogicalSize(ren, frame_w, 480);
    if (tex) SDL_DestroyTexture(tex);
    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, frame_w, 480);
    if (!g_headless && win) SDL_SetWindowSize(win, frame_w * 2, 960);
}

void plat_present8(const uint8_t *p, int pitch, int w, int h, const uint8_t *pal) {
    set_frame_w(w);
    for (int y = 0; y < h && y < 480; y++)
        for (int x = 0; x < w && x < frame_w; x++) {
            const uint8_t *e = pal + 4 * p[y * pitch + x];
            rgba[y * frame_w + x] = 0xff000000u | (uint32_t)e[0] << 16 | (uint32_t)e[1] << 8 | e[2];
        }
    show();
}

void plat_present16(const uint16_t *p, int pitch, int w, int h) {
    set_frame_w(w);
    for (int y = 0; y < h && y < 480; y++)
        for (int x = 0; x < w && x < frame_w; x++) {
            uint16_t v = p[y * (pitch / 2) + x];
            rgba[y * frame_w + x] = 0xff000000u | (uint32_t)((v >> 11) << 3) << 16 | (uint32_t)(((v >> 5) & 63) << 2) << 8 | (uint32_t)((v & 31) << 3);
        }
    show();
}

uint32_t plat_frame(void) { return frame; }
void plat_frame_done(void) {
    frame++;
    run_script();
    if (g_control) ctl_run();
}