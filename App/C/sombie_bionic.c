#define _GNU_SOURCE
#include "sombie_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <dlfcn.h>
#include <pthread.h>
#include <sched.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/types.h>
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#include <locale.h>
#include <wchar.h>
#include <wctype.h>
#include <limits.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <zlib.h>
#include <math.h>

#if defined(__APPLE__)
#include <sys/param.h>
#include <sys/sysctl.h>
#include <mach-o/dyld.h>
#endif

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

extern void *sombie_net_lookup(const char *name);
extern void *sombie_audio_lookup(const char *name);
extern void *sombie_sdl_lookup(const char *name, int *is_weak);
extern void *sombie_wgpu_lookup(const char *name, int *is_weak);

// ---------------------------------------------------------------------------
// Errno (bionic/Linux values live in our own thread-local slot)
// ---------------------------------------------------------------------------

static _Thread_local int g_bionic_errno;

int *sombie_errno_ptr(void) { return &g_bionic_errno; }

#if defined(__APPLE__)
static const struct { int bionic; int darwin; } k_errno_map[] = {
    { 0, 0 }, { 1, 1 }, { 2, 2 }, { 3, 3 }, { 4, 4 }, { 5, 5 }, { 6, 6 }, { 7, 7 },
    { 8, 8 }, { 9, 9 }, { 10, 10 }, { 11, 35 }, { 12, 12 }, { 13, 13 }, { 14, 14 },
    { 15, 15 }, { 16, 16 }, { 17, 17 }, { 18, 18 }, { 19, 19 }, { 20, 20 }, { 21, 21 },
    { 22, 22 }, { 23, 23 }, { 24, 24 }, { 25, 25 }, { 26, 26 }, { 27, 27 }, { 28, 28 },
    { 29, 29 }, { 30, 30 }, { 31, 31 }, { 32, 32 }, { 33, 33 }, { 34, 34 }, { 35, 11 },
    { 36, 63 }, { 37, 77 }, { 38, 78 }, { 39, 66 }, { 40, 62 }, { 42, 91 }, { 43, 90 },
    { 60, 99 }, { 61, 96 }, { 62, 101 }, { 63, 98 }, { 66, 71 }, { 67, 97 }, { 71, 100 },
    { 72, 95 }, { 74, 94 }, { 75, 84 }, { 84, 92 }, { 87, 68 }, { 88, 38 }, { 89, 39 },
    { 90, 40 }, { 91, 41 }, { 92, 42 }, { 93, 43 }, { 94, 44 }, { 95, 45 }, { 96, 46 },
    { 97, 47 }, { 98, 48 }, { 99, 49 }, { 100, 50 }, { 101, 51 }, { 102, 52 }, { 103, 53 },
    { 104, 54 }, { 105, 55 }, { 106, 56 }, { 107, 57 }, { 108, 58 }, { 109, 59 }, { 110, 60 },
    { 111, 61 }, { 112, 64 }, { 113, 65 }, { 114, 37 }, { 115, 36 }, { 116, 70 }, { 122, 69 },
    { 125, 89 }, { 130, 104 }, { 131, 103 },
};

static int bionic_to_darwin_errno(int b) {
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(k_errno_map); i++)
        if (k_errno_map[i].bionic == b) return k_errno_map[i].darwin;
    return b;
}
static int darwin_to_bionic_errno(int d) {
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(k_errno_map); i++)
        if (k_errno_map[i].darwin == d) return k_errno_map[i].bionic;
    return d;
}
#else
#define bionic_to_darwin_errno(e) (e)
#define darwin_to_bionic_errno(e) (e)
#endif

static void sync_bionic_errno_from_darwin(void) {
    g_bionic_errno = darwin_to_bionic_errno(errno);
}
static void set_bionic_errno(int b) { g_bionic_errno = b; }

void sombie_sync_errno_from_darwin(void) { sync_bionic_errno_from_darwin(); }
int sombie_darwin_to_bionic_errno(int e) { return darwin_to_bionic_errno(e); }
int sombie_bionic_to_darwin_errno(int e) { return bionic_to_darwin_errno(e); }
void sombie_set_bionic_errno_value(int e) { set_bionic_errno(e); }

int *sombie___errno(void) {
    return &g_bionic_errno;
}

// ---------------------------------------------------------------------------
// Data symbols libmain / libc++_shared expect
// ---------------------------------------------------------------------------

#define SOMBIE_BIONIC_FILE_SIZE 152
static unsigned char sombie_sF[3 * SOMBIE_BIONIC_FILE_SIZE] __attribute__((aligned(8)));
FILE *sombie_stdin = (FILE *)(void *)&sombie_sF[0];
FILE *sombie_stdout = (FILE *)(void *)&sombie_sF[SOMBIE_BIONIC_FILE_SIZE];
FILE *sombie_stderr = (FILE *)(void *)&sombie_sF[2 * SOMBIE_BIONIC_FILE_SIZE];
static char sombie_empty_sl_iid;

static int bionic_file_index(FILE *f) {
    uintptr_t p = (uintptr_t)f;
    uintptr_t base = (uintptr_t)&sombie_sF[0];
    if (p >= base && p < base + sizeof(sombie_sF)) {
        uintptr_t off = p - base;
        if (off % SOMBIE_BIONIC_FILE_SIZE == 0) return (int)(off / SOMBIE_BIONIC_FILE_SIZE);
    }
    return -1;
}

static FILE *map_file(FILE *f) {
    if (!f) return NULL;
    int idx = bionic_file_index(f);
    switch (idx) {
        case 0: return stdin;
        case 1: return stdout;
        case 2: return stderr;
        default: return f;
    }
}

FILE *sombie_file_actual(FILE *f) { return map_file(f); }

// ---------------------------------------------------------------------------
// Logging / android
// ---------------------------------------------------------------------------

int sombie___android_log_write(int prio, const char *tag, const char *text) {
    (void)prio;
    sombie_log("[android:%s] %s", tag ? tag : "?", text ? text : "");
    return 0;
}

int sombie___android_log_print(int prio, const char *tag, const char *fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    return sombie___android_log_write(prio, tag, buf);
}

void sombie_android_set_abort_message(const char *msg) {
    sombie_log("[android] abort message: %s", msg ? msg : "");
}

int sombie___system_property_get(const char *name, char *value) {
    if (!name || !value) return 0;
    static int logged;
    if (!logged) { logged = 1; sombie_log("[shim] __system_property_get(%s)", name); }
    const char *v = "";
    if (strcmp(name, "ro.build.version.sdk") == 0) v = "33";
    else if (strcmp(name, "ro.build.version.release") == 0) v = "13";
    else if (strcmp(name, "ro.product.model") == 0) v = "iPhone";
    else if (strcmp(name, "ro.product.manufacturer") == 0) v = "Apple";
    else if (strcmp(name, "ro.product.cpu.abi") == 0) v = "arm64-v8a";
    else if (strcmp(name, "ro.hardware") == 0) v = "iphone";
    else if (strcmp(name, "ro.debuggable") == 0) v = "0";
    size_t len = strlen(v);
    memcpy(value, v, len + 1);
    return (int)len;
}

unsigned long sombie_getauxval(unsigned long type) {
    static int logged;
    if (!logged) { logged = 1; sombie_log("[shim] getauxval(%lu)", type); }
    switch (type) {
        case 6: return 4096; // AT_PAGESZ
        case 16: return (1u << 1) | (1u << 7) | (1u << 8) | (1u << 9); // AT_HWCAP (ASIMD etc)
        case 26: return 100; // AT_CLKTCK
        default: return 0;
    }
}

void sombie___stack_chk_fail(void) {
    sombie_log("[shim] *** stack smashing detected ***");
    sombie_log_flush();
    abort();
}

void sombie___assert2(const char *file, int line, const char *func, const char *expr) {
    sombie_log("[assert] %s:%d %s: assertion failed: %s", file ? file : "?", line, func ? func : "?", expr ? expr : "?");
    sombie_log_flush();
    abort();
}

int sombie___ctype_get_mb_cur_max(void) { return 1; }

int sombie___register_atfork(void *prepare, void *parent, void *child, void *dso) {
    (void)prepare; (void)parent; (void)child; (void)dso;
    return 0;
}

// ---------------------------------------------------------------------------
// Foritified libc entry points
// ---------------------------------------------------------------------------

