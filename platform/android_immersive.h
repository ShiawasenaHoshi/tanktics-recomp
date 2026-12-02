#pragma once
#include <android/native_activity.h>

/* Hide the system bars (sticky immersive) and keep them hidden after focus changes.
 * Call once from android_main, before the window appears. */
void android_immersive_install(ANativeActivity *a);
