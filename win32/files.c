#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "recomp.h"
#include "imports.h"
#include "handles.h"
#include "paths.h"

extern uint32_t k32_last_error;
typedef struct { int fd; } File;

static void gstr(uint32_t a, char *buf, size_t cap) {
    uint32_t n = mem_strlen(a);
    if (n >= cap) n = (uint32_t)cap - 1;
    mem_read_block(a, buf, n);
    buf[n] = 0;
}

static uint32_t CreateFileA_(CPU *c) {
    char g[260], h[1024];
    gstr(ARG(0), g, sizeof g);
    uint32_t access = ARG(1), disp = ARG(4);
    if (path_guest_to_host(g, h, sizeof h)) { k32_last_error = 3; return 0xffffffffu; }
    int fl = (access & 0x40000000u) ? ((access & 0x80000000u) ? O_RDWR : O_WRONLY) : O_RDONLY;
    if (disp == 1) fl |= O_CREAT | O_EXCL;
    else if (disp == 2) fl |= O_CREAT | O_TRUNC;
    else if (disp == 4) fl |= O_CREAT;
    else if (disp == 5) fl |= O_TRUNC;
    int fd = open(h, fl, 0644);
    if (fd < 0) { k32_last_error = 2; fprintf(stderr, "[file] open %s (%s) failed\n", g, h); return 0xffffffffu; }
    File *f = malloc(sizeof *f); f->fd = fd;
    return handle_new(H_FILE, f);
}
static uint32_t ReadFile_(CPU *c) {
    File *f = handle_get(ARG(0), H_FILE);
    if (!f) { k32_last_error = 6; return 0; }
    uint32_t buf = ARG(1), n = ARG(2), done = 0;
    char tmp[65536];
    while (done < n) {
        uint32_t chunk = n - done < sizeof tmp ? n - done : (uint32_t)sizeof tmp;
        ssize_t r = read(f->fd, tmp, chunk);
        if (r <= 0) break;
        mem_write_block(buf + done, tmp, (uint32_t)r);
        done += (uint32_t)r;
    }
    if (ARG(3)) WMEM32(ARG(3), done);
    return 1;
}
static uint32_t WriteFile_(CPU *c) {
    if (ARG(0) == 0xffffffffu) {
        k32_last_error = 6;
        if (ARG(3)) WMEM32(ARG(3), 0);
        return 0;
    }
    File *f = handle_get(ARG(0), H_FILE);
    if (!f) {
        k32_last_error = 6;
        if (ARG(3)) WMEM32(ARG(3), 0);
        return 0;
    }
    char *tmp = malloc(ARG(2) ? ARG(2) : 1);
    mem_read_block(ARG(1), tmp, ARG(2));
    ssize_t w = write(f->fd, tmp, ARG(2));
    free(tmp);
    if (ARG(3)) WMEM32(ARG(3), w < 0 ? 0u : (uint32_t)w);
    return w >= 0;
}
static uint32_t SetFilePointer_(CPU *c) {
    File *f = handle_get(ARG(0), H_FILE);
    if (!f) { k32_last_error = 6; return 0xffffffffu; }
    off_t off = (off_t)(int32_t)ARG(1);
    if (ARG(2)) off = (off_t)(((uint64_t)MEM32(ARG(2)) << 32) | ARG(1));
    off_t r = lseek(f->fd, off, ARG(3) == 0 ? SEEK_SET : ARG(3) == 1 ? SEEK_CUR : SEEK_END);
    if (r < 0) { k32_last_error = 131; return 0xffffffffu; }
    if (ARG(2)) WMEM32(ARG(2), (uint32_t)((uint64_t)r >> 32));
    return (uint32_t)r;
}
static uint32_t SetEndOfFile_(CPU *c) { File *f = handle_get(ARG(0), H_FILE); return f && ftruncate(f->fd, lseek(f->fd, 0, SEEK_CUR)) == 0; }
static uint32_t FlushFileBuffers_(CPU *c) { (void)c; return 1; }
static uint32_t CloseHandle_(CPU *c) {
    File *f = handle_get(ARG(0), H_FILE);
    if (f) { close(f->fd); free(f); }
    handle_close(ARG(0));
    return 1;
}