void *sombie___memcpy_chk(void *dst, const void *src, size_t n, size_t dst_size) {
    if (n > dst_size) sombie_log("[shim] __memcpy_chk overflow: %zu > %zu", n, dst_size);
    return memcpy(dst, src, n);
}
void *sombie___memmove_chk(void *dst, const void *src, size_t n, size_t dst_size) {
    if (n > dst_size) sombie_log("[shim] __memmove_chk overflow: %zu > %zu", n, dst_size);
    return memmove(dst, src, n);
}
void *sombie___memset_chk(void *dst, int c, size_t n, size_t dst_size) {
    if (n > dst_size) sombie_log("[shim] __memset_chk overflow: %zu > %zu", n, dst_size);
    return memset(dst, c, n);
}
size_t sombie___strlen_chk(const char *s, size_t maxlen) {
    size_t n = strlen(s);
    if (n >= maxlen) sombie_log("[shim] __strlen_chk truncated at %zu", maxlen);
    return n;
}
char *sombie___strchr_chk(const char *s, int c, size_t maxlen) {
    for (size_t i = 0; i < maxlen; i++) {
        if (s[i] == (char)c) return (char *)&s[i];
        if (s[i] == 0) break;
    }
    return NULL;
}
ssize_t sombie___write_chk(int fd, const void *buf, size_t count, size_t buf_size) {
    if (count > buf_size) sombie_log("[shim] __write_chk overflow: %zu > %zu", count, buf_size);
    ssize_t r = write(fd, buf, count);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
size_t sombie___fread_chk(void *buf, size_t size, size_t count, FILE *fp, size_t bos) {
    if (size && count > bos / size) sombie_log("[shim] __fread_chk overflow: %zu*%zu > %zu", size, count, bos);
    FILE *df = map_file(fp);
    size_t r = fread(buf, size, count, df);
    if (ferror(df)) sync_bionic_errno_from_darwin();
    return r;
}
size_t sombie___fwrite_chk(const void *buf, size_t size, size_t count, FILE *fp, size_t bos) {
    if (size && count > bos / size) sombie_log("[shim] __fwrite_chk overflow: %zu*%zu > %zu", size, count, bos);
    FILE *df = map_file(fp);
    size_t r = fwrite(buf, size, count, df);
    if (ferror(df)) sync_bionic_errno_from_darwin();
    return r;
}
int sombie___vsnprintf_chk(char *dst, size_t size, int flags, size_t dst_size, const char *fmt, va_list ap) {
    if (size > dst_size) sombie_log("[shim] __vsnprintf_chk overflow: %zu > %zu", size, dst_size);
    (void)flags;
    return vsnprintf(dst, size, fmt, ap);
}

// ---------------------------------------------------------------------------
// stdio wrappers (map bionic __sF streams onto the host's stdio streams)
// ---------------------------------------------------------------------------

FILE *sombie_fopen(const char *path, const char *mode) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    FILE *f = fopen(path, mode);
    if (!f) sync_bionic_errno_from_darwin();
    return f;
}
FILE *sombie_fdopen(int fd, const char *mode) {
    FILE *f = fdopen(fd, mode);
    if (!f) sync_bionic_errno_from_darwin();
    return f;
}
int sombie_fclose(FILE *f) {
    int r = fclose(map_file(f));
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_fflush(FILE *f) {
    int r = fflush(map_file(f));
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
size_t sombie_fread(void *buf, size_t size, size_t n, FILE *f) {
    FILE *df = map_file(f);
    size_t r = fread(buf, size, n, df);
    if (ferror(df)) sync_bionic_errno_from_darwin();
    return r;
}
size_t sombie_fwrite(const void *buf, size_t size, size_t n, FILE *f) {
    FILE *df = map_file(f);
    size_t r = fwrite(buf, size, n, df);
    if (ferror(df)) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_fseek(FILE *f, long off, int whence) {
    int r = fseek(map_file(f), off, whence);
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
long sombie_ftell(FILE *f) {
    long r = ftell(map_file(f));
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_fseeko(FILE *f, off_t off, int whence) {
    int r = fseeko(map_file(f), off, whence);
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
off_t sombie_ftello(FILE *f) {
    off_t r = ftello(map_file(f));
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_fgetc(FILE *f) { return fgetc(map_file(f)); }
int sombie_getc(FILE *f) { return getc(map_file(f)); }
char *sombie_fgets(char *s, int n, FILE *f) { return fgets(s, n, map_file(f)); }
int sombie_fputc(int c, FILE *f) { int r = fputc(c, map_file(f)); if (r == EOF) sync_bionic_errno_from_darwin(); return r; }
int sombie_fputs(const char *s, FILE *f) { int r = fputs(s, map_file(f)); if (r == EOF) sync_bionic_errno_from_darwin(); return r; }
int sombie_putchar(int c) { return putchar(c); }
int sombie_puts(const char *s) { return puts(s); }
int sombie_feof(FILE *f) { return feof(map_file(f)); }
int sombie_ferror(FILE *f) { return ferror(map_file(f)); }
void sombie_clearerr(FILE *f) { clearerr(map_file(f)); }
int sombie_fileno(FILE *f) { return fileno(map_file(f)); }
int sombie_setvbuf(FILE *f, char *buf, int mode, size_t size) { return setvbuf(map_file(f), buf, mode, size); }
int sombie_ungetc(int c, FILE *f) { return ungetc(c, map_file(f)); }
int sombie_fprintf(FILE *f, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vfprintf(map_file(f), fmt, ap);
    va_end(ap);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_vfprintf(FILE *f, const char *fmt, va_list ap) {
    int r = vfprintf(map_file(f), fmt, ap);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_fscanf(FILE *f, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vfscanf(map_file(f), fmt, ap);
    va_end(ap);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_sscanf(const char *s, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vsscanf(s, fmt, ap);
    va_end(ap);
    return r;
}
int sombie_vsscanf(const char *s, const char *fmt, va_list ap) { return vsscanf(s, fmt, ap); }
int sombie_printf(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vprintf(fmt, ap);
    va_end(ap);
    return r;
}
int sombie_sprintf(char *dst, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vsprintf(dst, fmt, ap);
    va_end(ap);
    return r;
}
int sombie_snprintf(char *dst, size_t n, const char *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vsnprintf(dst, n, fmt, ap);
    va_end(ap);
    return r;
}
int sombie_vsnprintf(char *dst, size_t n, const char *fmt, va_list ap) { return vsnprintf(dst, n, fmt, ap); }
int sombie_vasprintf(char **out, const char *fmt, va_list ap) { return vasprintf(out, fmt, ap); }
int sombie_swprintf(wchar_t *dst, size_t n, const wchar_t *fmt, ...) {
    va_list ap; va_start(ap, fmt);
    int r = vswprintf(dst, n, fmt, ap);
    va_end(ap);
    return r;
}
int sombie_fputwc(wint_t c, FILE *f) { return fputwc(c, map_file(f)); }
wint_t sombie_getwc(FILE *f) { return getwc(map_file(f)); }
wint_t sombie_ungetwc(wint_t c, FILE *f) { return ungetwc(c, map_file(f)); }
int sombie_remove(const char *p) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb)); int r = remove(p); if (r != 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_rename(const char *a, const char *b) {
    char pa[PATH_MAX], pb[PATH_MAX]; a = sombie_remap_game_path(a, pa, sizeof(pa)); b = sombie_remap_game_path(b, pb, sizeof(pb)); int r = rename(a, b); if (r != 0) sync_bionic_errno_from_darwin(); return r; }
FILE *sombie_fopen64(const char *path, const char *mode) { return sombie_fopen(path, mode); }

// ---------------------------------------------------------------------------
// File system / process wrappers with flag and errno translation
// ---------------------------------------------------------------------------

static int bionic_flags_to_darwin(int bflags) {
#if defined(__APPLE__)
    int d = bflags & O_ACCMODE;
    if (bflags & 0x40) d |= O_CREAT;
    if (bflags & 0x80) d |= O_EXCL;
    if (bflags & 0x100) d |= O_NOCTTY;
    if (bflags & 0x200) d |= O_TRUNC;
    if (bflags & 0x400) d |= O_APPEND;
    if (bflags & 0x800) d |= O_NONBLOCK;
    if (bflags & 0x1000) d |= O_DSYNC;
    if (bflags & 0x10000) d |= O_DIRECTORY;
    if (bflags & 0x20000) d |= O_NOFOLLOW;
    if (bflags & 0x80000) d |= O_CLOEXEC;
    if (bflags & 0x101000) d |= O_SYNC;
    return d;
#else
    return bflags;
#endif
}

static int darwin_flags_to_bionic(int dflags) {
#if defined(__APPLE__)
    int b = dflags & O_ACCMODE;
    if (dflags & O_CREAT) b |= 0x40;
    if (dflags & O_EXCL) b |= 0x80;
    if (dflags & O_NOCTTY) b |= 0x100;
    if (dflags & O_TRUNC) b |= 0x200;
    if (dflags & O_APPEND) b |= 0x400;
    if (dflags & O_NONBLOCK) b |= 0x800;
    if (dflags & O_DSYNC) b |= 0x1000;
    if (dflags & O_DIRECTORY) b |= 0x10000;
    if (dflags & O_NOFOLLOW) b |= 0x20000;
    if (dflags & O_CLOEXEC) b |= 0x80000;
    if (dflags & O_SYNC) b |= 0x101000;
    return b;
#else
    return dflags;
#endif
}

int sombie_open_mode(const char *path, int flags, unsigned int mode) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    int r = open(path, bionic_flags_to_darwin(flags), (mode_t)mode);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_open(const char *path, int flags, ...) {
    unsigned int mode = 0;
    if (flags & (0x40 | 0x410000)) {
        va_list ap; va_start(ap, flags); mode = (unsigned int)va_arg(ap, int); va_end(ap);
    }
    return sombie_open_mode(path, flags, mode);
}
int sombie_openat_mode(int dirfd, const char *path, int flags, unsigned int mode) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    int dfd = dirfd;
#if defined(__APPLE__)
    if (dfd == -100) dfd = AT_FDCWD;
#endif
    int r = openat(dfd, path, bionic_flags_to_darwin(flags), (mode_t)mode);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_openat(int dirfd, const char *path, int flags, ...) {
    unsigned int mode = 0;
    if (flags & (0x40 | 0x410000)) {
        va_list ap; va_start(ap, flags); mode = (unsigned int)va_arg(ap, int); va_end(ap);
    }
    return sombie_openat_mode(dirfd, path, flags, mode);
}
int sombie_close(int fd) { int r = close(fd); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
ssize_t sombie_read(int fd, void *buf, size_t n) { ssize_t r = read(fd, buf, n); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
ssize_t sombie_write(int fd, const void *buf, size_t n) { ssize_t r = write(fd, buf, n); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
ssize_t sombie_pread(int fd, void *buf, size_t n, off_t off) { ssize_t r = pread(fd, buf, n, off); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
ssize_t sombie_pwrite(int fd, const void *buf, size_t n, off_t off) { ssize_t r = pwrite(fd, buf, n, off); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
off_t sombie_lseek(int fd, off_t off, int whence) { off_t r = lseek(fd, off, whence); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_pipe(int fds[2]) { int r = pipe(fds); if (r != 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_dup2(int oldfd, int newfd) { int r = dup2(oldfd, newfd); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_dup(int fd) { int r = dup(fd); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_fsync(int fd) { int r = fsync(fd); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_fdatasync(int fd) {
#if defined(__APPLE__)
    int r = fsync(fd);
#else
    int r = fdatasync(fd);
#endif
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_ftruncate(int fd, off_t len) { int r = ftruncate(fd, len); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_truncate(const char *p, off_t len) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb)); int r = truncate(p, len); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_mkdir(const char *p, mode_t m) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb)); int r = mkdir(p, m); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_rmdir(const char *p) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb)); int r = rmdir(p); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_unlink(const char *p) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb)); int r = unlink(p); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_unlinkat(int dirfd, const char *p, int flags) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb));
    int dfd = dirfd;
#if defined(__APPLE__)
    if (dfd == -100) dfd = AT_FDCWD;
    int dflags = 0;
    if (flags & 0x200) dflags |= AT_REMOVEDIR;
    int r = unlinkat(dfd, p, dflags);
#else
    int r = unlinkat(dfd, p, flags);
#endif
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_chmod(const char *p, mode_t m) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb)); int r = chmod(p, m); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_fchmod(int fd, mode_t m) { int r = fchmod(fd, m); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_fchmodat(int dirfd, const char *p, mode_t m, int flags) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb));
    int dfd = dirfd;
#if defined(__APPLE__)
    if (dfd == -100) dfd = AT_FDCWD;
    (void)flags;
    int r = fchmodat(dfd, p, m, 0);
#else
    int r = fchmodat(dfd, p, m, flags);
#endif
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_chdir(const char *p) {
    char pb[PATH_MAX]; p = sombie_remap_game_path(p, pb, sizeof(pb)); int r = chdir(p); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
char *sombie_getcwd(char *buf, size_t size) {
    if (!buf) {
        size_t cap = size ? size : PATH_MAX;
        buf = (char *)malloc(cap);
        if (!buf) { set_bionic_errno(12); return NULL; }
        size = cap;
    }
    char *r = getcwd(buf, size);
    if (!r) sync_bionic_errno_from_darwin();
    return r;
}
char *sombie_realpath(const char *path, char *resolved) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    char *r;
    int allocated = 0;
    if (!resolved) {
        resolved = (char *)malloc(PATH_MAX);
        if (!resolved) { set_bionic_errno(12); return NULL; }
        allocated = 1;
    }
    r = realpath(path, resolved);
    if (!r) {
        sync_bionic_errno_from_darwin();
        if (allocated) free(resolved);
    }
    return r;
}
ssize_t sombie_readlink(const char *path, char *buf, size_t sz) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb)); ssize_t r = readlink(path, buf, sz); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_symlink(const char *a, const char *b) {
    char pa[PATH_MAX], pb[PATH_MAX]; a = sombie_remap_game_path(a, pa, sizeof(pa)); b = sombie_remap_game_path(b, pb, sizeof(pb)); int r = symlink(a, b); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_link(const char *a, const char *b) {
    char pa[PATH_MAX], pb[PATH_MAX]; a = sombie_remap_game_path(a, pa, sizeof(pa)); b = sombie_remap_game_path(b, pb, sizeof(pb)); int r = link(a, b); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_mkstemp(char *tmpl) { int r = mkstemp(tmpl); if (r < 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_utimensat(int dirfd, const char *path, const struct timespec times[2], int flags) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    int dfd = dirfd;
#if defined(__APPLE__)
    if (dfd == -100) dfd = AT_FDCWD;
    (void)flags;
#else
    (void)flags;
#endif
    int r = utimensat(dfd, path, times, 0);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_fcntl_arg(int fd, int cmd, uintptr_t arg) {
#if defined(__APPLE__)
    if (cmd == 3) { // F_GETFL
        int r = fcntl(fd, F_GETFL);
        if (r < 0) sync_bionic_errno_from_darwin();
        else return darwin_flags_to_bionic(r);
        return r;
    }
    if (cmd == 4) { // F_SETFL
        int r = fcntl(fd, F_SETFL, bionic_flags_to_darwin((int)arg));
        if (r < 0) sync_bionic_errno_from_darwin();
        return r;
    }
    if (cmd == 1030) cmd = F_DUPFD_CLOEXEC;
    else if (cmd == 6) cmd = F_SETLK;
    else if (cmd == 7) cmd = F_SETLKW;
    else if (cmd == 5) cmd = F_GETLK;
#endif
    int r;
    if (cmd == 0 || cmd == 1030 || cmd == 6 || cmd == 7 || cmd == 5)
        r = fcntl(fd, cmd, arg);
    else
        r = fcntl(fd, cmd, (int)arg);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_fcntl(int fd, int cmd, ...) {
    va_list ap; va_start(ap, cmd); uintptr_t arg = (uintptr_t)va_arg(ap, long); va_end(ap);
    return sombie_fcntl_arg(fd, cmd, arg);
}
int sombie_ioctl_arg(int fd, unsigned long req, void *arg) {
#if defined(__APPLE__)
    if (req == 0x5421) req = FIONBIO;
    else if (req == 0x541B) req = FIONREAD;
#endif
    int r = ioctl(fd, req, arg);
    if (r < 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_ioctl(int fd, unsigned long req, ...) {
    va_list ap; va_start(ap, req); void *arg = va_arg(ap, void *); va_end(ap);
    return sombie_ioctl_arg(fd, req, arg);
}
ssize_t sombie_sendfile(int out_fd, int in_fd, off_t *offset, size_t count) {
    off_t pos = offset ? *offset : 0;
    if (!offset) { off_t cur = lseek(in_fd, 0, SEEK_CUR); if (cur >= 0) pos = cur; }
    char buf[65536];
    size_t done = 0;
    while (done < count) {
        size_t want = count - done;
        if (want > sizeof(buf)) want = sizeof(buf);
        ssize_t n = pread(in_fd, buf, want, pos);
        if (n < 0) { sync_bionic_errno_from_darwin(); return -1; }
        if (n == 0) break;
        ssize_t w = 0;
        while (w < n) {
            ssize_t k = write(out_fd, buf + w, (size_t)(n - w));
            if (k < 0) { sync_bionic_errno_from_darwin(); return -1; }
            w += k;
        }
        pos += n;
        done += (size_t)n;
    }
    if (offset) *offset = pos;
    else lseek(in_fd, pos, SEEK_SET);
    return (ssize_t)done;
}

// ---------------------------------------------------------------------------
// stat / dirent / statvfs
// ---------------------------------------------------------------------------

typedef struct {
    uint64_t st_dev;
    uint64_t st_ino;
    uint32_t st_mode;
    uint32_t st_nlink;
    uint32_t st_uid;
    uint32_t st_gid;
    uint64_t st_rdev;
    uint64_t __pad1;
    int64_t st_size;
    int32_t st_blksize;
    int32_t __pad2;
    int64_t st_blocks;
    struct { int64_t tv_sec; int64_t tv_nsec; } st_atim;
    struct { int64_t tv_sec; int64_t tv_nsec; } st_mtim;
    struct { int64_t tv_sec; int64_t tv_nsec; } st_ctim;
    uint32_t __unused4;
    uint32_t __unused5;
} sombie_bionic_stat;

static void fill_bionic_stat(sombie_bionic_stat *out, const struct stat *st) {
    memset(out, 0, sizeof(*out));
    out->st_dev = (uint64_t)st->st_dev;
    out->st_ino = (uint64_t)st->st_ino;
    out->st_mode = (uint32_t)st->st_mode;
    out->st_nlink = (uint32_t)st->st_nlink;
    out->st_uid = (uint32_t)st->st_uid;
    out->st_gid = (uint32_t)st->st_gid;
    out->st_rdev = (uint64_t)st->st_rdev;
    out->st_size = (int64_t)st->st_size;
    out->st_blksize = (int32_t)st->st_blksize;
    out->st_blocks = (int64_t)st->st_blocks;
#if defined(__APPLE__)
    out->st_atim.tv_sec = st->st_atimespec.tv_sec;
    out->st_atim.tv_nsec = st->st_atimespec.tv_nsec;
    out->st_mtim.tv_sec = st->st_mtimespec.tv_sec;
    out->st_mtim.tv_nsec = st->st_mtimespec.tv_nsec;
    out->st_ctim.tv_sec = st->st_ctimespec.tv_sec;
    out->st_ctim.tv_nsec = st->st_ctimespec.tv_nsec;
#else
    out->st_atim.tv_sec = st->st_atim.tv_sec;
    out->st_atim.tv_nsec = st->st_atim.tv_nsec;
    out->st_mtim.tv_sec = st->st_mtim.tv_sec;
    out->st_mtim.tv_nsec = st->st_mtim.tv_nsec;
    out->st_ctim.tv_sec = st->st_ctim.tv_sec;
    out->st_ctim.tv_nsec = st->st_ctim.tv_nsec;
#endif
}

int sombie_stat(const char *path, void *buf) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    struct stat st;
    int r = stat(path, &st);
    if (r != 0) { sync_bionic_errno_from_darwin(); return -1; }
    fill_bionic_stat((sombie_bionic_stat *)buf, &st);
    return 0;
}

int sombie_lstat(const char *path, void *buf) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    struct stat st;
    int r = lstat(path, &st);
    if (r != 0) { sync_bionic_errno_from_darwin(); return -1; }
    fill_bionic_stat((sombie_bionic_stat *)buf, &st);
    return 0;
}

int sombie_fstat(int fd, void *buf) {
    struct stat st;
    int r = fstat(fd, &st);
    if (r != 0) { sync_bionic_errno_from_darwin(); return -1; }
    fill_bionic_stat((sombie_bionic_stat *)buf, &st);
    return 0;
}

typedef struct {
    uint64_t d_ino;
    int64_t d_off;
    uint16_t d_reclen;
    uint8_t d_type;
    char d_name[256];
} sombie_bionic_dirent;

typedef struct {
    DIR *host;
    sombie_bionic_dirent ent;
    int owned;
} sombie_dirstream;

DIR *sombie_opendir(const char *path) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    DIR *d = opendir(path);
    if (!d) { sync_bionic_errno_from_darwin(); return NULL; }
    sombie_dirstream *s = (sombie_dirstream *)calloc(1, sizeof(*s));
    if (!s) { closedir(d); set_bionic_errno(12); return NULL; }
    s->host = d;
    s->owned = 1;
    return (DIR *)s;
}

DIR *sombie_fdopendir(int fd) {
    int dupfd = dup(fd);
    if (dupfd < 0) { sync_bionic_errno_from_darwin(); return NULL; }
    DIR *d = fdopendir(dupfd);
    if (!d) { close(dupfd); sync_bionic_errno_from_darwin(); return NULL; }
    sombie_dirstream *s = (sombie_dirstream *)calloc(1, sizeof(*s));
    if (!s) { closedir(d); set_bionic_errno(12); return NULL; }
    s->host = d;
    s->owned = 1;
    return (DIR *)s;
}

struct dirent *sombie_readdir(DIR *dir) {
    sombie_dirstream *s = (sombie_dirstream *)dir;
    if (!s || !s->host) { set_bionic_errno(9); return NULL; }
#if defined(__APPLE__)
    errno = 0;
    struct dirent *de = readdir(s->host);
    if (!de) { if (errno) sync_bionic_errno_from_darwin(); return NULL; }
    memset(&s->ent, 0, sizeof(s->ent));
    s->ent.d_ino = (uint64_t)de->d_ino;
    s->ent.d_off = (int64_t)de->d_seekoff;
    s->ent.d_reclen = (uint16_t)(sizeof(sombie_bionic_dirent) - sizeof(s->ent.d_name) + strlen(de->d_name) + 1);
    s->ent.d_type = de->d_type;
    snprintf(s->ent.d_name, sizeof(s->ent.d_name), "%s", de->d_name);
#else
    errno = 0;
    struct dirent *de = readdir(s->host);
    if (!de) { if (errno) sync_bionic_errno_from_darwin(); return NULL; }
    memset(&s->ent, 0, sizeof(s->ent));
    s->ent.d_ino = (uint64_t)de->d_ino;
    s->ent.d_off = (int64_t)de->d_off;
    s->ent.d_reclen = (uint16_t)(sizeof(sombie_bionic_dirent) - sizeof(s->ent.d_name) + strlen(de->d_name) + 1);
    s->ent.d_type = de->d_type;
    snprintf(s->ent.d_name, sizeof(s->ent.d_name), "%s", de->d_name);
#endif
    return (struct dirent *)&s->ent;
}

int sombie_closedir(DIR *dir) {
    sombie_dirstream *s = (sombie_dirstream *)dir;
    if (!s) { set_bionic_errno(9); return -1; }
    int r = s->host ? closedir(s->host) : 0;
    if (r != 0) sync_bionic_errno_from_darwin();
    free(s);
    return r;
}

typedef struct {
    unsigned long f_bsize;
    unsigned long f_frsize;
    uint64_t f_blocks;
    uint64_t f_bfree;
    uint64_t f_bavail;
    uint64_t f_files;
    uint64_t f_ffree;
    uint64_t f_favail;
    unsigned long f_fsid;
    unsigned long f_flag;
    unsigned long f_namemax;
    uint32_t __reserved[6];
} sombie_bionic_statvfs;

int sombie_statvfs(const char *path, void *buf) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    struct statvfs sv;
#if defined(__APPLE__)
    // macOS has statvfs; fall back to statfs if it is missing.
    if (statvfs(path, &sv) == 0) {
        sombie_bionic_statvfs *o = (sombie_bionic_statvfs *)buf;
        memset(o, 0, sizeof(*o));
        o->f_bsize = sv.f_bsize;
        o->f_frsize = sv.f_frsize ? sv.f_frsize : sv.f_bsize;
        o->f_blocks = sv.f_blocks;
        o->f_bfree = sv.f_bfree;
        o->f_bavail = sv.f_bavail;
        o->f_files = sv.f_files;
        o->f_ffree = sv.f_ffree;
        o->f_favail = sv.f_ffree;
        o->f_fsid = (unsigned long)sv.f_fsid;
        o->f_flag = sv.f_flag;
        o->f_namemax = sv.f_namemax;
        return 0;
    }
    sync_bionic_errno_from_darwin();
    return -1;
#else
    if (statvfs(path, &sv) != 0) { sync_bionic_errno_from_darwin(); return -1; }
    sombie_bionic_statvfs *o = (sombie_bionic_statvfs *)buf;
    memset(o, 0, sizeof(*o));
    o->f_bsize = sv.f_bsize;
    o->f_frsize = sv.f_frsize;
    o->f_blocks = sv.f_blocks;
    o->f_bfree = sv.f_bfree;
    o->f_bavail = sv.f_bavail;
    o->f_files = sv.f_files;
    o->f_ffree = sv.f_ffree;
    o->f_favail = sv.f_favail;
    o->f_fsid = (unsigned long)sv.f_fsid;
    o->f_flag = sv.f_flag;
    o->f_namemax = sv.f_namemax;
    return 0;
#endif
}

long sombie_pathconf(const char *path, int name) {
    char pb[PATH_MAX]; path = sombie_remap_game_path(path, pb, sizeof(pb));
    int dname = name;
#if defined(__APPLE__)
    switch (name) {
        case 0: dname = _PC_LINK_MAX; break;
        case 1: dname = _PC_MAX_CANON; break;
        case 2: dname = _PC_MAX_INPUT; break;
        case 3: dname = _PC_NAME_MAX; break;
        case 4: dname = _PC_PATH_MAX; break;
        case 5: dname = _PC_PIPE_BUF; break;
        case 6: dname = _PC_CHOWN_RESTRICTED; break;
        case 7: dname = _PC_NO_TRUNC; break;
        case 8: dname = _PC_VDISABLE; break;
        default: set_bionic_errno(22); return -1;
    }
#endif
    errno = 0;
    long r = pathconf(path, dname);
    if (r == -1 && errno != 0) sync_bionic_errno_from_darwin();
    return r;
}

long sombie_sysconf(int name) {
#if defined(__APPLE__)
    switch (name) {
        case 0: return sysconf(_SC_ARG_MAX);
        case 1: return sysconf(_SC_CHILD_MAX);
        case 2: return sysconf(_SC_CLK_TCK);
        case 3: return sysconf(_SC_NGROUPS_MAX);
        case 4: return sysconf(_SC_OPEN_MAX);
        case 5: return sysconf(_SC_STREAM_MAX);
        case 6: return sysconf(_SC_TZNAME_MAX);
        case 30: case 39: case 29: return sysconf(_SC_PAGESIZE);
        case 60: case 84: return sysconf(_SC_NPROCESSORS_ONLN);
        case 83: return sysconf(_SC_NPROCESSORS_CONF);
        case 85: case 98: {
            uint64_t mem = 0;
            size_t len = sizeof(mem);
            if (sysctlbyname("hw.memsize", &mem, &len, NULL, 0) == 0 && mem > 0) {
                long ps = sysconf(_SC_PAGESIZE);
                if (ps <= 0) ps = 16384;
                return (long)(mem / (uint64_t)ps);
            }
            return sysconf(_SC_PHYS_PAGES);
        }
        case 86: case 99: {
            long total = sombie_sysconf(98);
            return total > 0 ? (total * 3) / 4 : total;
        }
        default: set_bionic_errno(22); return -1;
    }
#else
    long r = sysconf(name);
    if (r == -1 && errno != 0) sync_bionic_errno_from_darwin();
    return r;
#endif
}

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------

int sombie_clock_gettime(int clk, struct timespec *ts) {
    int dclk = clk;
#if defined(__APPLE__)
    switch (clk) {
        case 0: dclk = CLOCK_REALTIME; break;
        case 1: dclk = CLOCK_MONOTONIC; break;
        case 2: dclk = CLOCK_PROCESS_CPUTIME_ID; break;
        case 3: dclk = CLOCK_THREAD_CPUTIME_ID; break;
        case 4: dclk = CLOCK_MONOTONIC_RAW; break;
        case 7: dclk = CLOCK_MONOTONIC; break;
        default: dclk = CLOCK_REALTIME; break;
    }
#endif
    int r = clock_gettime(dclk, ts);
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_gettimeofday(struct timeval *tv, void *tz) {
    (void)tz;
    int r = gettimeofday(tv, NULL);
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
time_t sombie_time(time_t *t) { return time(t); }
int sombie_nanosleep(const struct timespec *req, struct timespec *rem) {
    int r = nanosleep(req, rem);
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_usleep(useconds_t usec) { int r = usleep(usec); if (r != 0) sync_bionic_errno_from_darwin(); return r; }
int sombie_sleep(unsigned sec) { return (int)sleep(sec); }
struct tm *sombie_localtime_r(const time_t *t, struct tm *out) { return localtime_r(t, out); }
struct tm *sombie_gmtime_r(const time_t *t, struct tm *out) { return gmtime_r(t, out); }
struct tm *sombie_localtime(const time_t *t) { return localtime(t); }
time_t sombie_mktime(struct tm *tm) { return mktime(tm); }
time_t sombie_timegm(struct tm *tm) { return timegm(tm); }
size_t sombie_strftime(char *s, size_t max, const char *fmt, const struct tm *tm) { return strftime(s, max, fmt, tm); }
double sombie_difftime(time_t a, time_t b) { return difftime(a, b); }

// ---------------------------------------------------------------------------
// Process / signals
// ---------------------------------------------------------------------------

pid_t sombie_getpid(void) { return getpid(); }
uid_t sombie_getuid(void) { return getuid(); }
pid_t sombie_gettid(void) {
#if defined(__APPLE__)
    uint64_t tid = 0;
    pthread_threadid_np(NULL, &tid);
    return (pid_t)(uint32_t)tid;
#else
    return (pid_t)syscall(SYS_gettid);
#endif
}
void sombie_exit(int code) { sombie_log_flush(); exit(code); }
void sombie__exit(int code) { _exit(code); }
void sombie_abort(void) { sombie_log_flush(); abort(); }
int sombie_prctl(int option, unsigned long a2, unsigned long a3, unsigned long a4, unsigned long a5) {
    (void)a3; (void)a4; (void)a5;
    if (option == 15 && a2) { // PR_SET_NAME
        const char *name = (const char *)a2;
#if defined(__APPLE__)
        pthread_setname_np(name);
#else
        pthread_setname_np(pthread_self(), name);
#endif
    }
    return 0;
}

static int bionic_sig_to_darwin(int sig) {
#if defined(__APPLE__)
    switch (sig) {
        case 7: return 10;   // SIGBUS
        case 10: return 30;  // SIGUSR1
        case 12: return 31;  // SIGUSR2
        case 17: return 20;  // SIGCHLD
        case 18: return 19;  // SIGCONT
        case 19: return 17;  // SIGSTOP
        case 20: return 18;  // SIGTSTP
        case 21: return 21;  // SIGTTIN
        case 22: return 22;  // SIGTTOU
        case 23: return 16;  // SIGURG
        case 26: return 26;  // SIGVTALRM
        case 29: return 23;  // SIGIO
        case 31: return 12;  // SIGSYS
        default: return sig;
    }
#else
    return sig;
#endif
}

static int darwin_sig_to_bionic(int sig) {
#if defined(__APPLE__)
    switch (sig) {
        case 10: return 7;
        case 30: return 10;
        case 31: return 12;
        case 20: return 17;
        case 19: return 18;
        case 17: return 19;
        case 18: return 20;
        case 21: return 21;
        case 22: return 22;
        case 16: return 23;
        case 26: return 26;
        case 23: return 29;
        case 12: return 31;
        default: return sig;
    }
#else
    return sig;
#endif
}

typedef struct {
    int sa_flags;
    int __pad;
    union {
        void (*handler)(int);
        void (*sigaction_fn)(int, void *, void *);
    } u;
    uint64_t sa_mask;
    void (*sa_restorer)(void);
} sombie_bionic_sigaction;

static int bionic_sa_flags_to_darwin(int f) {
#if defined(__APPLE__)
    int d = 0;
    if (f & 0x00000001) d |= SA_NOCLDSTOP; // Linux 1, Darwin 0x8 (macro maps correctly)
    if (f & 0x00000002) d |= SA_NOCLDWAIT;
    if (f & 0x00000004) d |= SA_SIGINFO;
    if (f & 0x08000000) d |= SA_ONSTACK;
    if (f & 0x10000000) d |= SA_RESTART;
    if (f & 0x40000000) d |= SA_NODEFER;
    if (f & 0x80000000u) d |= SA_RESETHAND;
    return d;
#else
    return f;
#endif
}
static int darwin_sa_flags_to_bionic(int d) {
#if defined(__APPLE__)
    int b = 0;
    if (d & SA_NOCLDSTOP) b |= 1;
    if (d & SA_NOCLDWAIT) b |= 2;
    if (d & SA_SIGINFO) b |= 4;
    if (d & SA_ONSTACK) b |= 0x08000000;
    if (d & SA_RESTART) b |= 0x10000000;
    if (d & SA_NODEFER) b |= 0x40000000;
    if (d & SA_RESETHAND) b |= 0x80000000u;
    return b;
#else
    return d;
#endif
}

int sombie_sigaction(int sig, const void *act, void *oldact) {
    struct sigaction dact;
    memset(&dact, 0, sizeof(dact));
    struct sigaction *dactp = NULL;
    if (act) {
        const sombie_bionic_sigaction *b = (const sombie_bionic_sigaction *)act;
        dact.sa_handler = b->u.handler;
#if defined(__APPLE__)
        dact.sa_mask = (sigset_t)(b->sa_mask & 0x7fffffff);
#else
        sigemptyset(&dact.sa_mask);
        for (int i = 1; i < 32; i++) if (b->sa_mask & (1ull << (i - 1))) sigaddset(&dact.sa_mask, i);
#endif
        dact.sa_flags = bionic_sa_flags_to_darwin(b->sa_flags);
        dactp = &dact;
    }
    struct sigaction dold;
    memset(&dold, 0, sizeof(dold));
    int dsig = bionic_sig_to_darwin(sig);
    int r = sigaction(dsig, dactp, oldact ? &dold : NULL);
    if (r != 0) { sync_bionic_errno_from_darwin(); return -1; }
    if (oldact) {
        sombie_bionic_sigaction *o = (sombie_bionic_sigaction *)oldact;
        memset(o, 0, sizeof(*o));
        o->u.handler = dold.sa_handler;
#if defined(__APPLE__)
        o->sa_mask = (uint64_t)(unsigned int)dold.sa_mask;
#else
        o->sa_mask = 0;
        for (int i = 1; i < 32; i++) if (sigismember(&dold.sa_mask, i)) o->sa_mask |= (1ull << (i - 1));
#endif
        o->sa_flags = darwin_sa_flags_to_bionic(dold.sa_flags);
    }
    return 0;
}

void (*sombie_signal(int sig, void (*handler)(int)))(int) {
    void (*r)(int) = signal(bionic_sig_to_darwin(sig), handler);
    if (r == SIG_ERR) sync_bionic_errno_from_darwin();
    return r;
}

int sombie_sigemptyset(uint64_t *set) {
    if (set) *set = 0;
    return 0;
}
int sombie_sigaddset(uint64_t *set, int sig) {
    if (!set || sig <= 0 || sig > 64) return -1;
    *set |= (1ull << (sig - 1));
    return 0;
}
int sombie_sigdelset(uint64_t *set, int sig) {
    if (!set || sig <= 0 || sig > 64) return -1;
    *set &= ~(1ull << (sig - 1));
    return 0;
}
int sombie_sigfillset(uint64_t *set) {
    if (set) *set = ~0ull;
    return 0;
}
int sombie_raise(int sig) {
    int r = raise(bionic_sig_to_darwin(sig));
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}
int sombie_kill(pid_t pid, int sig) {
    int r = kill(pid, bionic_sig_to_darwin(sig));
    if (r != 0) sync_bionic_errno_from_darwin();
    return r;
}

// ---------------------------------------------------------------------------
// C++ runtime helpers from libc.so
// ---------------------------------------------------------------------------

extern int __cxa_atexit(void (*fn)(void *), void *arg, void *dso);
extern void __cxa_finalize(void *dso);
int sombie___cxa_atexit(void (*fn)(void *), void *arg, void *dso) {
    return __cxa_atexit(fn, arg, dso);
}
void sombie___cxa_finalize(void *dso) {
    __cxa_finalize(dso);
}

typedef struct tls_dtor_node {
    void (*fn)(void *);
    void *obj;
    struct tls_dtor_node *next;
} tls_dtor_node;
static pthread_key_t g_tls_dtor_key;
static pthread_once_t g_tls_dtor_once = PTHREAD_ONCE_INIT;

static void tls_dtor_run_one_thread(void *p) {
    tls_dtor_node *n = (tls_dtor_node *)p;
    // Destructors can register new destructors; loop until empty.
    while (n) {
        tls_dtor_node *next = n->next;
        void (*fn)(void *) = n->fn;
        void *obj = n->obj;
        free(n);
        if (fn) fn(obj);
        n = (tls_dtor_node *)pthread_getspecific(g_tls_dtor_key);
        if (n == next) break;
    }
    pthread_setspecific(g_tls_dtor_key, NULL);
}

static void tls_dtor_make_key(void) {
    pthread_key_create(&g_tls_dtor_key, tls_dtor_run_one_thread);
}

int sombie___cxa_thread_atexit_impl(void (*fn)(void *), void *obj, void *dso) {
    (void)dso;
    pthread_once(&g_tls_dtor_once, tls_dtor_make_key);
    tls_dtor_node *n = (tls_dtor_node *)malloc(sizeof(*n));
    if (!n) return -1;
    n->fn = fn;
    n->obj = obj;
    n->next = (tls_dtor_node *)pthread_getspecific(g_tls_dtor_key);
    pthread_setspecific(g_tls_dtor_key, n);
    return 0;
}

// ---------------------------------------------------------------------------
// Locale (fake locale objects; classifications run in the C locale)
// ---------------------------------------------------------------------------

typedef void *sombie_locale_t;
sombie_locale_t sombie_newlocale(int mask, const char *name, sombie_locale_t base) {
    (void)mask; (void)name; (void)base;
    static char dummy_locale;
    return &dummy_locale;
}
void sombie_freelocale(sombie_locale_t l) { (void)l; }
sombie_locale_t sombie_uselocale(sombie_locale_t l) { (void)l; static char dummy; return &dummy; }
char *sombie_setlocale(int category, const char *locale) {
    (void)category; (void)locale;
    return (char *)"C";
}

typedef struct {
    char *decimal_point; char *thousands_sep; char *grouping;
    char *int_curr_symbol; char *currency_symbol;
    char *mon_decimal_point; char *mon_thousands_sep; char *mon_grouping;
    char *positive_sign; char *negative_sign;
    char int_frac_digits; char frac_digits;
    char p_cs_precedes; char p_sep_by_space; char n_cs_precedes; char n_sep_by_space;
    char p_sign_posn; char n_sign_posn;
    char int_p_cs_precedes; char int_p_sep_by_space; char int_n_cs_precedes; char int_n_sep_by_space;
    char int_p_sign_posn; char int_n_sign_posn;
} sombie_lconv;

void *sombie_localeconv(void) {
    static sombie_lconv lc;
    static int init = 0;
    if (!init) {
        lc.decimal_point = (char *)".";
        lc.thousands_sep = (char *)"";
        lc.grouping = (char *)"";
        lc.int_curr_symbol = (char *)"";
        lc.currency_symbol = (char *)"";
        lc.mon_decimal_point = (char *)"";
        lc.mon_thousands_sep = (char *)"";
        lc.mon_grouping = (char *)"";
        lc.positive_sign = (char *)"";
        lc.negative_sign = (char *)"";
        lc.int_frac_digits = 127; lc.frac_digits = 127;
        lc.p_cs_precedes = 127; lc.p_sep_by_space = 127; lc.n_cs_precedes = 127; lc.n_sep_by_space = 127;
        lc.p_sign_posn = 127; lc.n_sign_posn = 127;
        lc.int_p_cs_precedes = 127; lc.int_p_sep_by_space = 127; lc.int_n_cs_precedes = 127; lc.int_n_sep_by_space = 127;
        lc.int_p_sign_posn = 127; lc.int_n_sign_posn = 127;
        init = 1;
    }
    return &lc;
}

int sombie_iswalpha_l(int c, sombie_locale_t l) { (void)l; return iswalpha(c); }
int sombie_iswblank_l(int c, sombie_locale_t l) { (void)l; return iswblank(c); }
int sombie_iswcntrl_l(int c, sombie_locale_t l) { (void)l; return iswcntrl(c); }
int sombie_iswdigit_l(int c, sombie_locale_t l) { (void)l; return iswdigit(c); }
int sombie_iswlower_l(int c, sombie_locale_t l) { (void)l; return iswlower(c); }
int sombie_iswprint_l(int c, sombie_locale_t l) { (void)l; return iswprint(c); }
int sombie_iswpunct_l(int c, sombie_locale_t l) { (void)l; return iswpunct(c); }
int sombie_iswspace_l(int c, sombie_locale_t l) { (void)l; return iswspace(c); }
int sombie_iswupper_l(int c, sombie_locale_t l) { (void)l; return iswupper(c); }
int sombie_iswxdigit_l(int c, sombie_locale_t l) { (void)l; return iswxdigit(c); }
int sombie_towlower_l(int c, sombie_locale_t l) { (void)l; return towlower(c); }
int sombie_towupper_l(int c, sombie_locale_t l) { (void)l; return towupper(c); }
long long sombie_strtoll_l(const char *s, char **e, int base, sombie_locale_t l) { (void)l; return strtoll(s, e, base); }
unsigned long long sombie_strtoull_l(const char *s, char **e, int base, sombie_locale_t l) { (void)l; return strtoull(s, e, base); }
long double sombie_strtold_l(const char *s, char **e, sombie_locale_t l) { (void)l; return strtold(s, e); }
int sombie_strcoll_l(const char *a, const char *b, sombie_locale_t l) { (void)l; return strcoll(a, b); }
size_t sombie_strxfrm_l(char *a, const char *b, size_t n, sombie_locale_t l) { (void)l; return strxfrm(a, b, n); }
size_t sombie_strftime_l(char *s, size_t max, const char *fmt, const struct tm *tm, sombie_locale_t l) { (void)l; return strftime(s, max, fmt, tm); }
int sombie_wcscoll_l(const wchar_t *a, const wchar_t *b, sombie_locale_t l) { (void)l; return wcscoll(a, b); }
size_t sombie_wcsxfrm_l(wchar_t *a, const wchar_t *b, size_t n, sombie_locale_t l) { (void)l; return wcsxfrm(a, b, n); }

int sombie_strerror_r(int errnum, char *buf, size_t buflen) {
    const char *m = strerror(errnum);
    if (!buf || buflen == 0) return 22;
    if (!m) m = "Unknown error";
    snprintf(buf, buflen, "%s", m);
    return 0;
}

char *sombie_strerror(int errnum) {
    return strerror(errnum);
}

// ---------------------------------------------------------------------------
// POSIX threads and semaphores (bionic structs are smaller than Darwin's, so
// each bionic object is mapped to a host object kept in a side table)
// ---------------------------------------------------------------------------

typedef struct pt_node {
    void *key;
    void *val;
    struct pt_node *next;
} pt_node;

#define PT_BUCKETS 512
static pt_node *g_pt_buckets[PT_BUCKETS];
static pthread_mutex_t g_pt_lock = PTHREAD_MUTEX_INITIALIZER;
static unsigned g_pt_gen = 1;
#define PT_CACHE_SIZE 16
typedef struct { void *key; void *val; unsigned gen; } pt_cache_entry;
static __thread pt_cache_entry g_mtx_cache[PT_CACHE_SIZE];
static __thread pt_cache_entry g_cond_cache[PT_CACHE_SIZE];
static __thread pt_cache_entry g_rw_cache[PT_CACHE_SIZE];
static void pt_gen_bump(void) { __atomic_add_fetch(&g_pt_gen, 1, __ATOMIC_RELEASE); }
static unsigned pt_cache_index(void *key) {
    uintptr_t v = (uintptr_t)key;
    v ^= v >> 4; v *= 2654435761u;
    return (unsigned)(v & (PT_CACHE_SIZE - 1));
}
static void *pt_cache_get(pt_cache_entry *cache, void *key) {
    unsigned gen = __atomic_load_n(&g_pt_gen, __ATOMIC_ACQUIRE);
    pt_cache_entry *e = &cache[pt_cache_index(key)];
    if (e->key == key && e->val && e->gen == gen) return e->val;
    return NULL;
}
static void pt_cache_put(pt_cache_entry *cache, void *key, void *val) {
    pt_cache_entry *e = &cache[pt_cache_index(key)];
    e->key = key;
    e->val = val;
    e->gen = __atomic_load_n(&g_pt_gen, __ATOMIC_ACQUIRE);
}

static unsigned pt_bucket(void *key) {
    uintptr_t v = (uintptr_t)key;
    v ^= v >> 13; v *= 0x9e3779b97f4a7c15ull; v ^= v >> 29;
    return (unsigned)(v & (PT_BUCKETS - 1));
}
static void *pt_get_locked(void *key) {
    for (pt_node *n = g_pt_buckets[pt_bucket(key)]; n; n = n->next)
        if (n->key == key) return n->val;
    return NULL;
}
static void pt_insert_locked(void *key, void *val) {
    pt_node *n = (pt_node *)malloc(sizeof(*n));
    if (!n) return;
    n->key = key; n->val = val;
    unsigned b = pt_bucket(key);
    n->next = g_pt_buckets[b];
    g_pt_buckets[b] = n;
}
static void *pt_ensure_locked(void *key, size_t size) {
    void *v = pt_get_locked(key);
    if (v) return v;
    v = calloc(1, size);
    if (!v) return NULL;
    pt_insert_locked(key, v);
    return v;
}
static void *pt_remove_locked(void *key) {
    unsigned b = pt_bucket(key);
    pt_node **pp = &g_pt_buckets[b];
    while (*pp) {
        if ((*pp)->key == key) {
            pt_node *n = *pp;
            void *v = n->val;
            *pp = n->next;
            free(n);
            return v;
        }
        pp = &(*pp)->next;
    }
    return NULL;
}

typedef struct {
    pthread_mutex_t m;
    int bionic_type;
} bionic_mutex;

typedef struct {
    pthread_cond_t c;
} bionic_cond;

typedef struct {
    pthread_rwlock_t r;
} bionic_rwlock;

typedef struct {
    int detached;
    size_t stack_size;
    void *stack_base;
    int sched_policy;
    int sched_priority;
    int has_stack;
} bionic_attr;

typedef struct {
    int state;
    void (*init)(void);
    pthread_cond_t c;
} bionic_once;

typedef struct {
    unsigned count;
    pthread_cond_t c;
} bionic_sem;

typedef struct {
    long tid;
    pthread_t darwin;
} bionic_thread_map_entry;

#define THREAD_MAP_MAX 512
static bionic_thread_map_entry g_thread_map[THREAD_MAP_MAX];
static int g_thread_map_count;

static void thread_map_add_locked(long tid, pthread_t dt) {
    for (int i = 0; i < g_thread_map_count; i++) {
        if (g_thread_map[i].tid == tid) { g_thread_map[i].darwin = dt; return; }
    }
    if (g_thread_map_count < THREAD_MAP_MAX) {
        g_thread_map[g_thread_map_count].tid = tid;
        g_thread_map[g_thread_map_count].darwin = dt;
        g_thread_map_count++;
    }
}
static int thread_map_find_locked(long tid, pthread_t *out) {
    for (int i = 0; i < g_thread_map_count; i++) {
        if (g_thread_map[i].tid == tid) { if (out) *out = g_thread_map[i].darwin; return 1; }
    }
    return 0;
}
static void thread_map_remove_locked(long tid) {
    for (int i = 0; i < g_thread_map_count; i++) {
        if (g_thread_map[i].tid == tid) {
            g_thread_map[i] = g_thread_map[--g_thread_map_count];
            return;
        }
    }
}

static long current_bionic_tid(void) {
#if defined(__APPLE__)
    static __thread long tid_cache = 0;
    if (tid_cache) return tid_cache;
    uint64_t tid = 0;
    pthread_threadid_np(NULL, &tid);
    tid_cache = (long)(uint32_t)tid;
    if (!tid_cache) tid_cache = 1;
    return tid_cache;
#else
    return (long)(intptr_t)pthread_self();
#endif
}

long sombie_pthread_self(void) { return current_bionic_tid(); }

int sombie_pthread_create(long *thread_out, const void *attr, void *(*start)(void *), void *arg) {
    bionic_attr defaults;
    memset(&defaults, 0, sizeof(defaults));
    const bionic_attr *ba = &defaults;
    if (attr) {
        pthread_mutex_lock(&g_pt_lock);
        bionic_attr *found = (bionic_attr *)pt_get_locked((void *)attr);
        if (found) defaults = *found;
        pthread_mutex_unlock(&g_pt_lock);
    }
    typedef struct start_ctx { void *(*fn)(void *); void *arg; } start_ctx;
    start_ctx *sc = (start_ctx *)malloc(sizeof(*sc));
    if (!sc) return 12;
    sc->fn = start; sc->arg = arg;
    pthread_t dt;
    pthread_attr_t dattr;
    pthread_attr_init(&dattr);
    if (ba->stack_size) pthread_attr_setstacksize(&dattr, ba->stack_size);
#if defined(__APPLE__)
    pthread_attr_setdetachstate(&dattr, ba->detached ? PTHREAD_CREATE_DETACHED : PTHREAD_CREATE_JOINABLE);
#else
    pthread_attr_setdetachstate(&dattr, ba->detached ? PTHREAD_CREATE_DETACHED : PTHREAD_CREATE_JOINABLE);
#endif
    void *(*trampoline)(void *) = NULL;
    // Use a file-scope trampoline (declared below).
    extern void *sombie_thread_trampoline(void *);
    trampoline = sombie_thread_trampoline;
    int rc = pthread_create(&dt, &dattr, trampoline, sc);
    pthread_attr_destroy(&dattr);
    if (rc != 0) { free(sc); return darwin_to_bionic_errno(rc); }
#if defined(__APPLE__)
    uint64_t tid = 0;
    pthread_threadid_np(dt, &tid);
    long btid = (long)(uint32_t)tid;
    pthread_mutex_lock(&g_pt_lock);
    thread_map_add_locked(btid, dt);
    pthread_mutex_unlock(&g_pt_lock);
    if (thread_out) *thread_out = btid;
    if (ba->detached) { /* Darwin already detached it */ }
#else
    if (thread_out) *thread_out = (long)(intptr_t)dt;
#endif
    return 0;
}

void *sombie_thread_trampoline(void *p) {
    struct start_ctx_local { void *(*fn)(void *); void *arg; };
    struct start_ctx_local *sc = (struct start_ctx_local *)p;
    void *(*fn)(void *) = sc->fn;
    void *arg = sc->arg;
    free(sc);
    return fn ? fn(arg) : NULL;
}

int sombie_pthread_join(long tid, void **retval) {
#if defined(__APPLE__)
    pthread_t dt;
    pthread_mutex_lock(&g_pt_lock);
    int found = thread_map_find_locked(tid, &dt);
    if (!found && tid == current_bionic_tid()) { dt = pthread_self(); found = 1; }
    pthread_mutex_unlock(&g_pt_lock);
    if (!found) return 3; // ESRCH
    int rc = pthread_join(dt, retval);
    pthread_mutex_lock(&g_pt_lock);
    thread_map_remove_locked(tid);
    pthread_mutex_unlock(&g_pt_lock);
    return darwin_to_bionic_errno(rc);
#else
    return darwin_to_bionic_errno(pthread_join((pthread_t)(intptr_t)tid, retval));
#endif
}

int sombie_pthread_detach(long tid) {
#if defined(__APPLE__)
    pthread_t dt;
    pthread_mutex_lock(&g_pt_lock);
    int found = thread_map_find_locked(tid, &dt);
    pthread_mutex_unlock(&g_pt_lock);
    if (!found) {
        if (tid == current_bionic_tid()) dt = pthread_self();
        else return 3;
    }
    int rc = pthread_detach(dt);
    pthread_mutex_lock(&g_pt_lock);
    thread_map_remove_locked(tid);
    pthread_mutex_unlock(&g_pt_lock);
    return darwin_to_bionic_errno(rc);
#else
    return darwin_to_bionic_errno(pthread_detach((pthread_t)(intptr_t)tid));
#endif
}

int sombie_pthread_setname_np(long tid, const char *name) {
#if defined(__APPLE__)
    if (tid != current_bionic_tid()) return 0;
    return pthread_setname_np(name) == 0 ? 0 : 22;
#else
    return pthread_setname_np((pthread_t)(intptr_t)tid, name);
#endif
}

int sombie_pthread_mutexattr_init(void *attr) { if (attr) *(int *)attr = 0; return 0; }
int sombie_pthread_mutexattr_destroy(void *attr) { (void)attr; return 0; }
int sombie_pthread_mutexattr_settype(void *attr, int type) { if (attr) *(int *)attr = type; return 0; }
int sombie_pthread_mutexattr_gettype(const void *attr, int *type) { if (type) *type = attr ? *(const int *)attr : 0; return 0; }

int sombie_pthread_mutex_init(void *mutex, const void *attr) {
    int btype = attr ? *(const int *)attr : 0;
    bionic_mutex *bm = (bionic_mutex *)calloc(1, sizeof(*bm));
    if (!bm) return 12;
    bm->bionic_type = btype;
    pthread_mutexattr_t da;
    pthread_mutexattr_init(&da);
#if defined(__APPLE__)
    if (btype == 1) pthread_mutexattr_settype(&da, PTHREAD_MUTEX_RECURSIVE);
    else if (btype == 2) pthread_mutexattr_settype(&da, PTHREAD_MUTEX_ERRORCHECK);
#else
    if (btype == 1) pthread_mutexattr_settype(&da, PTHREAD_MUTEX_RECURSIVE);
    else if (btype == 2) pthread_mutexattr_settype(&da, PTHREAD_MUTEX_ERRORCHECK);
#endif
    pthread_mutex_init(&bm->m, &da);
    pthread_mutexattr_destroy(&da);
    pthread_mutex_lock(&g_pt_lock);
    void *old = pt_remove_locked(mutex);
    if (old) { pthread_mutex_destroy(&((bionic_mutex *)old)->m); free(old); }
    pt_insert_locked(mutex, bm);
    pthread_mutex_unlock(&g_pt_lock);
    pt_gen_bump();
    return 0;
}

int sombie_pthread_mutex_destroy(void *mutex) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_mutex *bm = (bionic_mutex *)pt_remove_locked(mutex);
    pthread_mutex_unlock(&g_pt_lock);
    pt_gen_bump();
    if (bm) { pthread_mutex_destroy(&bm->m); free(bm); }
    return 0;
}

static bionic_mutex *get_mutex(void *mutex) {
    bionic_mutex *cached = (bionic_mutex *)pt_cache_get(g_mtx_cache, mutex);
    if (cached) return cached;
    pthread_mutex_lock(&g_pt_lock);
    bionic_mutex *bm = (bionic_mutex *)pt_get_locked(mutex);
    if (!bm) {
        bm = (bionic_mutex *)calloc(1, sizeof(*bm));
        if (bm) {
            pthread_mutex_init(&bm->m, NULL);
            pt_insert_locked(mutex, bm);
        }
    }
    pthread_mutex_unlock(&g_pt_lock);
    if (bm) pt_cache_put(g_mtx_cache, mutex, bm);
    return bm;
}

int sombie_pthread_mutex_lock(void *mutex) {
    bionic_mutex *bm = get_mutex(mutex);
    if (!bm) return 12;
    return darwin_to_bionic_errno(pthread_mutex_lock(&bm->m));
}
int sombie_pthread_mutex_trylock(void *mutex) {
    bionic_mutex *bm = get_mutex(mutex);
    if (!bm) return 12;
    return darwin_to_bionic_errno(pthread_mutex_trylock(&bm->m));
}
int sombie_pthread_mutex_unlock(void *mutex) {
    bionic_mutex *bm = get_mutex(mutex);
    if (!bm) return 12;
    return darwin_to_bionic_errno(pthread_mutex_unlock(&bm->m));
}

int sombie_pthread_cond_init(void *cond, const void *attr) {
    (void)attr;
    bionic_cond *bc = (bionic_cond *)calloc(1, sizeof(*bc));
    if (!bc) return 12;
    pthread_cond_init(&bc->c, NULL);
    pthread_mutex_lock(&g_pt_lock);
    void *old = pt_remove_locked(cond);
    if (old) { pthread_cond_destroy(&((bionic_cond *)old)->c); free(old); }
    pt_insert_locked(cond, bc);
    pthread_mutex_unlock(&g_pt_lock);
    pt_gen_bump();
    return 0;
}
static bionic_cond *get_cond(void *cond) {
    bionic_cond *cached = (bionic_cond *)pt_cache_get(g_cond_cache, cond);
    if (cached) return cached;
    pthread_mutex_lock(&g_pt_lock);
    bionic_cond *bc = (bionic_cond *)pt_get_locked(cond);
    if (!bc) {
        bc = (bionic_cond *)calloc(1, sizeof(*bc));
        if (bc) { pthread_cond_init(&bc->c, NULL); pt_insert_locked(cond, bc); }
    }
    pthread_mutex_unlock(&g_pt_lock);
    if (bc) pt_cache_put(g_cond_cache, cond, bc);
    return bc;
}
int sombie_pthread_cond_destroy(void *cond) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_cond *bc = (bionic_cond *)pt_remove_locked(cond);
    pthread_mutex_unlock(&g_pt_lock);
    pt_gen_bump();
    if (bc) { pthread_cond_destroy(&bc->c); free(bc); }
    return 0;
}
int sombie_pthread_cond_wait(void *cond, void *mutex) {
    bionic_cond *bc = get_cond(cond);
    bionic_mutex *bm = get_mutex(mutex);
    if (!bc || !bm) return 12;
    return darwin_to_bionic_errno(pthread_cond_wait(&bc->c, &bm->m));
}
int sombie_pthread_cond_timedwait(void *cond, void *mutex, const struct timespec *ts) {
    bionic_cond *bc = get_cond(cond);
    bionic_mutex *bm = get_mutex(mutex);
    if (!bc || !bm) return 12;
    int rc = pthread_cond_timedwait(&bc->c, &bm->m, ts);
    return darwin_to_bionic_errno(rc);
}
int sombie_pthread_cond_signal(void *cond) {
    bionic_cond *bc = get_cond(cond);
    return bc ? darwin_to_bionic_errno(pthread_cond_signal(&bc->c)) : 12;
}
int sombie_pthread_cond_broadcast(void *cond) {
    bionic_cond *bc = get_cond(cond);
    return bc ? darwin_to_bionic_errno(pthread_cond_broadcast(&bc->c)) : 12;
}

static bionic_rwlock *get_rwlock(void *rw) {
    bionic_rwlock *cached = (bionic_rwlock *)pt_cache_get(g_rw_cache, rw);
    if (cached) return cached;
    pthread_mutex_lock(&g_pt_lock);
    bionic_rwlock *br = (bionic_rwlock *)pt_get_locked(rw);
    if (!br) {
        br = (bionic_rwlock *)calloc(1, sizeof(*br));
        if (br) { pthread_rwlock_init(&br->r, NULL); pt_insert_locked(rw, br); }
    }
    pthread_mutex_unlock(&g_pt_lock);
    if (br) pt_cache_put(g_rw_cache, rw, br);
    return br;
}
int sombie_pthread_rwlock_init(void *rw, const void *attr) {
    (void)attr;
    bionic_rwlock *br = (bionic_rwlock *)calloc(1, sizeof(*br));
    if (!br) return 12;
    pthread_rwlock_init(&br->r, NULL);
    pthread_mutex_lock(&g_pt_lock);
    void *old = pt_remove_locked(rw);
    if (old) { pthread_rwlock_destroy(&((bionic_rwlock *)old)->r); free(old); }
    pt_insert_locked(rw, br);
    pthread_mutex_unlock(&g_pt_lock);
    pt_gen_bump();
    return 0;
}
int sombie_pthread_rwlock_destroy(void *rw) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_rwlock *br = (bionic_rwlock *)pt_remove_locked(rw);
    pthread_mutex_unlock(&g_pt_lock);
    pt_gen_bump();
    if (br) { pthread_rwlock_destroy(&br->r); free(br); }
    return 0;
}
int sombie_pthread_rwlock_rdlock(void *rw) {
    bionic_rwlock *br = get_rwlock(rw); if (!br) return 12;
    return darwin_to_bionic_errno(pthread_rwlock_rdlock(&br->r));
}
int sombie_pthread_rwlock_wrlock(void *rw) {
    bionic_rwlock *br = get_rwlock(rw); if (!br) return 12;
    return darwin_to_bionic_errno(pthread_rwlock_wrlock(&br->r));
}
int sombie_pthread_rwlock_tryrdlock(void *rw) {
    bionic_rwlock *br = get_rwlock(rw); if (!br) return 12;
    return darwin_to_bionic_errno(pthread_rwlock_tryrdlock(&br->r));
}
int sombie_pthread_rwlock_trywrlock(void *rw) {
    bionic_rwlock *br = get_rwlock(rw); if (!br) return 12;
    return darwin_to_bionic_errno(pthread_rwlock_trywrlock(&br->r));
}
int sombie_pthread_rwlock_unlock(void *rw) {
    bionic_rwlock *br = get_rwlock(rw); if (!br) return 12;
    return darwin_to_bionic_errno(pthread_rwlock_unlock(&br->r));
}

int sombie_pthread_attr_init(void *attr) {
    if (!attr) return 22;
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_ensure_locked(attr, sizeof(bionic_attr));
    if (ba) memset(ba, 0, sizeof(*ba));
    pthread_mutex_unlock(&g_pt_lock);
    return ba ? 0 : 12;
}
int sombie_pthread_attr_destroy(void *attr) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_remove_locked(attr);
    pthread_mutex_unlock(&g_pt_lock);
    free(ba);
    return 0;
}
int sombie_pthread_attr_setdetachstate(void *attr, int state) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_ensure_locked(attr, sizeof(bionic_attr));
    if (ba) ba->detached = state ? 1 : 0;
    pthread_mutex_unlock(&g_pt_lock);
    return ba ? 0 : 12;
}
int sombie_pthread_attr_setstacksize(void *attr, size_t size) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_ensure_locked(attr, sizeof(bionic_attr));
    if (ba) ba->stack_size = size;
    pthread_mutex_unlock(&g_pt_lock);
    return ba ? 0 : 12;
}
int sombie_pthread_attr_getstacksize(const void *attr, size_t *size) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_get_locked((void *)attr);
    if (size) *size = ba ? ba->stack_size : 0;
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
int sombie_pthread_attr_getstack(const void *attr, void **base, size_t *size) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_get_locked((void *)attr);
    if (base) *base = ba ? ba->stack_base : NULL;
    if (size) *size = ba ? ba->stack_size : 0;
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
int sombie_pthread_attr_getschedparam(const void *attr, void *param) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_get_locked((void *)attr);
    int p = ba ? ba->sched_priority : 0;
    pthread_mutex_unlock(&g_pt_lock);
    if (param) *(int *)param = p;
    return 0;
}
int sombie_pthread_attr_setschedparam(void *attr, const void *param) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_ensure_locked(attr, sizeof(bionic_attr));
    if (ba) ba->sched_priority = param ? *(const int *)param : 0;
    pthread_mutex_unlock(&g_pt_lock);
    return ba ? 0 : 12;
}
int sombie_pthread_attr_setschedpolicy(void *attr, int policy) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_ensure_locked(attr, sizeof(bionic_attr));
    if (ba) ba->sched_policy = policy;
    pthread_mutex_unlock(&g_pt_lock);
    return ba ? 0 : 12;
}
int sombie_pthread_getattr_np(long tid, void *attr) {
    (void)tid;
    pthread_mutex_lock(&g_pt_lock);
    bionic_attr *ba = (bionic_attr *)pt_ensure_locked(attr, sizeof(bionic_attr));
    if (ba) {
        void *base = NULL;
        size_t size = 0;
#if defined(__APPLE__)
        pthread_t dt = pthread_self();
        if (tid != current_bionic_tid()) thread_map_find_locked(tid, &dt);
        base = pthread_get_stackaddr_np(dt);
        size = pthread_get_stacksize_np(dt);
        if (base && size) base = (char *)base - size;
#else
        pthread_attr_t da;
        if (pthread_getattr_np(pthread_self(), &da) == 0) {
            pthread_attr_getstack(&da, &base, &size);
            pthread_attr_destroy(&da);
        }
#endif
        ba->stack_base = base;
        ba->stack_size = size;
        ba->has_stack = 1;
    }
    pthread_mutex_unlock(&g_pt_lock);
    return ba ? 0 : 12;
}
int sombie_pthread_getschedparam(long tid, int *policy, void *param) {
    (void)tid;
    if (policy) *policy = 0;
    if (param) *(int *)param = 0;
    return 0;
}
int sombie_pthread_setschedparam(long tid, int policy, const void *param) {
    (void)tid; (void)policy; (void)param;
    return 0;
}
int sombie_sched_get_priority_max(int policy) { return policy == 0 ? 0 : 99; }
int sombie_sched_get_priority_min(int policy) { return 0; }
int sombie_sched_getscheduler(long tid) { (void)tid; return 0; }
int sombie_sched_yield(void) { return sched_yield(); }

int sombie_pthread_once(int *once, void (*init)(void)) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_once *bo = (bionic_once *)pt_ensure_locked(once, sizeof(bionic_once));
    if (!bo) { pthread_mutex_unlock(&g_pt_lock); return 12; }
    if (bo->state == 2) { pthread_mutex_unlock(&g_pt_lock); return 0; }
    if (bo->state == 1) {
        while (bo->state == 1) pthread_cond_wait(&bo->c, &g_pt_lock);
        pthread_mutex_unlock(&g_pt_lock);
        return 0;
    }
    bo->state = 1;
    bo->init = init;
    pthread_mutex_unlock(&g_pt_lock);
    init();
    pthread_mutex_lock(&g_pt_lock);
    bo->state = 2;
    pthread_cond_broadcast(&bo->c);
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}

int sombie_pthread_key_create(int *key, void (*dtor)(void *)) {
    pthread_key_t dk;
    int rc = pthread_key_create(&dk, dtor);
    if (rc != 0) return darwin_to_bionic_errno(rc);
    if (key) *key = (int)dk;
    return 0;
}
int sombie_pthread_key_delete(int key) {
    return darwin_to_bionic_errno(pthread_key_delete((pthread_key_t)key));
}
void *sombie_pthread_getspecific(int key) {
    return pthread_getspecific((pthread_key_t)key);
}
int sombie_pthread_setspecific(int key, const void *value) {
    return darwin_to_bionic_errno(pthread_setspecific((pthread_key_t)key, value));
}

int sombie_sem_init(void *sem, int pshared, unsigned value) {
    (void)pshared;
    pthread_mutex_lock(&g_pt_lock);
    void *old = pt_remove_locked(sem);
    if (old) free(old);
    bionic_sem *bs = (bionic_sem *)calloc(1, sizeof(*bs));
    if (!bs) { pthread_mutex_unlock(&g_pt_lock); set_bionic_errno(12); return -1; }
    bs->count = value;
    pthread_cond_init(&bs->c, NULL);
    pt_insert_locked(sem, bs);
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
int sombie_sem_destroy(void *sem) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_sem *bs = (bionic_sem *)pt_remove_locked(sem);
    pthread_mutex_unlock(&g_pt_lock);
    if (bs) { pthread_cond_destroy(&bs->c); free(bs); }
    return 0;
}
int sombie_sem_post(void *sem) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_sem *bs = (bionic_sem *)pt_get_locked(sem);
    if (!bs) { pthread_mutex_unlock(&g_pt_lock); set_bionic_errno(22); return -1; }
    bs->count++;
    pthread_cond_signal(&bs->c);
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
int sombie_sem_wait(void *sem) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_sem *bs = (bionic_sem *)pt_get_locked(sem);
    if (!bs) { pthread_mutex_unlock(&g_pt_lock); set_bionic_errno(22); return -1; }
    while (bs->count == 0) pthread_cond_wait(&bs->c, &g_pt_lock);
    bs->count--;
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
int sombie_sem_trywait(void *sem) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_sem *bs = (bionic_sem *)pt_get_locked(sem);
    if (!bs) { pthread_mutex_unlock(&g_pt_lock); set_bionic_errno(22); return -1; }
    if (bs->count == 0) { pthread_mutex_unlock(&g_pt_lock); set_bionic_errno(11); return -1; }
    bs->count--;
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
int sombie_sem_timedwait(void *sem, const struct timespec *abs_timeout) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_sem *bs = (bionic_sem *)pt_get_locked(sem);
    if (!bs) { pthread_mutex_unlock(&g_pt_lock); set_bionic_errno(22); return -1; }
    while (bs->count == 0) {
        int rc = pthread_cond_timedwait(&bs->c, &g_pt_lock, abs_timeout);
        if (rc != 0) {
            pthread_mutex_unlock(&g_pt_lock);
            set_bionic_errno(darwin_to_bionic_errno(rc));
            return -1;
        }
    }
    bs->count--;
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}
int sombie_sem_getvalue(void *sem, int *sval) {
    pthread_mutex_lock(&g_pt_lock);
    bionic_sem *bs = (bionic_sem *)pt_get_locked(sem);
    if (sval) *sval = bs ? (int)bs->count : 0;
    pthread_mutex_unlock(&g_pt_lock);
    return 0;
}

// ---------------------------------------------------------------------------
// syscall() glue
// ---------------------------------------------------------------------------

long sombie_syscall_impl(long number, unsigned long a0, unsigned long a1, unsigned long a2,
                         unsigned long a3, unsigned long a4, unsigned long a5) {
    (void)a4; (void)a5;
    switch (number) {
        case 172: return (long)sombie_getpid(); // getpid
        case 178: return (long)sombie_gettid(); // gettid
        case 278: { // getrandom
            unsigned char *buf = (unsigned char *)a0;
            size_t len = (size_t)a1;
            if (!buf) { set_bionic_errno(14); return -1; }
            for (size_t i = 0; i < len; i++) buf[i] = (unsigned char)(rand() & 0xff);
            return (long)len;
        }
        case 270: { // process_vm_readv
            pid_t pid = (pid_t)a0;
            void *local_iov = (void *)a1;
            unsigned long liovcnt = a2;
            void *remote_iov = (void *)a3;
            unsigned long riovcnt = a4;
            if (pid != getpid() && pid != 0) { set_bionic_errno(3); return -1; }
            typedef struct { void *base; size_t len; } bionic_iovec;
            bionic_iovec *li = (bionic_iovec *)local_iov;
            bionic_iovec *ri = (bionic_iovec *)remote_iov;
            size_t total = 0;
            for (unsigned long i = 0; i < liovcnt && i < riovcnt; i++) {
                size_t n = li[i].len < ri[i].len ? li[i].len : ri[i].len;
                memcpy(li[i].base, ri[i].base, n);
                total += n;
            }
            (void)riovcnt;
            return (long)total;
        }
        default:
            set_bionic_errno(38); // ENOSYS
            return -1;
    }
}

long sombie_syscall(long number, ...) {
    va_list ap;
    va_start(ap, number);
    unsigned long a0 = va_arg(ap, unsigned long);
    unsigned long a1 = va_arg(ap, unsigned long);
    unsigned long a2 = va_arg(ap, unsigned long);
    unsigned long a3 = va_arg(ap, unsigned long);
    unsigned long a4 = va_arg(ap, unsigned long);
    unsigned long a5 = va_arg(ap, unsigned long);
    va_end(ap);
    return sombie_syscall_impl(number, a0, a1, a2, a3, a4, a5);
}

// ---------------------------------------------------------------------------
// dlopen / dlsym (miniaudio audio libraries + RTLD_DEFAULT)
// ---------------------------------------------------------------------------

static char g_dlerror_buf[256];
static int g_dlerror_set;

void *sombie_bionic_dlopen(const char *name, int flags) {
    if (!name) return RTLD_DEFAULT;
    if (strstr(name, "libaaudio.so") != NULL) return (void *)0xAA01;
    if (strstr(name, "libOpenSLES.so") != NULL) return (void *)0xAA02;
    if (strstr(name, "libvulkan.so") != NULL) return (void *)0xAA03;
    if (strstr(name, "libEGL.so") != NULL) return NULL;
    int dflags = flags;
#if defined(__APPLE__)
    dflags = RTLD_NOW;
    if (flags & 1) dflags = RTLD_LAZY;
#endif
    void *h = dlopen(name, dflags);
    if (!h) {
        snprintf(g_dlerror_buf, sizeof(g_dlerror_buf), "%s", dlerror() ? dlerror() : "dlopen failed");
        g_dlerror_set = 1;
        sombie_log("[shim] dlopen(%s) failed", name);
    }
    return h;
}

void *sombie_bionic_dlsym(void *handle, const char *name) {
    if (!name) return NULL;
    if (handle == (void *)0xAA01 || handle == (void *)0xAA02) {
        void *p = sombie_audio_lookup(name);
        return p;
    }
    if (handle == RTLD_DEFAULT || handle == RTLD_NEXT || handle == NULL || handle == (void *)0xAA03) {
        return sombie_resolve_symbol(name, NULL);
    }
    void *p = dlsym(handle, name);
    if (!p) {
        snprintf(g_dlerror_buf, sizeof(g_dlerror_buf), "symbol %s not found", name);
        g_dlerror_set = 1;
    }
    return p;
}

int sombie_bionic_dlclose(void *handle) {
    if (handle == (void *)0xAA01 || handle == (void *)0xAA02 || handle == (void *)0xAA03) return 0;
    if (!handle) return 0;
    return dlclose(handle);
}

char *sombie_bionic_dlerror(void) {
    if (!g_dlerror_set) return NULL;
    g_dlerror_set = 0;
    return g_dlerror_buf;
}

// Weak hook supplied by sombie_elf.c.
extern int sombie_dl_iterate_phdr(int (*callback)(void *, size_t, void *), void *data);
extern int sombie_dladdr(const void *addr, void *info_out);

// ---------------------------------------------------------------------------
// Global directory/config state
// ---------------------------------------------------------------------------

static char g_game_dir[PATH_MAX];
static char g_storage_dir[PATH_MAX];

void sombie_bionic_set_data_dir(const char *dir) {
    if (dir) snprintf(g_game_dir, sizeof(g_game_dir), "%s", dir);
}
const char *sombie_bionic_game_dir(void) {
    return g_game_dir[0] ? g_game_dir : (g_storage_dir[0] ? g_storage_dir : ".");
}

void sombie_bionic_init(const char *game_dir, const char *storage_dir) {
    if (game_dir) snprintf(g_game_dir, sizeof(g_game_dir), "%s", game_dir);
    if (storage_dir) snprintf(g_storage_dir, sizeof(g_storage_dir), "%s", storage_dir);
}
const char *sombie_remap_game_path(const char *path, char *buf, size_t buflen) {
    if (!path || !*path) return path;
    const char *suffix = NULL;
    static const char k1[] = "/data/data/sombie.app/files";
    static const char k2[] = "/data/user/0/sombie.app/files";
    if (strncmp(path, k1, sizeof(k1) - 1) == 0) suffix = path + sizeof(k1) - 1;
    else if (strncmp(path, k2, sizeof(k2) - 1) == 0) suffix = path + sizeof(k2) - 1;
    else if (strncmp(path, "/data/user/", 11) == 0) {
        const char *q = strstr(path + 11, "/sombie.app/files");
        if (q) suffix = q + (sizeof("/sombie.app/files") - 1);
    }
    if (!suffix) return path;
    if (*suffix != '/' && *suffix != 0) return path;
    const char *root = sombie_bionic_game_dir();
    if (!root || !*root) return path;
    snprintf(buf, buflen, "%s%s", root, suffix);
    return buf;
}

void sombie_bionic_android_main_ready(void) {}

// Android window functions live in sombie_sdl.c.
extern void sombie_anative_acquire(void *window);
extern void sombie_anative_release(void *window);
extern void sombie_anative_set_buffers_geometry(void *window, int w, int h, int fmt);
void sombie_ANativeWindow_acquire(void *w) { sombie_anative_acquire(w); }
void sombie_ANativeWindow_release(void *w) { sombie_anative_release(w); }
void sombie_ANativeWindow_setBuffersGeometry(void *w, int width, int height, int format) {
    sombie_anative_set_buffers_geometry(w, width, height, format);
}

// ---------------------------------------------------------------------------
// Shim symbol table
// ---------------------------------------------------------------------------

static void sombie_sincos(double x, double *s, double *c) { if (s) *s = sin(x); if (c) *c = cos(x); }
static void sombie_sincosf(float x, float *s, float *c) { if (s) *s = sinf(x); if (c) *c = cosf(x); }

#define FN(ext, impl) { ext, (void *)(impl), 0 }
#define DATA(ext, addr) { ext, (void *)(addr), 1 }
#if defined(__APPLE__) && defined(__aarch64__)
#define VAR_FN(ext, bridge, legacy) FN(ext, bridge)
#else
#define VAR_FN(ext, bridge, legacy) FN(ext, legacy)
#endif

typedef struct { const char *name; void *ptr; int is_data; } shim_sym;

static const shim_sym g_shim_syms[] = {
    // data symbols
    DATA("stdout", &sombie_stdout),
    DATA("stderr", &sombie_stderr),
    DATA("stdin", &sombie_stdin),
    DATA("__sF", &sombie_sF),
    DATA("SL_IID_ENGINE", &sombie_empty_sl_iid),
    DATA("SL_IID_PLAY", &sombie_empty_sl_iid),
    DATA("SL_IID_RECORD", &sombie_empty_sl_iid),
    DATA("SL_IID_VOLUME", &sombie_empty_sl_iid),
    DATA("SL_IID_ANDROIDSIMPLEBUFFERQUEUE", &sombie_empty_sl_iid),
    DATA("SL_IID_OUTPUTMIX", &sombie_empty_sl_iid),
    DATA("SL_IID_ANDROIDCONFIGURATION", &sombie_empty_sl_iid),
    DATA("SL_IID_AUDIOIODEVICECAPABILITIES", &sombie_empty_sl_iid),

    // logging / android
    FN("__android_log_write", sombie___android_log_write),
    VAR_FN("__android_log_print", sombie_va_android_log_print, sombie___android_log_print),
    FN("android_set_abort_message", sombie_android_set_abort_message),
    FN("__system_property_get", sombie___system_property_get),
    FN("getauxval", sombie_getauxval),
    FN("__stack_chk_fail", sombie___stack_chk_fail),
    FN("__assert2", sombie___assert2),
    FN("__ctype_get_mb_cur_max", sombie___ctype_get_mb_cur_max),
    FN("__register_atfork", sombie___register_atfork),
    FN("__memcpy_chk", sombie___memcpy_chk),
    FN("__memmove_chk", sombie___memmove_chk),
    FN("__memset_chk", sombie___memset_chk),
    FN("__strlen_chk", sombie___strlen_chk),
    FN("__strchr_chk", sombie___strchr_chk),
    FN("__write_chk", sombie___write_chk),
    FN("__fread_chk", sombie___fread_chk),
    FN("__fwrite_chk", sombie___fwrite_chk),
    VAR_FN("__vsnprintf_chk", sombie_va___vsnprintf_chk, sombie___vsnprintf_chk),

    // errno / C++ runtime
    FN("__errno", sombie___errno),
    FN("__cxa_atexit", sombie___cxa_atexit),
    FN("__cxa_finalize", sombie___cxa_finalize),
    FN("__cxa_thread_atexit_impl", sombie___cxa_thread_atexit_impl),

    // stdio
    FN("fopen", sombie_fopen),
    FN("fopen64", sombie_fopen64),
    FN("fdopen", sombie_fdopen),
    FN("fclose", sombie_fclose),
    FN("fflush", sombie_fflush),
    FN("fread", sombie_fread),
    FN("fwrite", sombie_fwrite),
    FN("fseek", sombie_fseek),
    FN("ftell", sombie_ftell),
    FN("fseeko", sombie_fseeko),
    FN("ftello", sombie_ftello),
    FN("fseeko64", sombie_fseeko),
    FN("ftello64", sombie_ftello),
    FN("fgetc", sombie_fgetc),
    FN("getc", sombie_getc),
    FN("fgets", sombie_fgets),
    FN("fputc", sombie_fputc),
    FN("fputs", sombie_fputs),
    FN("putchar", sombie_putchar),
    FN("puts", sombie_puts),
    FN("feof", sombie_feof),
    FN("ferror", sombie_ferror),
    FN("clearerr", sombie_clearerr),
    FN("fileno", sombie_fileno),
    FN("setvbuf", sombie_setvbuf),
    FN("ungetc", sombie_ungetc),
    VAR_FN("printf", sombie_va_printf, sombie_printf),
    VAR_FN("sprintf", sombie_va_sprintf, sombie_sprintf),
    VAR_FN("fprintf", sombie_va_fprintf, sombie_fprintf),
    VAR_FN("vfprintf", sombie_va_vfprintf, sombie_vfprintf),
    VAR_FN("fscanf", sombie_va_fscanf, sombie_fscanf),
    VAR_FN("sscanf", sombie_va_sscanf, sombie_sscanf),
    VAR_FN("vsscanf", sombie_va_vsscanf, sombie_vsscanf),
    VAR_FN("snprintf", sombie_va_snprintf, sombie_snprintf),
    VAR_FN("vsnprintf", sombie_va_vsnprintf, sombie_vsnprintf),
    VAR_FN("vasprintf", sombie_va_vasprintf, sombie_vasprintf),
    VAR_FN("swprintf", sombie_va_swprintf, sombie_swprintf),
    FN("fputwc", sombie_fputwc),
    FN("getwc", sombie_getwc),
    FN("ungetwc", sombie_ungetwc),
    FN("remove", sombie_remove),
    FN("rename", sombie_rename),

    // file system
    VAR_FN("open", sombie_va_open, sombie_open),
    VAR_FN("openat", sombie_va_openat, sombie_openat),
    FN("close", sombie_close),
    FN("read", sombie_read),
    FN("write", sombie_write),
    FN("pread", sombie_pread),
    FN("pwrite", sombie_pwrite),
    FN("lseek", sombie_lseek),
    FN("lseek64", sombie_lseek),
    FN("pipe", sombie_pipe),
    FN("pipe2", sombie_pipe),
    FN("dup", sombie_dup),
    FN("dup2", sombie_dup2),
    FN("fsync", sombie_fsync),
    FN("fdatasync", sombie_fdatasync),
    FN("ftruncate", sombie_ftruncate),
    FN("truncate", sombie_truncate),
    FN("mkdir", sombie_mkdir),
    FN("rmdir", sombie_rmdir),
    FN("unlink", sombie_unlink),
    FN("unlinkat", sombie_unlinkat),
    FN("chmod", sombie_chmod),
    FN("fchmod", sombie_fchmod),
    FN("fchmodat", sombie_fchmodat),
    FN("chdir", sombie_chdir),
    FN("getcwd", sombie_getcwd),
    FN("realpath", sombie_realpath),
    FN("readlink", sombie_readlink),
    FN("symlink", sombie_symlink),
    FN("link", sombie_link),
    FN("mkstemp", sombie_mkstemp),
    FN("utimensat", sombie_utimensat),
    FN("stat", sombie_stat),
    FN("fstat", sombie_fstat),
    FN("lstat", sombie_lstat),
    FN("stat64", sombie_stat),
    FN("fstat64", sombie_fstat),
    FN("lstat64", sombie_lstat),
    FN("opendir", sombie_opendir),
    FN("fdopendir", sombie_fdopendir),
    FN("readdir", sombie_readdir),
    FN("readdir64", sombie_readdir),
    FN("closedir", sombie_closedir),
    FN("statvfs", sombie_statvfs),
    FN("statvfs64", sombie_statvfs),
    FN("pathconf", sombie_pathconf),
    FN("sysconf", sombie_sysconf),
    VAR_FN("fcntl", sombie_va_fcntl, sombie_fcntl),
    VAR_FN("ioctl", sombie_va_ioctl, sombie_ioctl),
    FN("sendfile", sombie_sendfile),

    // time
    FN("clock_gettime", sombie_clock_gettime),
    FN("gettimeofday", sombie_gettimeofday),
    FN("time", sombie_time),
    FN("nanosleep", sombie_nanosleep),
    FN("usleep", sombie_usleep),
    FN("sleep", sombie_sleep),
    FN("localtime_r", sombie_localtime_r),
    FN("gmtime_r", sombie_gmtime_r),
    FN("localtime", sombie_localtime),
    FN("mktime", sombie_mktime),
    FN("timegm", sombie_timegm),
    FN("strftime", sombie_strftime),
    FN("difftime", sombie_difftime),

    // process / signals
    FN("getpid", sombie_getpid),
    FN("getuid", sombie_getuid),
    FN("gettid", sombie_gettid),
    FN("exit", sombie_exit),
    FN("_exit", sombie__exit),
    FN("_Exit", sombie__exit),
    FN("abort", sombie_abort),
    FN("prctl", sombie_prctl),
    VAR_FN("syscall", sombie_va_syscall, sombie_syscall),
    FN("sigaction", sombie_sigaction),
    FN("signal", sombie_signal),
    FN("sigemptyset", sombie_sigemptyset),
    FN("sigaddset", sombie_sigaddset),
    FN("sigdelset", sombie_sigdelset),
    FN("sigfillset", sombie_sigfillset),
    FN("raise", sombie_raise),
    FN("kill", sombie_kill),

    // locale
    FN("newlocale", sombie_newlocale),
    FN("freelocale", sombie_freelocale),
    FN("uselocale", sombie_uselocale),
    FN("setlocale", sombie_setlocale),
    FN("localeconv", sombie_localeconv),
    FN("iswalpha_l", sombie_iswalpha_l),
    FN("iswblank_l", sombie_iswblank_l),
    FN("iswcntrl_l", sombie_iswcntrl_l),
    FN("iswdigit_l", sombie_iswdigit_l),
    FN("iswlower_l", sombie_iswlower_l),
    FN("iswprint_l", sombie_iswprint_l),
    FN("iswpunct_l", sombie_iswpunct_l),
    FN("iswspace_l", sombie_iswspace_l),
    FN("iswupper_l", sombie_iswupper_l),
    FN("iswxdigit_l", sombie_iswxdigit_l),
    FN("towlower_l", sombie_towlower_l),
    FN("towupper_l", sombie_towupper_l),
    FN("strtoll_l", sombie_strtoll_l),
    FN("strtoull_l", sombie_strtoull_l),
    FN("strtold_l", sombie_strtold_l),
    FN("strcoll_l", sombie_strcoll_l),
    FN("strxfrm_l", sombie_strxfrm_l),
    FN("strftime_l", sombie_strftime_l),
    FN("wcscoll_l", sombie_wcscoll_l),
    FN("wcsxfrm_l", sombie_wcsxfrm_l),
    FN("strerror_r", sombie_strerror_r),
    FN("strerror", sombie_strerror),

    // pthread / sem
    FN("pthread_self", sombie_pthread_self),
    FN("pthread_create", sombie_pthread_create),
    FN("pthread_join", sombie_pthread_join),
    FN("pthread_detach", sombie_pthread_detach),
    FN("pthread_setname_np", sombie_pthread_setname_np),
    FN("pthread_mutexattr_init", sombie_pthread_mutexattr_init),
    FN("pthread_mutexattr_destroy", sombie_pthread_mutexattr_destroy),
    FN("pthread_mutexattr_settype", sombie_pthread_mutexattr_settype),
    FN("pthread_mutexattr_gettype", sombie_pthread_mutexattr_gettype),
    FN("pthread_mutex_init", sombie_pthread_mutex_init),
    FN("pthread_mutex_destroy", sombie_pthread_mutex_destroy),
    FN("pthread_mutex_lock", sombie_pthread_mutex_lock),
    FN("pthread_mutex_trylock", sombie_pthread_mutex_trylock),
    FN("pthread_mutex_unlock", sombie_pthread_mutex_unlock),
    FN("pthread_cond_init", sombie_pthread_cond_init),
    FN("pthread_cond_destroy", sombie_pthread_cond_destroy),
    FN("pthread_cond_wait", sombie_pthread_cond_wait),
    FN("pthread_cond_timedwait", sombie_pthread_cond_timedwait),
    FN("pthread_cond_signal", sombie_pthread_cond_signal),
    FN("pthread_cond_broadcast", sombie_pthread_cond_broadcast),
    FN("pthread_rwlock_init", sombie_pthread_rwlock_init),
    FN("pthread_rwlock_destroy", sombie_pthread_rwlock_destroy),
    FN("pthread_rwlock_rdlock", sombie_pthread_rwlock_rdlock),
    FN("pthread_rwlock_wrlock", sombie_pthread_rwlock_wrlock),
    FN("pthread_rwlock_tryrdlock", sombie_pthread_rwlock_tryrdlock),
    FN("pthread_rwlock_trywrlock", sombie_pthread_rwlock_trywrlock),
    FN("pthread_rwlock_unlock", sombie_pthread_rwlock_unlock),
    FN("pthread_attr_init", sombie_pthread_attr_init),
    FN("pthread_attr_destroy", sombie_pthread_attr_destroy),
    FN("pthread_attr_setdetachstate", sombie_pthread_attr_setdetachstate),
    FN("pthread_attr_setstacksize", sombie_pthread_attr_setstacksize),
    FN("pthread_attr_getstacksize", sombie_pthread_attr_getstacksize),
    FN("pthread_attr_getstack", sombie_pthread_attr_getstack),
    FN("pthread_attr_getschedparam", sombie_pthread_attr_getschedparam),
    FN("pthread_attr_setschedparam", sombie_pthread_attr_setschedparam),
    FN("pthread_attr_setschedpolicy", sombie_pthread_attr_setschedpolicy),
    FN("pthread_getattr_np", sombie_pthread_getattr_np),
    FN("pthread_getschedparam", sombie_pthread_getschedparam),
    FN("pthread_setschedparam", sombie_pthread_setschedparam),
    FN("sched_get_priority_max", sombie_sched_get_priority_max),
    FN("sched_get_priority_min", sombie_sched_get_priority_min),
    FN("sched_getscheduler", sombie_sched_getscheduler),
    FN("sched_yield", sombie_sched_yield),
    FN("pthread_once", sombie_pthread_once),
    FN("pthread_key_create", sombie_pthread_key_create),
    FN("pthread_key_delete", sombie_pthread_key_delete),
    FN("pthread_getspecific", sombie_pthread_getspecific),
    FN("pthread_setspecific", sombie_pthread_setspecific),
    FN("sem_init", sombie_sem_init),
    FN("sem_destroy", sombie_sem_destroy),
    FN("sem_post", sombie_sem_post),
    FN("sem_wait", sombie_sem_wait),
    FN("sem_trywait", sombie_sem_trywait),
    FN("sem_timedwait", sombie_sem_timedwait),
    FN("sem_getvalue", sombie_sem_getvalue),

    // math / zlib fallbacks
    FN("sincos", sombie_sincos),
    FN("sincosf", sombie_sincosf),
    FN("inflateInit_", inflateInit_),
    FN("inflateInit2_", inflateInit2_),
    FN("inflate", inflate),
    FN("inflateEnd", inflateEnd),
    FN("deflateInit2_", deflateInit2_),
    FN("deflate", deflate),
    FN("deflateEnd", deflateEnd),

    // dlfcn
    FN("dlopen", sombie_bionic_dlopen),
    FN("dlsym", sombie_bionic_dlsym),
    FN("dlclose", sombie_bionic_dlclose),
    FN("dlerror", sombie_bionic_dlerror),
    FN("dl_iterate_phdr", sombie_dl_iterate_phdr),
    FN("dladdr", sombie_dladdr),

    // Android native window
    FN("ANativeWindow_acquire", sombie_ANativeWindow_acquire),
    FN("ANativeWindow_release", sombie_ANativeWindow_release),
    FN("ANativeWindow_setBuffersGeometry", sombie_ANativeWindow_setBuffersGeometry),
};

void *sombie_shim_lookup(const char *name, int *is_data_ptr, int *is_weak) {
    if (is_data_ptr) *is_data_ptr = 0;
    if (is_weak) *is_weak = 0;
    if (!name) return NULL;
    // Fast reject for SDL_/wgpu symbols handled by their own tables.
    if (strncmp(name, "SDL_", 4) == 0 || strncmp(name, "wgpu", 4) == 0) return NULL;
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(g_shim_syms); i++) {
        if (strcmp(g_shim_syms[i].name, name) == 0) {
            if (is_data_ptr) *is_data_ptr = g_shim_syms[i].is_data;
            return g_shim_syms[i].ptr;
        }
    }
    void *p = sombie_net_lookup(name);
    if (p) return p;
    p = sombie_audio_lookup(name);
    if (p) return p;
    return NULL;
}
