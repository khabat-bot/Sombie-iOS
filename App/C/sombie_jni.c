#define _GNU_SOURCE
#include "sombie_internal.h"
#include <stdarg.h>

// A tiny fake JNI environment. Sombie only uses JNIEnv to look up and call
// nine methods on SombieActivity, read strings, and pass a byte array.

typedef struct {
    int magic;
    char *utf;
} fake_jstring;

typedef struct {
    int magic;
    int len;
    unsigned char *data;
} fake_jarray;

typedef struct {
    const char *name;
    const char *sig;
    int id;
} fake_method;

enum {
    M_BILLING_BUY = 1,
    M_BILLING_RESTORE,
    M_BILLING_SET_ACCOUNT,
    M_GOOGLE_SIGN_IN,
    M_ASK_FOR_REVIEW,
    M_QUIT_APP,
    M_RESTART_AFTER_GPU_LOSS,
    M_SET_IME_TEXT,
    M_LAST_EXIT_REASON,
};

static const fake_method g_methods[] = {
    { "billingBuy", "()V", M_BILLING_BUY },
    { "billingRestore", "()V", M_BILLING_RESTORE },
    { "billingSetAccount", "(Ljava/lang/String;)V", M_BILLING_SET_ACCOUNT },
    { "googleSignIn", "(Ljava/lang/String;Ljava/lang/String;)V", M_GOOGLE_SIGN_IN },
    { "askForReview", "()V", M_ASK_FOR_REVIEW },
    { "quitApp", "()V", M_QUIT_APP },
    { "restartAfterGpuLoss", "()Z", M_RESTART_AFTER_GPU_LOSS },
    { "setImeText", "([BZ)V", M_SET_IME_TEXT },
    { "lastExitReason", "()Ljava/lang/String;", M_LAST_EXIT_REASON },
};

static void *g_jni_table[256];
static void *g_jni_env_ptr = g_jni_table;
static char g_fake_class_token;
static char g_fake_activity_token;

static sombie_sym_fn g_resolver;
static void *g_resolver_ctx;

static void *resolve_cb(const char *name) {
    if (!g_resolver) return NULL;
    int weak = 0;
    return g_resolver(g_resolver_ctx, name, &weak);
}

static fake_jstring *make_jstring(const char *utf) {
    fake_jstring *s = (fake_jstring *)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->magic = 0x4A535452;
    s->utf = strdup(utf ? utf : "");
    return s;
}

static const char *jstring_utf(void *jstr) {
    if (!jstr) return "";
    fake_jstring *s = (fake_jstring *)jstr;
    if (s->magic != 0x4A535452) return "";
    return s->utf ? s->utf : "";
}

void *sombie_jni_env(void) { return &g_jni_env_ptr; }
void *sombie_jni_activity(void) { return &g_fake_activity_token; }

// ---- JNI method implementations --------------------------------------------

static int jni_GetVersion(void *env) { (void)env; return 0x00010006; }
static void *jni_GetObjectClass(void *env, void *obj) { (void)env; (void)obj; return &g_fake_class_token; }

static void *jni_GetMethodID(void *env, void *cls, const char *name, const char *sig) {
    (void)env; (void)cls;
    if (!name || !sig) return NULL;
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(g_methods); i++) {
        if (strcmp(g_methods[i].name, name) == 0 && strcmp(g_methods[i].sig, sig) == 0)
            return (void *)&g_methods[i];
    }
    // Some lookups use a different but compatible signature; match by name as fallback.
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(g_methods); i++) {
        if (strcmp(g_methods[i].name, name) == 0) {
            sombie_log("[jni] method %s sig mismatch: asked %s, serving %s", name, sig, g_methods[i].sig);
            return (void *)&g_methods[i];
        }
    }
    sombie_log("[jni] unknown method: %s%s", name, sig);
    return NULL;
}