typedef struct { DIR *d; char hostdir[1024]; char pattern[260]; } FindCtx;

static void guest_full(const char *g, char *full, size_t cap) {
    if (g[0] && g[1] == ':') snprintf(full, cap, "%s", g);
    else snprintf(full, cap, "%s%s", path_cwd(), g);
}

static int pat_match(const char *pat, const char *name) {
    if (!strcmp(name, ".") || !strcmp(name, "..")) return 0;
    if (!strcmp(pat, "*") || !strcmp(pat, "*.*")) return 1;
    if (pat[0] == '*' && pat[1] == '.') {
        const char *ext = pat + 1;
        const char *dot = strrchr(name, '.');
        return dot && !strcasecmp(dot, ext);
    }
    return !strcasecmp(pat, name);
}

static void fill_find_data(uint32_t addr, const char *name, const char *hostpath) {
    mem_fill(addr, 0, 318);
    struct stat st;
    uint32_t attr = 0x80u;
    uint32_t lo = 0, hi = 0;
    if (stat(hostpath, &st) == 0) {
        if (S_ISDIR(st.st_mode)) attr = 0x10u;
        else if (S_ISREG(st.st_mode)) {
            hi = (uint32_t)((uint64_t)st.st_size >> 32);
            lo = (uint32_t)st.st_size;
        }
    }
    WMEM32(addr, attr);
    WMEM32(addr + 28, hi);
    WMEM32(addr + 32, lo);
    size_t n = strlen(name);
    if (n > 259) n = 259;
    mem_write_block(addr + 44, name, (uint32_t)(n + 1));
    WMEM8(addr + 44 + (uint32_t)n, 0);
}

static int find_emit_first(FindCtx *fx, uint32_t data) {
    struct dirent *e;
    while ((e = readdir(fx->d))) {
        if (!pat_match(fx->pattern, e->d_name)) continue;
        char hp[1200];
        snprintf(hp, sizeof hp, "%s/%s", fx->hostdir, e->d_name);
        fill_find_data(data, e->d_name, hp);
        return 1;
    }
    return 0;
}

static uint32_t FindFirstFileA_(CPU *c) {
    char g[520], full[520], dirg[520], pat[260], hdir[1024];
    gstr(ARG(0), g, sizeof g);
    guest_full(g, full, sizeof full);
    const char *last = NULL;
    for (const char *p = full; *p; p++)
        if (*p == '\\' || *p == '/') last = p;
    if (!last) { k32_last_error = 3; return 0xffffffffu; }
    snprintf(dirg, sizeof dirg, "%.*s", (int)(last - full), full);
    snprintf(pat, sizeof pat, "%s", last + 1);
    if (path_guest_to_host(dirg, hdir, sizeof hdir)) { k32_last_error = 2; return 0xffffffffu; }
    DIR *d = opendir(hdir);
    if (!d) { k32_last_error = 2; return 0xffffffffu; }
    FindCtx *fx = calloc(1, sizeof *fx);
    fx->d = d;
    snprintf(fx->hostdir, sizeof fx->hostdir, "%s", hdir);
    snprintf(fx->pattern, sizeof fx->pattern, "%s", pat);
    if (!find_emit_first(fx, ARG(1))) {
        closedir(d);
        free(fx);
        k32_last_error = 2;
        return 0xffffffffu;
    }
    return handle_new(H_FIND, fx);
}

static uint32_t FindNextFileA_(CPU *c) {
    FindCtx *fx = handle_get(ARG(0), H_FIND);
    if (!fx) { k32_last_error = 6; return 0; }
    if (!find_emit_first(fx, ARG(1))) { k32_last_error = 18; return 0; }
    return 1;
}

static uint32_t FindClose_(CPU *c) {
    FindCtx *fx = handle_get(ARG(0), H_FIND);
    if (fx) { closedir(fx->d); free(fx); }
    handle_close(ARG(0));
    return 1;
}

static uint32_t GetFullPathNameA_(CPU *c) {
    char g[260], full[520];
    gstr(ARG(0), g, sizeof g);
    if (g[0] && g[1] == ':') snprintf(full, sizeof full, "%s", g);
    else snprintf(full, sizeof full, "%s%s", path_cwd(), g);
    uint32_t n = (uint32_t)strlen(full);
    if (n + 1 > ARG(1)) return n + 1;
    mem_write_block(ARG(2), full, n + 1);
    if (ARG(3)) { char *s = strrchr(full, '\\'); WMEM32(ARG(3), ARG(2) + (uint32_t)(s ? s + 1 - full : 0)); }
    return n;
}

