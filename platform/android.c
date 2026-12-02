#include <android/input.h>
#include <android/log.h>
#include <android/native_window.h>
#include <errno.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "platform.h"
#include "msgq.h"
#include "app.h"
#include "android_fb.h"
#include "hires/hires.h"
#include "touch.h"
#include "mem.h"
#include "android_native_app_glue.h"
#include "android_assets.h"
#include "android_immersive.h"
#include <aaudio/AAudio.h>
#include "mixer.h"

static struct android_app *g_app;
static ANativeWindow *win;
static android_fb_geom g_geom;
static int g_game_w = 640;
static int32_t mx = 320, my = 240;
static uint32_t mbuttons;
static uint8_t dik[256];
static uint32_t frame;
static TouchCtl g_ctl;

static PlatAudioFill aa_fill;
static void *aa_ud;
static AAudioStream *aa_stream;
static int aa_want_rate = 44100;
static volatile int aa_reopen;

static aaudio_data_callback_result_t aa_on_data(AAudioStream *stream, void *userData, void *audioData,
                                                int32_t numFrames)
{
    (void)stream;
    (void)userData;
    if (aa_fill) aa_fill((int16_t *)audioData, numFrames, aa_ud);
    return AAUDIO_CALLBACK_RESULT_CONTINUE;
}

static void aa_on_err(AAudioStream *stream, void *userData, aaudio_result_t error)
{
    (void)stream;
    (void)userData;
    if (error == AAUDIO_ERROR_DISCONNECTED) aa_reopen = 1;
}

static int aa_open_stream(void)
{
    AAudioStreamBuilder *builder;
    if (AAudio_createStreamBuilder(&builder) != AAUDIO_OK) return -1;
    AAudioStreamBuilder_setFormat(builder, AAUDIO_FORMAT_PCM_I16);
    AAudioStreamBuilder_setChannelCount(builder, 2);
    AAudioStreamBuilder_setSampleRate(builder, aa_want_rate);
    AAudioStreamBuilder_setPerformanceMode(builder, AAUDIO_PERFORMANCE_MODE_LOW_LATENCY);
    AAudioStreamBuilder_setDataCallback(builder, aa_on_data, NULL);
    AAudioStreamBuilder_setErrorCallback(builder, aa_on_err, NULL);
    aaudio_result_t r = AAudioStreamBuilder_openStream(builder, &aa_stream);
    AAudioStreamBuilder_delete(builder);
    if (r != AAUDIO_OK) {
        fprintf(stderr, "audio: AAudio open failed %d\n", (int)r);
        aa_stream = NULL;
        return -1;
    }
    fprintf(stderr, "audio: AAudio open ok rate=%d\n", AAudioStream_getSampleRate(aa_stream));
    AAudioStream_requestStart(aa_stream);
    return 0;
}

static void aa_try_reopen(void)
{
    if (!aa_reopen || !aa_fill) return;
    aa_reopen = 0;
    if (aa_stream) {
        AAudioStream_close(aa_stream);
        aa_stream = NULL;
    }
    plat_audio_open(aa_want_rate, aa_fill, aa_ud);
}

int plat_audio_open(int rate, PlatAudioFill fill, void *ud)
{
    aa_want_rate = rate > 0 ? rate : 44100;
    aa_fill = fill;
    aa_ud = ud;
    if (aa_stream) return 0;
    return aa_open_stream();
}

void plat_audio_close(void)
{
    if (aa_stream) {
        AAudioStream_close(aa_stream);
        aa_stream = NULL;
    }
    aa_fill = NULL;
    aa_ud = NULL;
}

static void update_window_geometry(void) {
    if (!win) return;
    int32_t w = ANativeWindow_getWidth(win);
    int32_t h = ANativeWindow_getHeight(win);
    android_fb_geometry(w, h, g_game_w, &g_geom);
    ANativeWindow_setBuffersGeometry(win, g_geom.buf_w, g_geom.buf_h, WINDOW_FORMAT_RGBX_8888);
}