static void *jni_GetStaticMethodID(void *env, void *cls, const char *name, const char *sig) {
    void *mid = jni_GetMethodID(env, cls, name, sig);
    sombie_log("[jni] GetStaticMethodID %s%s -> %s", name ? name : "?", sig ? sig : "?", mid ? "ok" : "null");
    return mid;
}

static void jni_ExceptionClear(void *env) { (void)env; }
static unsigned char jni_ExceptionCheck(void *env) { (void)env; return 0; }
static void jni_DeleteLocalRef(void *env, void *ref) { (void)env; (void)ref; }
static void *jni_NewLocalRef(void *env, void *ref) { (void)env; return ref; }
static unsigned char jni_IsSameObject(void *env, void *a, void *b) { (void)env; return a == b; }

static int jni_GetStringUTFLength(void *env, void *str) { (void)env; return (int)strlen(jstring_utf(str)); }
static const char *jni_GetStringUTFChars(void *env, void *str, unsigned char *isCopy) {
    (void)env;
    if (isCopy) *isCopy = 0;
    return jstring_utf(str);
}
static void jni_ReleaseStringUTFChars(void *env, void *str, const char *chars) { (void)env; (void)str; (void)chars; }

static void *jni_NewStringUTF(void *env, const char *utf) {
    (void)env;
    return make_jstring(utf ? utf : "");
}

static void *jni_NewString(void *env, const unsigned short *unicode, int len) {
    (void)env;
    char buf[1024];
    int n = len < (int)sizeof(buf) - 1 ? len : (int)sizeof(buf) - 1;
    for (int i = 0; i < n; i++) buf[i] = (unicode[i] < 128) ? (char)unicode[i] : '?';
    buf[n] = 0;
    return make_jstring(buf);
}

static int jni_GetStringLength(void *env, void *str) { (void)env; return (int)strlen(jstring_utf(str)); }

static void jni_GetStringUTFRegion(void *env, void *str, int start, int len, char *buf) {
    (void)env;
    if (!buf) return;
    const char *u = jstring_utf(str);
    int total = (int)strlen(u);
    if (start < 0) start = 0;
    if (start > total) start = total;
    if (len < 0) len = 0;
    if (start + len > total) len = total - start;
    memcpy(buf, u + start, (size_t)len);
    buf[len] = 0;
}

static void jni_GetStringRegion(void *env, void *str, int start, int len, unsigned short *buf) {
    (void)env;
    if (!buf) return;
    const char *u = jstring_utf(str);
    int total = (int)strlen(u);
    if (start < 0) start = 0;
    if (start > total) start = total;
    if (len < 0) len = 0;
    if (start + len > total) len = total - start;
    for (int i = 0; i < len; i++) buf[i] = (unsigned char)u[start + i];
}

static int jni_GetArrayLength(void *env, void *arr) {
    (void)env;
    if (!arr) return 0;
    fake_jarray *a = (fake_jarray *)arr;
    if (a->magic != 0x4A415252) return 0;
    return a->len;
}

static void *jni_NewByteArray(void *env, int len) {
    (void)env;
    if (len < 0) len = 0;
    fake_jarray *a = (fake_jarray *)calloc(1, sizeof(*a));
    if (!a) return NULL;
    a->magic = 0x4A415252;
    a->len = len;
    a->data = (unsigned char *)calloc((size_t)len + 1, 1);
    return a;
}

static unsigned char *jni_GetByteArrayElements(void *env, void *arr, unsigned char *isCopy) {
    (void)env;
    if (isCopy) *isCopy = 0;
    if (!arr) return NULL;
    fake_jarray *a = (fake_jarray *)arr;
    if (a->magic != 0x4A415252) return NULL;
    return a->data;
}

static void jni_ReleaseByteArrayElements(void *env, void *arr, unsigned char *elems, int mode) {
    (void)env; (void)arr; (void)elems; (void)mode;
}

