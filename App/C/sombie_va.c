#define _GNU_SOURCE
#include "sombie_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

// AAPCS64 varargs (Android) -> Darwin arm64 varargs. Apple passes variadic
// arguments on the stack and has a bare char* va_list; Android passes them in
// x0-x7/v0-v7 and uses a descriptor struct.

uint64_t sombie_va_gp(sombie_bionic_va *v) {
    if (v->gr_offs < 0) {
        uint64_t x = *(uint64_t *)((char *)v->gr_top + v->gr_offs);
        v->gr_offs += 8;
        return x;
    }
    uint64_t x = *(uint64_t *)v->stack;
    v->stack = (char *)v->stack + 8;
    return x;
}

double sombie_va_fp(sombie_bionic_va *v) {
    if (v->vr_offs < 0) {
        double d = *(double *)((char *)v->vr_top + v->vr_offs);
        v->vr_offs += 16;
        return d;
    }
    double d = *(double *)v->stack;
    v->stack = (char *)v->stack + 8;
    return d;
}

enum { CLS_NONE, CLS_INT32, CLS_INT64, CLS_DOUBLE };

static void va_put(char *dst, size_t *off, size_t cap, const void *src,
                   size_t size, int *overflow) {
    size_t o = (*off + 7) & ~(size_t)7;
    if (o + size > cap) { *overflow = 1; return; }
    memcpy(dst + o, src, size);
    *off = o + size;
}

static size_t sombie_va_marshal(const char *fmt, sombie_bionic_va *src, void *dstv,
                                size_t cap, int scanf_mode) {
    char *dst = (char *)dstv;
    size_t off = 0;
    int overflow = 0;
    for (const char *p = fmt; p && *p; p++) {
        if (*p != '%') continue;
        p++;
        if (*p == '%') continue;
        if (scanf_mode) {
            int suppress = 0;
            if (*p == '*') { suppress = 1; p++; }
            while (*p >= '0' && *p <= '9') p++;
            while (*p && strchr("hljztqL", *p)) p++;
            if (!*p) break;
            if (*p == '[') {
                p++;
                if (*p == '^') p++;
                if (*p == ']') p++;
                while (*p && *p != ']') p++;
            }
            if (!suppress) {
                uint64_t v = sombie_va_gp(src);
                va_put(dst, &off, cap, &v, 8, &overflow);
            }
            continue;
        }
        while (*p && strchr("-+ #0'", *p)) p++;
        if (*p == '*') {
            uint64_t w = sombie_va_gp(src);
            va_put(dst, &off, cap, &w, 8, &overflow);
            p++;
        } else {
            while (*p >= '0' && *p <= '9') p++;
        }
        if (*p == '.') {
            p++;
            if (*p == '*') {
                uint64_t pr = sombie_va_gp(src);
                va_put(dst, &off, cap, &pr, 8, &overflow);
                p++;
            } else {
                while (*p >= '0' && *p <= '9') p++;
            }
        }
        int lng = 0;
        for (;;) {
            if (p[0] == 'h') { p++; if (*p == 'h') p++; }
            else if (p[0] == 'l') { lng = 1; p++; if (*p == 'l') p++; }
            else if (strchr("jztq", p[0])) { lng = 1; p++; }
            else if (p[0] == 'L') { p++; }
            else break;
        }
        if (!*p) break;
        int cls;
        switch (*p) {
            case 'd': case 'i': case 'o': case 'u': case 'x': case 'X':
                cls = lng ? CLS_INT64 : CLS_INT32; break;
            case 'c': cls = CLS_INT32; break;
            case 's': case 'p': case 'n': cls = CLS_INT64; break;
            case 'f': case 'F': case 'e': case 'E': case 'g': case 'G':
            case 'a': case 'A': cls = CLS_DOUBLE; break;
            default: cls = CLS_NONE; break;
        }
        if (cls == CLS_INT32 || cls == CLS_INT64) {
            uint64_t v = sombie_va_gp(src);
            va_put(dst, &off, cap, &v, 8, &overflow);
        } else if (cls == CLS_DOUBLE) {
            double d = sombie_va_fp(src);
            va_put(dst, &off, cap, &d, 8, &overflow);
        }
    }
    return overflow ? (size_t)-1 : off;
}

size_t sombie_va_marshal_printf(const char *fmt, sombie_bionic_va *src, void *dst, size_t cap) {
    return sombie_va_marshal(fmt, src, dst, cap, 0);
}

size_t sombie_va_marshal_scanf(const char *fmt, sombie_bionic_va *src, void *dst, size_t cap) {
    return sombie_va_marshal(fmt, src, dst, cap, 1);
}

// ---- handlers called by the asm thunks (fixed args + sombie_bionic_va*) ----

#if defined(__APPLE__) && defined(__aarch64__)
#define SOMBIE_VA_LIST_FROM(buf) va_list _ap = (va_list)(buf)
#else
#define SOMBIE_VA_LIST_FROM(buf) va_list _ap; memset(&_ap, 0, sizeof(_ap))
#endif