static TouchView touch_view(void) {
    TouchView v;
    v.win_w = g_geom.win_w;
    v.win_h = g_geom.win_h;
    v.geom = g_geom;
    return v;
}

static void post_lp(void) {
    uint32_t lp = ((uint32_t)my << 16) | (uint32_t)mx;
    msgq_post(GUEST_HWND, 0x200, mbuttons & 1, lp);
}

static void apply_touch_out(const TouchOut *o) {
    if (o->cursor_warp) {
        mx = plat_frame_to_game_x(o->warp_gx);
        my = plat_clamp_mouse_y(o->warp_gy);
        plat_warp_mouse(mx, my);
        post_lp();
    }
    if (o->rel_dx || o->rel_dy) {
        mx = plat_clamp_mouse_x(mx + o->rel_dx);
        my = plat_clamp_mouse_y(my + o->rel_dy);
        plat_mouse_feed_relative(o->rel_dx, o->rel_dy);
        post_lp();
    }
    if (o->stick_dx || o->stick_dy) plat_mouse_note_relative(o->stick_dx, o->stick_dy);
    uint32_t lp = ((uint32_t)my << 16) | (uint32_t)mx;
    if (o->left_down) {
        mbuttons |= 1u;
        plat_input_push(PLAT_INP_MOUSE, 12, 0x80);
        msgq_post(GUEST_HWND, 0x201, 1, lp);
    }
    if (o->left_up) {
        mbuttons &= ~1u;
        plat_input_push(PLAT_INP_MOUSE, 12, 0);
        msgq_post(GUEST_HWND, 0x202, 0, lp);
    }
    if (o->right_down) {
        mbuttons |= 2u;
        plat_input_push(PLAT_INP_MOUSE, 13, 0x80);
        msgq_post(GUEST_HWND, 0x204, 2, lp);
    }
    if (o->right_up) {
        mbuttons &= ~2u;
        plat_input_push(PLAT_INP_MOUSE, 13, 0);
        msgq_post(GUEST_HWND, 0x205, 0, lp);
    }
    if (o->vk_down) {
        if (o->dik_down) {
            dik[o->dik_down] = 0x80;
            plat_input_push(PLAT_INP_KEYBOARD, (uint32_t)o->dik_down, 0x80);
        }
        msgq_post(GUEST_HWND, 0x100, o->vk_down, 0);
    }
    if (o->vk_up) {
        if (o->dik_up) {
            dik[o->dik_up] = 0;
            plat_input_push(PLAT_INP_KEYBOARD, (uint32_t)o->dik_up, 0);
        }
        msgq_post(GUEST_HWND, 0x101, o->vk_up, 0);
    }
}

static int map_action(int32_t a) {
    a &= AMOTION_EVENT_ACTION_MASK;
    if (a == AMOTION_EVENT_ACTION_DOWN) return 0;
    if (a == AMOTION_EVENT_ACTION_UP) return 1;
    if (a == AMOTION_EVENT_ACTION_MOVE) return 3;
    if (a == AMOTION_EVENT_ACTION_CANCEL) return 2;
    if (a == AMOTION_EVENT_ACTION_POINTER_DOWN) return 0;
    if (a == AMOTION_EVENT_ACTION_POINTER_UP) return 1;
    return -1;
}