static void jni_GetByteArrayRegion(void *env, void *arr, int start, int len, unsigned char *buf) {
    (void)env;
    if (!arr || !buf) return;
    fake_jarray *a = (fake_jarray *)arr;
    if (a->magic != 0x4A415252 || !a->data) return;
    if (start < 0) start = 0;
    if (start > a->len) start = a->len;
    if (len < 0) len = 0;
    if (start + len > a->len) len = a->len - start;
    memcpy(buf, a->data + start, (size_t)len);
}

static void jni_SetByteArrayRegion(void *env, void *arr, int start, int len, const unsigned char *buf) {
    (void)env;
    if (!arr || !buf) return;
    fake_jarray *a = (fake_jarray *)arr;
    if (a->magic != 0x4A415252 || !a->data) return;
    if (start < 0) start = 0;
    if (start > a->len) start = a->len;
    if (len < 0) len = 0;
    if (start + len > a->len) len = a->len - start;
    memcpy(a->data + start, buf, (size_t)len);
}

// Parse parameters of a method signature into up to 4 jvalue-ish slots.
typedef union { void *l; int i; long long j; float f; double d; } jvalue_compat;

static int parse_sig_args(const char *sig, int *kinds, int maxargs) {
    // kinds: 'L' object, 'I' int/bool/short/byte/char, 'J' long, 'F' float, 'D' double
    int n = 0;
    if (!sig || *sig != '(') return 0;
    const char *p = sig + 1;
    while (*p && *p != ')' && n < maxargs) {
        if (*p == 'L') {
            kinds[n++] = 'L';
            while (*p && *p != ';') p++;
            if (*p == ';') p++;
        } else if (*p == '[') {
            kinds[n++] = 'L';
            while (*p == '[') p++;
            if (*p == 'L') { while (*p && *p != ';') p++; if (*p == ';') p++; }
            else if (*p) p++;
        } else {
            switch (*p) {
                case 'Z': case 'B': case 'C': case 'S': case 'I': kinds[n++] = 'I'; break;
                case 'J': kinds[n++] = 'J'; break;
                case 'F': kinds[n++] = 'F'; break;
                case 'D': kinds[n++] = 'D'; break;
                default: kinds[n++] = 'I'; break;
            }
            p++;
        }
    }
    return n;
}

static void read_bionic_va_args(const fake_method *m, sombie_bionic_va *v, jvalue_compat *vals, int *argc) {
    int kinds[8];
    *argc = parse_sig_args(m->sig, kinds, 8);
    for (int i = 0; i < *argc; i++) {
        memset(&vals[i], 0, sizeof(vals[i]));
        switch (kinds[i]) {
            case 'L': vals[i].l = (void *)(uintptr_t)sombie_va_gp(v); break;
            case 'I': vals[i].i = (int)sombie_va_gp(v); break;
            case 'J': vals[i].j = (long long)sombie_va_gp(v); break;
            case 'F': { double d = sombie_va_fp(v); vals[i].f = (float)d; break; }
            case 'D': vals[i].d = sombie_va_fp(v); break;
        }
    }
}

static void read_va_args(const fake_method *m, va_list ap, jvalue_compat *vals, int *argc) {
    int kinds[8];
    *argc = parse_sig_args(m->sig, kinds, 8);
    for (int i = 0; i < *argc; i++) {
        memset(&vals[i], 0, sizeof(vals[i]));
        switch (kinds[i]) {
            case 'L': vals[i].l = va_arg(ap, void *); break;
            case 'I': vals[i].i = va_arg(ap, int); break;
            case 'J': vals[i].j = va_arg(ap, long long); break;
            case 'F': { double d = va_arg(ap, double); vals[i].f = (float)d; break; }
            case 'D': vals[i].d = va_arg(ap, double); break;
        }
    }
}

static void call_native_on_status_ex(void);

