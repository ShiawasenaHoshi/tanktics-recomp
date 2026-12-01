#ifndef ANDROID_ASSETS_H
#define ANDROID_ASSETS_H

#include <stdint.h>

struct android_app;

typedef void (*assets_progress_cb)(uint64_t done, uint64_t total, void *ud);

/* Extract bundled game data from APK assets into internalDataPath when needed. */
int assets_install(struct android_app *app, assets_progress_cb progress, void *ud);

#endif