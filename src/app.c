#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "recomp.h"
#include "loader.h"
#include "imports.h"
#include "platform.h"
#include "trace.h"
#include "app.h"
#include "mixer.h"
#include "hires/hires.h"

const char *g_game_dir = "original/game";
const char *g_cd_dir = "original/cd";
const char *g_script = NULL;
int g_headless = 0;
#ifndef __ANDROID__
int g_control = 0;
#endif
static const char *g_audio_dump = NULL;

void kernel32_register(void);
void modules_register_all(void);

static CPU cpu;

int tanktics_run(int argc, char **argv) {
    uint32_t trace_from = 0;
    const char *trace_skip = NULL;
    hires_set_mode(HIRES_OFF);
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--game") && i + 1 < argc) g_game_dir = argv[++i];
        else if (!strcmp(argv[i], "--cd") && i + 1 < argc) g_cd_dir = argv[++i];
        else if (!strcmp(argv[i], "--script") && i + 1 < argc) g_script = argv[++i];
#ifndef __ANDROID__
        else if (!strcmp(argv[i], "--control") && i + 1 < argc) { g_control = 1; (void)argv[++i]; }
#endif
        else if (!strcmp(argv[i], "--headless")) g_headless = 1;
        else if (!strcmp(argv[i], "--no-audio")) mix_disable_device(1);
        else if (!strcmp(argv[i], "--audio-dump") && i + 1 < argc) g_audio_dump = argv[++i];
        else if (!strcmp(argv[i], "--trace-imports")) g_trace_imports = 1;
        else if (!strcmp(argv[i], "--trace-from-frame") && i + 1 < argc)
            trace_from = (uint32_t)strtoul(argv[++i], NULL, 0);
        else if (!strcmp(argv[i], "--trace-skip") && i + 1 < argc) trace_skip = argv[++i];
        else if (!strcmp(argv[i], "--trace-calls")) g_trace_calls = 1;
        else if (!strcmp(argv[i], "--no-ret-check")) g_check_returns = 0;
        else if (!strcmp(argv[i], "--mouse-gain") && i + 1 < argc) {
            if (plat_parse_mouse_gain_argv(argv[++i]) != 0)
                plat_set_mouse_gain((float)strtod(argv[i], NULL));
        }
        else if (hires_parse_arg(argv[i])) { }
        else { fprintf(stderr, "unknown argument %s\n", argv[i]); return 2; }
    }
    trace_imports_set_from_frame(trace_from);
    if (trace_skip) trace_imports_set_skip_list(trace_skip);
    if (g_headless) mix_disable_device(1);
    if (plat_init(g_headless)) return 1;
    mix_set_clock(plat_ticks);
    if (g_audio_dump && mix_dump_open(g_audio_dump) != 0) {
        fprintf(stderr, "mix_dump_open %s failed\n", g_audio_dump);
        return 1;
    }
    if (mem_init()) return 1;
    kernel32_register();
    modules_register_all();
    char exe[1024];
    snprintf(exe, sizeof exe, "%s/tankEngl.exe", g_game_dir);
    if (loader_load(&cpu, exe)) return 1;
    hires_install(&cpu);
    diag_install_signal_handlers(&cpu);
    guest_call(&cpu, loader_entry(), 0, NULL, 1);
    mix_dump_close();
#ifndef __ANDROID__
    plat_audio_close();
#endif
    fprintf(stderr, "entry returned EAX=%u\n", cpu.EAX);
    return (int)cpu.EAX;
}