#define SOMBIE_MARSHAL_PRINTF(fmt, va) \
    char _mbuf[2048] __attribute__((aligned(16))); \
    if (sombie_va_marshal_printf((fmt), (va), _mbuf, sizeof(_mbuf)) == (size_t)-1) return -1; \
    SOMBIE_VA_LIST_FROM(_mbuf)

#define SOMBIE_MARSHAL_SCANF(fmt, va) \
    char _mbuf[2048] __attribute__((aligned(16))); \
    if (sombie_va_marshal_scanf((fmt), (va), _mbuf, sizeof(_mbuf)) == (size_t)-1) return -1; \
    SOMBIE_VA_LIST_FROM(_mbuf)

int sombie_va_h_printf(const char *fmt, sombie_bionic_va *va) {
    SOMBIE_MARSHAL_PRINTF(fmt, va);
    return vprintf(fmt, _ap);
}
int sombie_va_h_fprintf(FILE *f, const char *fmt, sombie_bionic_va *va) {
    SOMBIE_MARSHAL_PRINTF(fmt, va);
    return vfprintf(sombie_file_actual(f), fmt, _ap);
}
int sombie_va_h_sprintf(char *buf, const char *fmt, sombie_bionic_va *va) {
    SOMBIE_MARSHAL_PRINTF(fmt, va);
    return vsprintf(buf, fmt, _ap);
}
int sombie_va_h_snprintf(char *buf, size_t n, const char *fmt, sombie_bionic_va *va) {
    SOMBIE_MARSHAL_PRINTF(fmt, va);
    return vsnprintf(buf, n, fmt, _ap);
}
int sombie_va_h_fscanf(FILE *f, const char *fmt, sombie_bionic_va *va) {
    SOMBIE_MARSHAL_SCANF(fmt, va);
    return vfscanf(sombie_file_actual(f), fmt, _ap);
}
int sombie_va_h_sscanf(const char *s, const char *fmt, sombie_bionic_va *va) {
    SOMBIE_MARSHAL_SCANF(fmt, va);
    return vsscanf(s, fmt, _ap);
}
int sombie_va_h_swprintf(wchar_t *dst, size_t n, const wchar_t *fmt, sombie_bionic_va *va) {
    char narrow[256];
    size_t i = 0;
    if (fmt) {
        for (; fmt[i] && i + 1 < sizeof(narrow); i++)
            narrow[i] = (fmt[i] < 128) ? (char)fmt[i] : '?';
    }
    narrow[i] = 0;
    SOMBIE_MARSHAL_PRINTF(narrow, va);
    return vswprintf(dst, n, fmt, _ap);
}
int sombie_va_h_open(const char *path, int flags, sombie_bionic_va *va) {
    unsigned int mode = 0;
    if (flags & (0x40 | 0x410000)) mode = (unsigned int)sombie_va_gp(va);
    return sombie_open_mode(path, flags, mode);
}
int sombie_va_h_openat(int dirfd, const char *path, int flags, sombie_bionic_va *va) {
    unsigned int mode = 0;
    if (flags & (0x40 | 0x410000)) mode = (unsigned int)sombie_va_gp(va);
    return sombie_openat_mode(dirfd, path, flags, mode);
}
int sombie_va_h_fcntl(int fd, int cmd, sombie_bionic_va *va) {
    uintptr_t arg = (uintptr_t)sombie_va_gp(va);
    return sombie_fcntl_arg(fd, cmd, arg);
}
int sombie_va_h_ioctl(int fd, unsigned long req, sombie_bionic_va *va) {
    void *arg = (void *)(uintptr_t)sombie_va_gp(va);
    return sombie_ioctl_arg(fd, req, arg);
}
long sombie_va_h_syscall(long number, sombie_bionic_va *va) {
    unsigned long a0 = (unsigned long)sombie_va_gp(va);
    unsigned long a1 = (unsigned long)sombie_va_gp(va);
    unsigned long a2 = (unsigned long)sombie_va_gp(va);
    unsigned long a3 = (unsigned long)sombie_va_gp(va);
    unsigned long a4 = (unsigned long)sombie_va_gp(va);
    unsigned long a5 = (unsigned long)sombie_va_gp(va);
    return sombie_syscall_impl(number, a0, a1, a2, a3, a4, a5);
}
void sombie_sdl_h_Log(const char *fmt, sombie_bionic_va *va) {
    char buf[2048];
    char _mbuf[2048] __attribute__((aligned(16)));
    if (sombie_va_marshal_printf(fmt, va, _mbuf, sizeof(_mbuf)) == (size_t)-1) return;
    SOMBIE_VA_LIST_FROM(_mbuf);
    vsnprintf(buf, sizeof(buf), fmt, _ap);
    sombie_log("[SDL] %s", buf);
}

int sombie_va_h_android_log_print(int prio, const char *tag, const char *fmt, sombie_bionic_va *va) {
    char buf[2048];
    char _mbuf[2048] __attribute__((aligned(16)));
    if (sombie_va_marshal_printf(fmt, va, _mbuf, sizeof(_mbuf)) == (size_t)-1) return -1;
    SOMBIE_VA_LIST_FROM(_mbuf);
    int n = vsnprintf(buf, sizeof(buf), fmt, _ap);
    (void)prio;
    sombie_log("[android:%s] %s", tag ? tag : "?", buf);
    return n;
}