static void dispatch_method(const fake_method *m, jvalue_compat *args, int argc, int *out_bool, void **out_obj) {
    if (out_bool) *out_bool = 0;
    if (out_obj) *out_obj = NULL;
    if (!m) return;
    switch (m->id) {
        case M_BILLING_BUY:
            sombie_log("[jni] billingBuy() - Play Billing is not available on iOS (demo stays)");
            break;
        case M_BILLING_RESTORE:
            sombie_log("[jni] billingRestore() - Play Billing is not available on iOS");
            break;
        case M_BILLING_SET_ACCOUNT:
            sombie_log("[jni] billingSetAccount(%s)", argc > 0 ? jstring_utf(args[0].l) : "");
            break;
        case M_GOOGLE_SIGN_IN:
            sombie_log("[jni] googleSignIn() - Google Play services are not available on iOS, reporting failure");
            call_native_on_status_ex();
            break;
        case M_ASK_FOR_REVIEW:
            sombie_log("[jni] askForReview()");
            break;
        case M_QUIT_APP:
            sombie_log("[jni] quitApp()");
            sombie_log_flush();
            exit(0);
            break;
        case M_RESTART_AFTER_GPU_LOSS:
            sombie_log("[jni] restartAfterGpuLoss() -> false");
            if (out_bool) *out_bool = 0;
            break;
        case M_SET_IME_TEXT: {
            fake_jarray *a = argc > 0 ? (fake_jarray *)args[0].l : NULL;
            int len = (a && a->magic == 0x4A415252) ? a->len : 0;
            char *buf = (char *)malloc((size_t)len + 1);
            if (buf) {
                if (len > 0 && a->data) memcpy(buf, a->data, (size_t)len);
                buf[len] = 0;
                sombie_log("[jni] setImeText(%d bytes, %d): \"%s\"", len, argc > 1 ? args[1].i : 0, buf);
                free(buf);
            } else {
                sombie_log("[jni] setImeText(%d bytes, %d)", len, argc > 1 ? args[1].i : 0);
            }
            break;
        }
        case M_LAST_EXIT_REASON:
            if (out_obj) *out_obj = make_jstring("");
            break;
    }
}

// Callbacks exported by libmain.so.
typedef void (*cb_gs_status)(void *, void *, int, void *);
static cb_gs_status g_gsi_status_cb;

static void call_native_on_status_ex(void) {
    if (!g_gsi_status_cb) {
        g_gsi_status_cb = (cb_gs_status)resolve_cb("Java_net_makapar_sombie_GoogleSignInBridge_nativeOnStatus");
    }
    if (g_gsi_status_cb) {
        void *msg = make_jstring("Google sign-in is not available on iOS");
        g_gsi_status_cb(sombie_jni_env(), sombie_jni_activity(), 3, msg);
    } else {
        sombie_log("[jni] GoogleSignInBridge_nativeOnStatus not found");
    }
}

static void jni_CallVoidMethod(void *env, void *obj, void *mid, ...) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    if (!m) return;
    va_list ap; va_start(ap, mid);
    jvalue_compat vals[8]; int argc = 0;
    read_va_args(m, ap, vals, &argc);
    va_end(ap);
    dispatch_method(m, vals, argc, NULL, NULL);
}
static void jni_CallVoidMethodV(void *env, void *obj, void *mid, void *ap_ptr) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    if (!m || !ap_ptr) return;
    sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
    jvalue_compat vals[8]; int argc = 0;
    read_bionic_va_args(m, &v, vals, &argc);
    dispatch_method(m, vals, argc, NULL, NULL);
}
static void jni_CallVoidMethodA(void *env, void *obj, void *mid, const jvalue_compat *args) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    if (!m) return;
    int kinds[8]; int argc = parse_sig_args(m->sig, kinds, 8);
    jvalue_compat vals[8];
    for (int i = 0; i < argc; i++) vals[i] = args ? args[i] : (jvalue_compat){0};
    dispatch_method(m, vals, argc, NULL, NULL);
}