static void handle_motion(AInputEvent *event) {
    int32_t act = AMotionEvent_getAction(event);
    int32_t masked = act & AMOTION_EVENT_ACTION_MASK;
    int ptr_idx = (act & AMOTION_EVENT_ACTION_POINTER_INDEX_MASK) >> AMOTION_EVENT_ACTION_POINTER_INDEX_SHIFT;
    int action = map_action(act);
    if (action < 0) return;

    TouchView v = touch_view();
    uint32_t now = plat_ticks();
    TouchOut out;
    int n = (int)AMotionEvent_getPointerCount(event);
    int first = ptr_idx, last = ptr_idx;
    if (masked == AMOTION_EVENT_ACTION_MOVE || masked == AMOTION_EVENT_ACTION_CANCEL) {
        first = 0;
        last = n - 1;
    }
    for (int i = first; i <= last && i < n; i++) {
        float wx = AMotionEvent_getX(event, (size_t)i);
        float wy = AMotionEvent_getY(event, (size_t)i);
        int32_t gx, gy;
        android_fb_touch_to_game(&g_geom, wx, wy, &gx, &gy);
        touch_ctl_pointer(&g_ctl, &v, action, (int)AMotionEvent_getPointerId(event, (size_t)i),
                          wx, wy, gx, gy, now, frame, &out);
        apply_touch_out(&out);
    }
}

static void handle_key(AInputEvent *event) {
    if (AKeyEvent_getKeyCode(event) != AKEYCODE_BACK) return;
    int32_t action = AKeyEvent_getAction(event);
    if (AKeyEvent_getRepeatCount(event) > 0) return;
    if (action == AKEY_EVENT_ACTION_DOWN) {
        touch_ctl_escape(&g_ctl);
        dik[0x01] = 0x80;
        plat_input_push(PLAT_INP_KEYBOARD, 0x01, 0x80);
        msgq_post(GUEST_HWND, 0x100, 0x1b, 0);
    } else if (action == AKEY_EVENT_ACTION_UP) {
        dik[0x01] = 0;
        plat_input_push(PLAT_INP_KEYBOARD, 0x01, 0);
        msgq_post(GUEST_HWND, 0x101, 0x1b, 0);
    }
}

static void on_app_cmd(struct android_app *app, int32_t cmd) {
    (void)app;
    if (cmd == APP_CMD_INIT_WINDOW || cmd == APP_CMD_WINDOW_RESIZED || cmd == APP_CMD_CONFIG_CHANGED) {
        win = g_app->window;
        if (win) update_window_geometry();
    } else if (cmd == APP_CMD_TERM_WINDOW) {
        win = NULL;
    } else if (cmd == APP_CMD_DESTROY) {
        /* The guest cannot be torn down and restarted inside one process, and
         * NativeActivity.onDestroy blocks the UI thread until android_main returns
         * (ANR). Leave the process instead; Android starts a fresh one if needed. */
        __android_log_print(ANDROID_LOG_INFO, "tanktics", "activity destroyed; exiting process");
        _exit(0);
    }
}

static int32_t on_input_event(struct android_app *app, AInputEvent *event) {
    (void)app;
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_MOTION) {
        handle_motion(event);
        return 1;
    }
    if (AInputEvent_getType(event) == AINPUT_EVENT_TYPE_KEY) {
        if (AKeyEvent_getKeyCode(event) == AKEYCODE_BACK) {
            handle_key(event);
            return 1;
        }
    }
    return 0;
}

static void fill_rgbx_rect(uint8_t *bits, int stride_px, int x0, int y0, int x1, int y1,
                           uint8_t r, uint8_t g, uint8_t b)
{
    uint8_t px[4];
    android_fb_pack_rgbx(r, g, b, px);
    for (int y = y0; y < y1; y++) {
        uint8_t *row = bits + (size_t)y * (size_t)stride_px * 4;
        for (int x = x0; x < x1; x++) memcpy(row + x * 4, px, 4);
    }
}