static uint32_t GetTempPathA_(CPU *c) {
    const char *t = "C:\\TANKTICS\\";
    mem_write_block(ARG(1), t, 13);
    return 12;
}

static uint32_t GetDiskFreeSpaceA_(CPU *c) {
    if (ARG(1)) WMEM32(ARG(1), 8);
    if (ARG(2)) WMEM32(ARG(2), 512);
    if (ARG(3)) WMEM32(ARG(3), 200000);
    if (ARG(4)) WMEM32(ARG(4), 400000);
    return 1;
}

static uint32_t DeleteFileA_(CPU *c) {
    char g[260], h[1024];
    gstr(ARG(0), g, sizeof g);
    return path_guest_to_host(g, h, sizeof h) == 0 && unlink(h) == 0;
}

static uint32_t GetCurrentDirectoryA_(CPU *c) {
    const char *d = path_cwd();
    uint32_t n = (uint32_t)strlen(d);
    if (ARG(0) < n + 1) return n + 1;
    mem_write_block(ARG(1), d, n + 1);
    return n;
}
static uint32_t SetCurrentDirectoryA_(CPU *c) { char g[260]; gstr(ARG(0), g, sizeof g); path_set_cwd(g); return 1; }
static uint32_t GetLogicalDriveStringsA_(CPU *c) {
    static const char s[] = "C:\\\0D:\\\0";
    if (ARG(0) < sizeof s) return sizeof s;
    mem_write_block(ARG(1), s, sizeof s);
    return sizeof s - 1;
}
static uint32_t GetDriveTypeA_(CPU *c) {
    char g[8] = {0};
    if (ARG(0)) gstr(ARG(0), g, sizeof g);
    char d = (char)(g[0] & ~32);
    return d == 'D' ? 5u : d == 'C' ? 3u : 1u;
}

static const ImportDef defs[] = {
    {"KERNEL32.dll", "CreateFileA", CreateFileA_, 7, STDCALL},
    {"KERNEL32.dll", "ReadFile", ReadFile_, 5, STDCALL},
    {"KERNEL32.dll", "WriteFile", WriteFile_, 5, STDCALL},
    {"KERNEL32.dll", "SetFilePointer", SetFilePointer_, 4, STDCALL},
    {"KERNEL32.dll", "SetEndOfFile", SetEndOfFile_, 1, STDCALL},
    {"KERNEL32.dll", "FlushFileBuffers", FlushFileBuffers_, 1, STDCALL},
    {"KERNEL32.dll", "CloseHandle", CloseHandle_, 1, STDCALL},
    {"KERNEL32.dll", "FindFirstFileA", FindFirstFileA_, 2, STDCALL},
    {"KERNEL32.dll", "FindNextFileA", FindNextFileA_, 2, STDCALL},
    {"KERNEL32.dll", "FindClose", FindClose_, 1, STDCALL},
    {"KERNEL32.dll", "GetFullPathNameA", GetFullPathNameA_, 4, STDCALL},
    {"KERNEL32.dll", "GetCurrentDirectoryA", GetCurrentDirectoryA_, 2, STDCALL},
    {"KERNEL32.dll", "GetTempPathA", GetTempPathA_, 2, STDCALL},
    {"KERNEL32.dll", "GetDiskFreeSpaceA", GetDiskFreeSpaceA_, 5, STDCALL},
    {"KERNEL32.dll", "DeleteFileA", DeleteFileA_, 1, STDCALL},
    {"KERNEL32.dll", "SetCurrentDirectoryA", SetCurrentDirectoryA_, 1, STDCALL},
    {"KERNEL32.dll", "GetLogicalDriveStringsA", GetLogicalDriveStringsA_, 2, STDCALL},
    {"KERNEL32.dll", "GetDriveTypeA", GetDriveTypeA_, 1, STDCALL},
};

void files_register(void) { imports_register(defs, sizeof defs / sizeof defs[0]); }