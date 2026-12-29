#include "sombie_internal.h"
#include <errno.h>
#include <stdarg.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#ifdef __APPLE__
#include <pthread.h>
#else
#include <pthread.h>
#endif

static int g_log_fd = -1;
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_log_path[PATH_MAX];

void sombie_set_log_path(const char *path) {
    pthread_mutex_lock(&g_log_lock);
    if (g_log_fd >= 0) close(g_log_fd);
    g_log_fd = -1;
    if (path && *path) {
        snprintf(g_log_path, sizeof(g_log_path), "%s", path);
        g_log_fd = open(path, O_WRONLY | O_CREAT | O_APPEND, 0644);
    } else {
        g_log_path[0] = 0;
    }
    pthread_mutex_unlock(&g_log_lock);
}

void sombie_log_raw(const char *text, size_t len) {
    pthread_mutex_lock(&g_log_lock);
    if (g_log_fd >= 0) {
        ssize_t r = write(g_log_fd, text, len);
        (void)r;
    }
#ifdef __APPLE__
    if (getenv("SOMBIE_STDERR_LOGS")) {
        ssize_t r = write(2, text, len);
        (void)r;
    }
#else
    ssize_t r = write(2, text, len);
    (void)r;
#endif
    pthread_mutex_unlock(&g_log_lock);
}

static void log_v(const char *prefix, const char *fmt, va_list ap) {
    char buf[4096];
    size_t off = 0;
    time_t now = time(NULL);
    struct tm tmv;
    gmtime_r(&now, &tmv);
    int n = snprintf(buf, sizeof(buf), "[%02d:%02d:%02d] %s", tmv.tm_hour, tmv.tm_min, tmv.tm_sec, prefix);
    if (n > 0) off = (size_t)n < sizeof(buf) ? (size_t)n : sizeof(buf) - 1;
    va_list ap2;
    va_copy(ap2, ap);
    n = vsnprintf(buf + off, sizeof(buf) - off, fmt, ap2);
    va_end(ap2);
    if (n > 0) {
        off += (size_t)n;
        if (off > sizeof(buf) - 1) off = sizeof(buf) - 1;
    }
    if (off == 0 || buf[off - 1] != '\n') {
        if (off < sizeof(buf) - 1) buf[off++] = '\n';
    }
    sombie_log_raw(buf, off);
}

void sombie_log(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_v("", fmt, ap);
    va_end(ap);
}

void sombie_log_flush(void) {
    pthread_mutex_lock(&g_log_lock);
    if (g_log_fd >= 0) fsync(g_log_fd);
    pthread_mutex_unlock(&g_log_lock);
}

int sombie_mkdir_p(const char *path) {
    if (!path || !*path) return -1;
    char tmp[PATH_MAX];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) return -1;
    memcpy(tmp, path, len + 1);
    for (char *p = tmp + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            if (mkdir(tmp, 0755) != 0) {
                struct stat st;
                if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) return -1;
            }
            *p = '/';
        }
    }
    if (mkdir(tmp, 0755) != 0) {
        struct stat st;
        if (stat(tmp, &st) != 0 || !S_ISDIR(st.st_mode)) {
            if (errno == EEXIST) return 0;
            return -1;
        }
    }
    return 0;
}

char *sombie_read_file(const char *path, size_t *out_len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    if (fseek(f, 0, SEEK_END) != 0) { fclose(f); return NULL; }
    long sz = ftell(f);
    if (sz < 0) { fclose(f); return NULL; }
    if (fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    char *data = (char *)malloc((size_t)sz + 1);
    if (!data) { fclose(f); return NULL; }
    size_t got = fread(data, 1, (size_t)sz, f);
    fclose(f);
    data[got] = 0;
    if (out_len) *out_len = got;
    return data;
}

int sombie_write_file(const char *path, const void *data, size_t len) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    size_t put = fwrite(data, 1, len, f);
    int rc = fclose(f);
    return (put == len && rc == 0) ? 0 : -1;
}

int sombie_file_exists(const char *path) {
    struct stat st;
    return stat(path, &st) == 0;
}

int sombie_copy_file(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) return -1;
    FILE *out = fopen(dst, "wb");
    if (!out) { fclose(in); return -1; }
    char buf[65536];
    int ok = 0;
    for (;;) {
        size_t n = fread(buf, 1, sizeof(buf), in);
        if (n > 0 && fwrite(buf, 1, n, out) != n) { ok = -1; break; }
        if (n < sizeof(buf)) {
            if (ferror(in)) ok = -1;
            break;
        }
    }
    if (fclose(out) != 0) ok = -1;
    fclose(in);
    return ok;
}

int sombie_ends_with_ci(const char *s, const char *suffix) {
    size_t ls = strlen(s), lx = strlen(suffix);
    if (lx > ls) return 0;
    for (size_t i = 0; i < lx; i++) {
        char a = s[ls - lx + i], b = suffix[i];
        if (a >= 'A' && a <= 'Z') a = (char)(a - 'A' + 'a');
        if (b >= 'A' && b <= 'Z') b = (char)(b - 'A' + 'a');
        if (a != b) return 0;
    }
    return 1;
}

int sombie_starts_with(const char *s, const char *prefix) {
    return strncmp(s, prefix, strlen(prefix)) == 0;
}

const char *sombie_basename(const char *path) {
    const char *p = strrchr(path, '/');
    return p ? p + 1 : path;
}

void sombie_join_path(char *out, size_t out_len, const char *a, const char *b) {
    if (!a || !*a) {
        snprintf(out, out_len, "%s", b ? b : "");
    } else if (!b || !*b) {
        snprintf(out, out_len, "%s", a);
    } else if (a[strlen(a) - 1] == '/') {
        snprintf(out, out_len, "%s%s", a, b);
    } else {
        snprintf(out, out_len, "%s/%s", a, b);
    }
}