static void assets_install_progress(uint64_t done, uint64_t total, void *ud)
{
    (void)ud;
    if (!win || total == 0) return;
    update_window_geometry();
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(win, &buffer, NULL) != 0) return;
    int w = buffer.width;
    int h = buffer.height;
    int stride = buffer.stride;
    uint8_t *bits = (uint8_t *)buffer.bits;
    fill_rgbx_rect(bits, stride, 0, 0, w, h, 0, 0, 0);
    int bar_w = w * 60 / 100;
    int bar_h = 24;
    int bar_x = (w - bar_w) / 2;
    int bar_y = (h - bar_h) / 2;
    fill_rgbx_rect(bits, stride, bar_x, bar_y, bar_x + bar_w, bar_y + bar_h, 0xff, 0xff, 0xff);
    int inset = 2;
    fill_rgbx_rect(bits, stride, bar_x + inset, bar_y + inset,
                   bar_x + bar_w - inset, bar_y + bar_h - inset, 0, 0, 0);
    int inner_w = bar_w - 2 * inset;
    int fill_w = (int)(inner_w * (done / (double)total));
    if (fill_w > 0) {
        fill_rgbx_rect(bits, stride, bar_x + inset, bar_y + inset,
                       bar_x + inset + fill_w, bar_y + bar_h - inset, 0x40, 0xc0, 0x40);
    }
    ANativeWindow_unlockAndPost(win);
}

static void poll_process(int timeout_ms) {
    for (;;) {
        int ident, events;
        struct android_poll_source *source;
        ident = ALooper_pollOnce(timeout_ms, NULL, &events, (void **)&source);
        if (ident < 0) break;
        if (source) source->process(g_app, source);
        timeout_ms = 0;
    }
    if (g_app->destroyRequested) msgq_post(GUEST_HWND, 0x12, 0, 0);
}

int plat_init(int headless) {
    (void)headless;
    touch_ctl_init(&g_ctl);
    g_ctl.legacy.cx = mx;
    g_ctl.legacy.cy = my;
    return 0;
}

void plat_pump(void)
{
    aa_try_reopen();
    poll_process(0);
    mix_service();
}

void plat_wait(uint32_t ms) {
    int ident, events;
    struct android_poll_source *source;
    ident = ALooper_pollOnce((int)ms, NULL, &events, (void **)&source);
    if (ident >= 0 && source) source->process(g_app, source);
    if (g_app->destroyRequested) msgq_post(GUEST_HWND, 0x12, 0, 0);
}

uint32_t plat_ticks(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
}

void plat_mouse(int32_t *x, int32_t *y, uint32_t *b) {
    *x = mx;
    *y = my;
    *b = mbuttons;
}

void plat_warp_mouse(int32_t x, int32_t y) {
    mx = x;
    my = y;
}

void plat_test_set_mouse(uint32_t buttons) { mbuttons = buttons; }
void plat_test_set_vk(uint32_t vk, int down) {
    (void)vk;
    (void)down;
}

const uint8_t *plat_keys(void) { return dik; }

void plat_present8(const uint8_t *p, int pitch, int w, int h, const uint8_t *pal) {
    if (!win) {
        plat_frame_done();
        return;
    }
    static uint8_t rgbx[1120 * 480 * 4];
    int fw = g_geom.game_w;
    if (w < fw) memset(rgbx, 0, (size_t)fw * 480 * 4);
    for (int y = 0; y < h && y < 480; y++)
        for (int x = 0; x < w && x < fw; x++) {
            const uint8_t *e = pal + 4 * p[y * pitch + x];
            android_fb_pack_rgbx(e[0], e[1], e[2], rgbx + (y * fw + x) * 4);
        }
    TouchView tv = touch_view();
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(win, &buffer, NULL) != 0) {
        plat_frame_done();
        return;
    }
    android_fb_present_rgbx((uint8_t *)buffer.bits, buffer.stride, &g_geom, rgbx);
    touch_draw_ctl((uint8_t *)buffer.bits, buffer.stride, &tv, &g_ctl);
    ANativeWindow_unlockAndPost(win);
    plat_frame_done();
}