static int jni_CallBooleanMethod(void *env, void *obj, void *mid, ...) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    int result = 0;
    if (m) {
        va_list ap; va_start(ap, mid);
        jvalue_compat vals[8]; int argc = 0;
        read_va_args(m, ap, vals, &argc);
        va_end(ap);
        dispatch_method(m, vals, argc, &result, NULL);
    }
    return result;
}
static int jni_CallBooleanMethodV(void *env, void *obj, void *mid, void *ap_ptr) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    int result = 0;
    if (m && ap_ptr) {
        sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
        jvalue_compat vals[8]; int argc = 0;
        read_bionic_va_args(m, &v, vals, &argc);
        dispatch_method(m, vals, argc, &result, NULL);
    }
    return result;
}
static int jni_CallBooleanMethodA(void *env, void *obj, void *mid, const jvalue_compat *args) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    int result = 0;
    if (m) {
        jvalue_compat vals[8];
        for (int i = 0; i < 8; i++) vals[i] = args ? args[i] : (jvalue_compat){0};
        dispatch_method(m, vals, 0, &result, NULL);
    }
    return result;
}

static void *jni_CallObjectMethod(void *env, void *obj, void *mid, ...) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    void *result = NULL;
    if (m) {
        va_list ap; va_start(ap, mid);
        jvalue_compat vals[8]; int argc = 0;
        read_va_args(m, ap, vals, &argc);
        va_end(ap);
        dispatch_method(m, vals, argc, NULL, &result);
    }
    return result;
}
static void *jni_CallObjectMethodV(void *env, void *obj, void *mid, void *ap_ptr) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    void *result = NULL;
    if (m && ap_ptr) {
        sombie_bionic_va v = *(sombie_bionic_va *)ap_ptr;
        jvalue_compat vals[8]; int argc = 0;
        read_bionic_va_args(m, &v, vals, &argc);
        dispatch_method(m, vals, argc, NULL, &result);
    }
    return result;
}

// Handlers for the AAPCS64 variadic JNI thunks.
void sombie_jni_h_CallVoidMethod(void *env, void *obj, void *mid, sombie_bionic_va *va) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    if (!m) return;
    jvalue_compat vals[8]; int argc = 0;
    read_bionic_va_args(m, va, vals, &argc);
    dispatch_method(m, vals, argc, NULL, NULL);
}
int sombie_jni_h_CallBooleanMethod(void *env, void *obj, void *mid, sombie_bionic_va *va) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    int result = 0;
    if (m) {
        jvalue_compat vals[8]; int argc = 0;
        read_bionic_va_args(m, va, vals, &argc);
        dispatch_method(m, vals, argc, &result, NULL);
    }
    return result;
}
void *sombie_jni_h_CallObjectMethod(void *env, void *obj, void *mid, sombie_bionic_va *va) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    void *result = NULL;
    if (m) {
        jvalue_compat vals[8]; int argc = 0;
        read_bionic_va_args(m, va, vals, &argc);
        dispatch_method(m, vals, argc, NULL, &result);
    }
    return result;
}
static void *jni_CallObjectMethodA(void *env, void *obj, void *mid, const jvalue_compat *args) {
    (void)env; (void)obj;
    const fake_method *m = (const fake_method *)mid;
    void *result = NULL;
    if (m) {
        jvalue_compat vals[8];
        for (int i = 0; i < 8; i++) vals[i] = args ? args[i] : (jvalue_compat){0};
        dispatch_method(m, vals, 0, NULL, &result);
    }
    return result;
}

static int jni_unimplemented(void) { return 0; }

