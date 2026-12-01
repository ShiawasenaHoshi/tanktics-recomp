#include "android_assets.h"
#include <android/asset_manager.h>
#include <android/log.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "android_native_app_glue.h"

#define TAG "tanktics"
#define CHUNK (1024 * 1024)
#define PROGRESS_STEP (8 * 1024 * 1024)

static void pump_looper(struct android_app *app)
{
    int ident, events;
    struct android_poll_source *source;
    ident = ALooper_pollOnce(0, NULL, &events, (void **)&source);
    if (ident >= 0 && source) source->process(app, source);
}

static int mkdir_p(const char *path)
{
    char tmp[512];
    size_t len = strlen(path);
    if (len >= sizeof tmp) return -1;
    memcpy(tmp, path, len + 1);
    if (len > 0 && tmp[len - 1] == '/') tmp[len - 1] = 0;
    for (char *p = tmp + 1; *p; p++) {
        if (*p != '/') continue;
        *p = 0;
        if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
        *p = '/';
    }
    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) return -1;
    return 0;
}

static int parent_dir(const char *path, char *out, size_t outsz)
{
    const char *slash = strrchr(path, '/');
    if (!slash) {
        out[0] = 0;
        return 0;
    }
    size_t n = (size_t)(slash - path);
    if (n >= outsz) return -1;
    memcpy(out, path, n);
    out[n] = 0;
    return 0;
}

static int read_asset_small(AAssetManager *mgr, const char *name, char *buf, size_t bufsz)
{
    AAsset *a = AAssetManager_open(mgr, name, AASSET_MODE_BUFFER);
    if (!a) return -1;
    off_t len = AAsset_getLength(a);
    if (len < 0 || (size_t)len + 1 > bufsz) {
        AAsset_close(a);
        return -1;
    }
    memcpy(buf, AAsset_getBuffer(a), (size_t)len);
    buf[len] = 0;
    while (len > 0 && (buf[len - 1] == '\n' || buf[len - 1] == '\r')) buf[--len] = 0;
    AAsset_close(a);
    return 0;
}

static int read_installed_version(const char *base, char *buf, size_t bufsz)
{
    char path[512];
    snprintf(path, sizeof path, "%s/data_version.txt", base);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    if (!fgets(buf, (int)bufsz, f)) {
        fclose(f);
        return -1;
    }
    fclose(f);
    size_t n = strlen(buf);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    return 0;
}

static int read_manifest_line(AAsset *a, char *buf, size_t bufsz)
{
    size_t pos = 0;
    for (;;) {
        if (pos + 1 >= bufsz) return -1;
        char c;
        int n = AAsset_read(a, &c, 1);
        if (n < 0) return -1;
        if (n == 0) {
            if (pos == 0) return 1;
            break;
        }
        if (c == '\n') break;
        if (c != '\r') buf[pos++] = c;
    }
    buf[pos] = 0;
    return 0;
}

static int parse_manifest_line(char *line, char *path, size_t pathsz, uint64_t *size)
{
    char *sp = strrchr(line, ' ');
    if (!sp) return -1;
    *sp = 0;
    char *end = NULL;
    unsigned long long v = strtoull(sp + 1, &end, 10);
    if (!end || *end) return -1;
    *size = v;
    if (strlen(line) >= pathsz) return -1;
    strcpy(path, line);
    return 0;
}

static uint64_t manifest_total_bytes(AAssetManager *mgr)
{
    AAsset *a = AAssetManager_open(mgr, "manifest.txt", AASSET_MODE_STREAMING);
    if (!a) return 0;
    uint64_t total = 0;
    char line[512];
    for (;;) {
        int r = read_manifest_line(a, line, sizeof line);
        if (r > 0) break;
        if (r < 0) {
            AAsset_close(a);
            return 0;
        }
        if (!line[0]) continue;
        char path[384];
        uint64_t sz;
        if (parse_manifest_line(line, path, sizeof path, &sz) != 0) continue;
        total += sz;
    }
    AAsset_close(a);
    return total;
}