void plat_present16(const uint16_t *p, int pitch, int w, int h) {
    if (!win) {
        plat_frame_done();
        return;
    }
    static uint8_t rgbx[1120 * 480 * 4];
    int fw = g_geom.game_w;
    if (w < fw) memset(rgbx, 0, (size_t)fw * 480 * 4);
    for (int y = 0; y < h && y < 480; y++)
        for (int x = 0; x < w && x < fw; x++) {
            uint16_t v = p[y * (pitch / 2) + x];
            uint8_t r = (uint8_t)((v >> 11) << 3);
            uint8_t g = (uint8_t)(((v >> 5) & 63) << 2);
            uint8_t b = (uint8_t)((v & 31) << 3);
            android_fb_pack_rgbx(r, g, b, rgbx + (y * fw + x) * 4);
        }
    TouchView tv = touch_view();
    ANativeWindow_Buffer buffer;
    if (ANativeWindow_lock(win, &buffer, NULL) != 0) {
        plat_frame_done();
        return;
    }
    android_fb_present_rgbx((uint8_t *)buffer.bits, buffer.stride, &g_geom, rgbx);
    touch_draw_ctl((uint8_t *)buffer.bits, buffer.stride, &tv, &g_ctl);
    ANativeWindow_unlockAndPost(win);
    plat_frame_done();
}

uint32_t plat_frame(void) { return frame; }

void plat_frame_done(void) {
    TouchOut o;
    uint32_t view = MEM32(0x66ae88u);
    touch_ctl_set_battle(&g_ctl, view != 0 && MEM8(0x66ae90u) == 1);
    touch_ctl_frame(&g_ctl, frame + 1, plat_ticks(), &o);
    apply_touch_out(&o);
    frame++;
}

void plat_test_advance_frame(void) { frame++; }

static void *log_reader(void *arg) {
    int fd = (int)(intptr_t)arg;
    FILE *f = fdopen(fd, "r");
    if (!f) return NULL;
    char line[4096];
    while (fgets(line, sizeof line, f)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) line[--n] = 0;
        if (n) __android_log_write(ANDROID_LOG_INFO, "tanktics", line);
    }
    fclose(f);
    return NULL;
}

void android_main(struct android_app *app) {
    g_app = app;
    app->onAppCmd = on_app_cmd;
    app->onInputEvent = on_input_event;
    android_immersive_install(app->activity);

    setvbuf(stdout, NULL, _IOLBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);
    int pfd[2];
    if (pipe(pfd) == 0) {
        dup2(pfd[1], STDOUT_FILENO);
        dup2(pfd[1], STDERR_FILENO);
        close(pfd[1]);
        pthread_t thr;
        pthread_create(&thr, NULL, log_reader, (void *)(intptr_t)pfd[0]);
        pthread_detach(thr);
    }

    while (!win && !app->destroyRequested) {
        int ident, events;
        struct android_poll_source *source;
        ident = ALooper_pollOnce(-1, NULL, &events, (void **)&source);
        if (ident >= 0 && source) source->process(app, source);
    }

    if (app->destroyRequested || !win) {
        ANativeActivity_finish(app->activity);
        return;
    }

    if (assets_install(app, assets_install_progress, NULL) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, "tanktics", "asset install failed");
        ANativeActivity_finish(app->activity);
        return;
    }

    const char *base = app->activity->internalDataPath;
    char game_path[512], cd_path[512];
    snprintf(game_path, sizeof game_path, "%s/game", base);
    snprintf(cd_path, sizeof cd_path, "%s/cd", base);
    char arg0[] = "tanktics";
    char arg1[] = "--game";
    char arg3[] = "--cd";
    char arg5[32];
    /* The game is landscape-only, but the window may still be portrait while the
       activity rotates at start: take the landscape aspect either way. */
    int32_t ww = ANativeWindow_getWidth(win), wh = ANativeWindow_getHeight(win);
    g_game_w = hires_wide_width(ww > wh ? ww : wh, ww > wh ? wh : ww);
    __android_log_print(ANDROID_LOG_INFO, "tanktics", "window %dx%d -> wide %d", ww, wh, g_game_w);
    update_window_geometry();
    snprintf(arg5, sizeof arg5, "--wide=%d", g_game_w);
    char *argv[] = {arg0, arg1, game_path, arg3, cd_path, arg5, NULL};
    tanktics_run(6, argv);
    ANativeActivity_finish(app->activity);
}