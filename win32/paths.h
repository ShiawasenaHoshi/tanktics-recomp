#pragma once
#include <stddef.h>
extern const char *g_game_dir, *g_cd_dir;
int path_guest_to_host(const char *guest, char *host, size_t cap);
void path_set_cwd(const char *guest);
const char *path_cwd(void);