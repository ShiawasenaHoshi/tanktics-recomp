#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "paths.h"

static char cwd[260] = "C:\\TANKTICS\\";

void path_set_cwd(const char *g) {
    snprintf(cwd, sizeof cwd, "%s%s", g, (g[0] && g[strlen(g) - 1] != '\\') ? "\\" : "");
}
const char *path_cwd(void) { return cwd; }

static void append_component(char *host, size_t cap, const char *comp) {
    DIR *d = opendir(host);
    const char *name = comp;
    struct dirent *e;
    if (d) {
        while ((e = readdir(d))) if (!strcasecmp(e->d_name, comp)) { name = e->d_name; break; }
    }
    size_t n = strlen(host);
    snprintf(host + n, cap - n, "/%s", name);
    if (d) closedir(d);
}

int path_guest_to_host(const char *guest, char *host, size_t cap) {
    char full[520];
    if (guest[0] && guest[1] == ':') snprintf(full, sizeof full, "%s", guest);
    else if (guest[0] == '\\') snprintf(full, sizeof full, "%c:%s", cwd[0], guest);
    else snprintf(full, sizeof full, "%s%s", cwd, guest);
    const char *rest;
    if (toupper((unsigned char)full[0]) == 'D') { snprintf(host, cap, "%s", g_cd_dir); rest = full + 2; }
    else if (!strncasecmp(full, "C:\\TANKTICS", 11)) { snprintf(host, cap, "%s", g_game_dir); rest = full + 11; }
    else return -1;
    char comp[260];
    while (*rest) {
        while (*rest == '\\' || *rest == '/') rest++;
        size_t k = 0;
        while (*rest && *rest != '\\' && *rest != '/' && k < sizeof comp - 1) comp[k++] = *rest++;
        comp[k] = 0;
        if (!k || !strcmp(comp, ".")) continue;
        if (!strcmp(comp, "..")) { char *s = strrchr(host, '/'); if (s) *s = 0; continue; }
        append_component(host, cap, comp);
    }
    return 0;
}