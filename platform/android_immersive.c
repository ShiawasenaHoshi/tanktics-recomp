/* Full-screen "sticky immersive" mode: hide the status and navigation bars so the
 * game gets the whole screen and the system buttons can't be hit by accident.
 * A swipe from the edge shows them for a moment; they hide again by themselves.
 *
 * The flags must be set from the UI thread, and Android clears them whenever the
 * window loses focus, so we hook NativeActivity's own UI-thread callbacks
 * (window focus, resume) and re-apply the flags there. */
#include <jni.h>
#include <android/log.h>
#include <android/native_activity.h>
#include "android_immersive.h"

/* View.SYSTEM_UI_FLAG_*: LAYOUT_STABLE | LAYOUT_HIDE_NAVIGATION | LAYOUT_FULLSCREEN
 * | HIDE_NAVIGATION | FULLSCREEN | IMMERSIVE_STICKY */
#define IMMERSIVE_FLAGS (0x100 | 0x200 | 0x400 | 0x2 | 0x4 | 0x1000)

static void (*orig_focus)(ANativeActivity *, int);
static void (*orig_resume)(ANativeActivity *);

static void apply(ANativeActivity *a) {
    JNIEnv *env = a->env; /* the UI thread's env: these callbacks run on the UI thread */
    jclass act_cls = (*env)->GetObjectClass(env, a->clazz);
    jmethodID get_window = (*env)->GetMethodID(env, act_cls, "getWindow", "()Landroid/view/Window;");
    jobject window = get_window ? (*env)->CallObjectMethod(env, a->clazz, get_window) : NULL;
    jobject decor = NULL;
    if (window) {
        jclass win_cls = (*env)->GetObjectClass(env, window);
        jmethodID get_decor = (*env)->GetMethodID(env, win_cls, "getDecorView", "()Landroid/view/View;");
        if (get_decor) decor = (*env)->CallObjectMethod(env, window, get_decor);
        (*env)->DeleteLocalRef(env, win_cls);
    }
    if (decor) {
        jclass view_cls = (*env)->GetObjectClass(env, decor);
        jmethodID set_vis = (*env)->GetMethodID(env, view_cls, "setSystemUiVisibility", "(I)V");
        if (set_vis) (*env)->CallVoidMethod(env, decor, set_vis, (jint)IMMERSIVE_FLAGS);
        (*env)->DeleteLocalRef(env, view_cls);
        (*env)->DeleteLocalRef(env, decor);
    }
    if (window) (*env)->DeleteLocalRef(env, window);
    (*env)->DeleteLocalRef(env, act_cls);
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        __android_log_write(ANDROID_LOG_WARN, "tanktics", "immersive mode: JNI call failed");
    }
}

static void on_focus(ANativeActivity *a, int has_focus) {
    if (has_focus) apply(a);
    if (orig_focus) orig_focus(a, has_focus);
}

static void on_resume(ANativeActivity *a) {
    apply(a);
    if (orig_resume) orig_resume(a);
}

void android_immersive_install(ANativeActivity *a) {
    if (orig_focus || orig_resume) return;
    orig_focus = a->callbacks->onWindowFocusChanged;
    orig_resume = a->callbacks->onResume;
    a->callbacks->onWindowFocusChanged = on_focus;
    a->callbacks->onResume = on_resume;
}