// ---- explicit va_list functions (Android passes pointer to its descriptor) ----

int sombie_va_vfprintf(FILE *f, const char *fmt, void *ap_ptr) {
    sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
    SOMBIE_MARSHAL_PRINTF(fmt, &v);
    return vfprintf(sombie_file_actual(f), fmt, _ap);
}
int sombie_va_vsnprintf(char *dst, size_t n, const char *fmt, void *ap_ptr) {
    sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
    SOMBIE_MARSHAL_PRINTF(fmt, &v);
    return vsnprintf(dst, n, fmt, _ap);
}
int sombie_va_vasprintf(char **out, const char *fmt, void *ap_ptr) {
    sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
    SOMBIE_MARSHAL_PRINTF(fmt, &v);
    return vasprintf(out, fmt, _ap);
}
int sombie_va_vsscanf(const char *s, const char *fmt, void *ap_ptr) {
    sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
    SOMBIE_MARSHAL_SCANF(fmt, &v);
    return vsscanf(s, fmt, _ap);
}
int sombie_va___vsnprintf_chk(char *dst, size_t size, int flags, size_t dst_size, const char *fmt, void *ap_ptr) {
    (void)flags;
    if (size > dst_size) sombie_log("[shim] __vsnprintf_chk overflow: %zu > %zu", size, dst_size);
    sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
    SOMBIE_MARSHAL_PRINTF(fmt, &v);
    return vsnprintf(dst, size, fmt, _ap);
}

#if defined(__APPLE__) && defined(__aarch64__)
__asm__(
    ".text\n"
    ".p2align 2\n"
    ".macro SOMBIE_VTHUNK name, handler, ngp\n"
    ".p2align 2\n"
    ".globl _\\name\n"
    "_\\name:\n"
    "stp x29, x30, [sp, #-16]!\n"
    "mov x29, sp\n"
    "sub sp, sp, #224\n"
    "stp q0, q1, [sp, #0]\n"
    "stp q2, q3, [sp, #32]\n"
    "stp q4, q5, [sp, #64]\n"
    "stp q6, q7, [sp, #96]\n"
    "stp x0, x1, [sp, #128]\n"
    "stp x2, x3, [sp, #144]\n"
    "stp x4, x5, [sp, #160]\n"
    "stp x6, x7, [sp, #176]\n"
    "add x9, sp, #192\n"
    "add x10, x29, #16\n"
    "str x10, [x9, #0]\n"
    "add x10, sp, #192\n"
    "str x10, [x9, #8]\n"
    "add x10, sp, #128\n"
    "str x10, [x9, #16]\n"
    "mov w11, #(-64 + (\\ngp * 8))\n"
    "str w11, [x9, #24]\n"
    "mov w11, #-128\n"
    "str w11, [x9, #28]\n"
    "mov x\\ngp, x9\n"
    "bl _\\handler\n"
    "add sp, sp, #224\n"
    "ldp x29, x30, [sp], #16\n"
    "ret\n"
    ".endm\n"
    "SOMBIE_VTHUNK sombie_va_printf, sombie_va_h_printf, 1\n"
    "SOMBIE_VTHUNK sombie_va_fprintf, sombie_va_h_fprintf, 2\n"
    "SOMBIE_VTHUNK sombie_va_sprintf, sombie_va_h_sprintf, 2\n"
    "SOMBIE_VTHUNK sombie_va_snprintf, sombie_va_h_snprintf, 3\n"
    "SOMBIE_VTHUNK sombie_va_fscanf, sombie_va_h_fscanf, 2\n"
    "SOMBIE_VTHUNK sombie_va_sscanf, sombie_va_h_sscanf, 2\n"
    "SOMBIE_VTHUNK sombie_va_swprintf, sombie_va_h_swprintf, 3\n"
    "SOMBIE_VTHUNK sombie_va_open, sombie_va_h_open, 2\n"
    "SOMBIE_VTHUNK sombie_va_openat, sombie_va_h_openat, 3\n"
    "SOMBIE_VTHUNK sombie_va_fcntl, sombie_va_h_fcntl, 2\n"
    "SOMBIE_VTHUNK sombie_va_ioctl, sombie_va_h_ioctl, 2\n"
    "SOMBIE_VTHUNK sombie_va_syscall, sombie_va_h_syscall, 1\n"
    "SOMBIE_VTHUNK sombie_va_android_log_print, sombie_va_h_android_log_print, 3\n"
    "SOMBIE_VTHUNK sombie_va_jni_CallVoidMethod, sombie_jni_h_CallVoidMethod, 3\n"
    "SOMBIE_VTHUNK sombie_va_jni_CallBooleanMethod, sombie_jni_h_CallBooleanMethod, 3\n"
    "SOMBIE_VTHUNK sombie_va_jni_CallObjectMethod, sombie_jni_h_CallObjectMethod, 3\n"
    "SOMBIE_VTHUNK sombie_va_SDL_Log, sombie_sdl_h_Log, 1\n"
);
#endif