static int copy_one_asset(struct android_app *app, AAssetManager *mgr, const char *base,
                            const char *relpath, uint64_t expect,
                            uint64_t *done, uint64_t total, assets_progress_cb progress, void *ud,
                            uint64_t *since_progress)
{
    char dst[512], tmp[520], parent[512];
    snprintf(dst, sizeof dst, "%s/%s", base, relpath);
    snprintf(tmp, sizeof tmp, "%s.tmp", dst);
    if (parent_dir(relpath, parent, sizeof parent) == 0 && parent[0]) {
        char pfull[512];
        snprintf(pfull, sizeof pfull, "%s/%s", base, parent);
        if (mkdir_p(pfull) != 0) {
            __android_log_print(ANDROID_LOG_ERROR, TAG, "mkdir %s: %s", pfull, strerror(errno));
            return -1;
        }
    }
    AAsset *asset = AAssetManager_open(mgr, relpath, AASSET_MODE_STREAMING);
    if (!asset) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "missing asset %s", relpath);
        return -1;
    }
    FILE *out = fopen(tmp, "wb");
    if (!out) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "open %s: %s", tmp, strerror(errno));
        AAsset_close(asset);
        return -1;
    }
    static char chunk[CHUNK]; /* not on the stack: native thread stack is < 1 MB */
    uint64_t written = 0;
    for (;;) {
        if (app->destroyRequested) {
            fclose(out);
            unlink(tmp);
            AAsset_close(asset);
            return -1;
        }
        int n = AAsset_read(asset, chunk, sizeof chunk);
        if (n < 0) {
            fclose(out);
            unlink(tmp);
            AAsset_close(asset);
            return -1;
        }
        if (n == 0) break;
        if (fwrite(chunk, 1, (size_t)n, out) != (size_t)n) {
            fclose(out);
            unlink(tmp);
            AAsset_close(asset);
            return -1;
        }
        written += (uint64_t)n;
        *done += (uint64_t)n;
        *since_progress += (uint64_t)n;
        if (*since_progress >= PROGRESS_STEP && progress) {
            progress(*done, total, ud);
            *since_progress = 0;
        }
        pump_looper(app);
    }
    fclose(out);
    AAsset_close(asset);
    if (written != expect) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "size mismatch %s: %llu != %llu",
                            relpath, (unsigned long long)written, (unsigned long long)expect);
        unlink(tmp);
        return -1;
    }
    if (rename(tmp, dst) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "rename %s: %s", dst, strerror(errno));
        unlink(tmp);
        return -1;
    }
    return 0;
}

static int write_version_file(const char *base, const char *ver)
{
    char path[512], tmp[520];
    snprintf(path, sizeof path, "%s/data_version.txt", base);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return -1;
    if (fprintf(f, "%s\n", ver) < 0) {
        fclose(f);
        unlink(tmp);
        return -1;
    }
    fclose(f);
    if (rename(tmp, path) != 0) {
        unlink(tmp);
        return -1;
    }
    return 0;
}

int assets_install(struct android_app *app, assets_progress_cb progress, void *ud)
{
    const char *base = app->activity->internalDataPath;
    AAssetManager *mgr = app->activity->assetManager;

    char asset_ver[128];
    if (read_asset_small(mgr, "data_version.txt", asset_ver, sizeof asset_ver) != 0) return 0;

    char installed_ver[128];
    if (read_installed_version(base, installed_ver, sizeof installed_ver) == 0 &&
        strcmp(asset_ver, installed_ver) == 0)
        return 0;

    uint64_t total = manifest_total_bytes(mgr);
    if (total == 0) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "manifest.txt missing or empty");
        return -1;
    }

    AAsset *manifest = AAssetManager_open(mgr, "manifest.txt", AASSET_MODE_STREAMING);
    if (!manifest) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "manifest.txt open failed");
        return -1;
    }

    if (progress) progress(0, total, ud);

    uint64_t done = 0;
    uint64_t since_progress = PROGRESS_STEP;
    char line[512];
    for (;;) {
        int r = read_manifest_line(manifest, line, sizeof line);
        if (r > 0) break;
        if (r < 0) {
            AAsset_close(manifest);
            return -1;
        }
        if (!line[0]) continue;
        char relpath[384];
        uint64_t expect;
        if (parse_manifest_line(line, relpath, sizeof relpath, &expect) != 0) continue;
        if (copy_one_asset(app, mgr, base, relpath, expect, &done, total, progress, ud,
                           &since_progress) != 0) {
            AAsset_close(manifest);
            return -1;
        }
        pump_looper(app);
    }
    AAsset_close(manifest);

    if (progress) progress(done, total, ud);

    if (write_version_file(base, asset_ver) != 0) {
        __android_log_print(ANDROID_LOG_ERROR, TAG, "write data_version.txt failed");
        return -1;
    }
    return 0;
}