void sombie_jni_init(sombie_sym_fn fn, void *ctx) {
    g_resolver = fn;
    g_resolver_ctx = ctx;
    for (int i = 0; i < 256; i++) g_jni_table[i] = (void *)jni_unimplemented;
    g_jni_table[4] = (void *)jni_GetVersion;
    g_jni_table[17] = (void *)jni_ExceptionClear;
    g_jni_table[23] = (void *)jni_DeleteLocalRef;
    g_jni_table[24] = (void *)jni_IsSameObject;
    g_jni_table[25] = (void *)jni_NewLocalRef;
    g_jni_table[31] = (void *)jni_GetObjectClass;
    g_jni_table[33] = (void *)jni_GetMethodID;
    g_jni_table[113] = (void *)jni_GetStaticMethodID;
#if defined(__APPLE__) && defined(__aarch64__)
    g_jni_table[34] = (void *)sombie_va_jni_CallObjectMethod;
    g_jni_table[37] = (void *)sombie_va_jni_CallBooleanMethod;
    g_jni_table[61] = (void *)sombie_va_jni_CallVoidMethod;
    g_jni_table[141] = (void *)sombie_va_jni_CallVoidMethod;
#else
    g_jni_table[34] = (void *)jni_CallObjectMethod;
    g_jni_table[37] = (void *)jni_CallBooleanMethod;
    g_jni_table[61] = (void *)jni_CallVoidMethod;
    g_jni_table[141] = (void *)jni_CallVoidMethod;
#endif
    g_jni_table[35] = (void *)jni_CallObjectMethodV;
    g_jni_table[36] = (void *)jni_CallObjectMethodA;
    g_jni_table[38] = (void *)jni_CallBooleanMethodV;
    g_jni_table[39] = (void *)jni_CallBooleanMethodA;
    g_jni_table[62] = (void *)jni_CallVoidMethodV;
    g_jni_table[63] = (void *)jni_CallVoidMethodA;
    g_jni_table[142] = (void *)jni_CallVoidMethodV;
    g_jni_table[143] = (void *)jni_CallVoidMethodA;
    g_jni_table[163] = (void *)jni_NewString;
    g_jni_table[164] = (void *)jni_GetStringLength;
    g_jni_table[167] = (void *)jni_NewStringUTF;
    g_jni_table[168] = (void *)jni_GetStringUTFLength;
    g_jni_table[169] = (void *)jni_GetStringUTFChars;
    g_jni_table[170] = (void *)jni_ReleaseStringUTFChars;
    g_jni_table[171] = (void *)jni_GetArrayLength;
    g_jni_table[176] = (void *)jni_NewByteArray;
    g_jni_table[184] = (void *)jni_GetByteArrayElements;
    g_jni_table[192] = (void *)jni_ReleaseByteArrayElements;
    g_jni_table[200] = (void *)jni_GetByteArrayRegion;
    g_jni_table[208] = (void *)jni_SetByteArrayRegion;
    g_jni_table[220] = (void *)jni_GetStringRegion;
    g_jni_table[221] = (void *)jni_GetStringUTFRegion;
    g_jni_table[228] = (void *)jni_ExceptionCheck;
    sombie_log("[jni] fake JNIEnv ready (%zu methods)", SOMBIE_ARRAY_LEN(g_methods));
}

void sombie_jni_prepare_start(void) {
    g_gsi_status_cb = (cb_gs_status)resolve_cb("Java_net_makapar_sombie_GoogleSignInBridge_nativeOnStatus");
    const char *names[] = {
        "Java_net_makapar_sombie_SombieActivity_nativeOnDeepLink",
        "Java_net_makapar_sombie_SombieActivity_nativeSetImeInset",
        "Java_net_makapar_sombie_BillingBridge_nativeOnStatus",
        "Java_net_makapar_sombie_BillingBridge_nativeOnPrice",
        "Java_net_makapar_sombie_BillingBridge_nativeOnPurchase",
        "Java_net_makapar_sombie_GoogleSignInBridge_nativeOnStatus",
        "Java_net_makapar_sombie_GoogleSignInBridge_nativeOnToken",
    };
    for (size_t i = 0; i < SOMBIE_ARRAY_LEN(names); i++) {
        void *p = resolve_cb(names[i]);
        sombie_log("[jni] callback %s -> %p", names[i], p);
    }
}

void *sombie_jni_lookup(const char *name, int *is_weak) {
    (void)name;
    if (is_weak) *is_weak = 0;
    return NULL;
}
