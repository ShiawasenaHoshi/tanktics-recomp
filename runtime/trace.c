#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include "trace.h"
#include "platform.h"

int g_trace_imports;

static uint32_t trace_from_frame;
static char *trace_skip[128];
static unsigned trace_skip_n;

void trace_imports_set_from_frame(uint32_t from_frame) { trace_from_frame = from_frame; }

void trace_imports_set_skip_list(const char *skip_csv) {
    for (unsigned i = 0; i < trace_skip_n; i++) free(trace_skip[i]);
    trace_skip_n = 0;
    if (!skip_csv || !*skip_csv) return;
    char *buf = strdup(skip_csv);
    for (char *tok = strtok(buf, ","); tok && trace_skip_n < 128; tok = strtok(NULL, ",")) {
        while (*tok == ' ') tok++;
        char *end = tok + strlen(tok);
        while (end > tok && (end[-1] == ' ' || end[-1] == '\t')) *--end = 0;
        if (*tok) trace_skip[trace_skip_n++] = strdup(tok);
    }
    free(buf);
}

int trace_imports_active(void) {
    return g_trace_imports && plat_frame() >= trace_from_frame;
}

int trace_imports_skip(const char *label) {
    for (unsigned i = 0; i < trace_skip_n; i++)
        if (!strcasecmp(trace_skip[i], label)) return 1;
    return 0;
}