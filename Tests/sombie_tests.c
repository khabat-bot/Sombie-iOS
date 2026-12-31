#define _GNU_SOURCE
#include "sombie_internal.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

static char g_fail[1024];
int sombie_test_last_failure(char *buf, int len) {
    if (!buf || len <= 0) return 0;
    snprintf(buf, (size_t)len, "%s", g_fail);
    return 0;
}
#define FAILF(...) do { snprintf(g_fail, sizeof(g_fail), __VA_ARGS__); return -1; } while (0)

int sombie_test_shim_tables(void) {
    if (!sombie_shim_lookup("pthread_mutex_lock", NULL, NULL)) FAILF("pthread_mutex_lock missing");
    if (!sombie_shim_lookup("__errno", NULL, NULL)) FAILF("__errno missing");
    if (!sombie_shim_lookup("syscall", NULL, NULL)) FAILF("syscall missing");
    if (!sombie_shim_lookup("getaddrinfo", NULL, NULL)) FAILF("getaddrinfo missing");
    if (!sombie_sdl_lookup("SDL_Init", NULL)) FAILF("SDL_Init missing");
    if (!sombie_sdl_lookup("SDL_GetAndroidJNIEnv", NULL)) FAILF("SDL_GetAndroidJNIEnv missing");
    if (!sombie_wgpu_lookup("wgpuCreateInstance", NULL)) FAILF("wgpuCreateInstance missing");
    if (sombie_wgpu_lookup("wgpuDeviceGetPipelineCacheData", NULL) != NULL) FAILF("pipeline cache should be weak/NULL");
    if (!sombie_audio_lookup("AAudio_createStreamBuilder")) FAILF("AAudio_createStreamBuilder missing");
    g_fail[0] = 0;
    return 0;
}

int sombie_test_jit26(void) {
    if (sombie_jit26_txm_present()) FAILF("simulator should not report TXM");
    char marker = 0;
    if (sombie_jit26_prepare(&marker, sizeof(marker)) != &marker) FAILF("jit26 prepare passthrough failed");
    sombie_jit26_detach();
    g_fail[0] = 0;
    return 0;
}

int sombie_test_exec_probe(void) {
    char msg[256] = {0};
    int ok = sombie_exec_probe(msg, sizeof(msg));
    if (!ok) FAILF("exec probe failed: %s", msg);
    if (strstr(msg, "simulator=1") == NULL && sombie_ios_is_device() == 0)
        FAILF("simulator probe message unexpected: %s", msg);
    g_fail[0] = 0;
    return 0;
}

int sombie_test_jni_table(void) {
    sombie_jni_init(NULL, NULL);
    void *env = sombie_jni_env();
    if (!env) FAILF("no env");
    void **tbl = *(void ***)env;
    void *(*GetObjectClass)(void *, void *) = (void *(*)(void *, void *))tbl[31];
    void *(*GetMethodID)(void *, void *, const char *, const char *) = (void *(*)(void *, void *, const char *, const char *))tbl[33];
    void *(*CallObjectMethod)(void *, void *, void *, ...) = (void *(*)(void *, void *, void *, ...))tbl[34];
    const char *(*GetStringUTFChars)(void *, void *, unsigned char *) = (const char *(*)(void *, void *, unsigned char *))tbl[169];
    void *cls = GetObjectClass(env, sombie_jni_activity());
    if (!cls) FAILF("GetObjectClass returned null");
    const char *names[] = { "billingBuy", "billingRestore", "billingSetAccount", "googleSignIn", "askForReview", "quitApp", "restartAfterGpuLoss", "lastExitReason" };
    const char *sigs[] = { "()V", "()V", "(Ljava/lang/String;)V", "(Ljava/lang/String;Ljava/lang/String;)V", "()V", "()V", "()Z", "()Ljava/lang/String;" };
    for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++) {
        if (!GetMethodID(env, cls, names[i], sigs[i])) FAILF("missing method %s%s", names[i], sigs[i]);
    }
    void *mid = GetMethodID(env, cls, "lastExitReason", "()Ljava/lang/String;");
    if (!mid) FAILF("lastExitReason lookup failed");
    void *jstr = CallObjectMethod(env, sombie_jni_activity(), mid);
    if (!jstr) FAILF("lastExitReason returned null");
    const char *u = GetStringUTFChars(env, jstr, NULL);
    if (!u || strcmp(u, "") != 0) FAILF("lastExitReason string unexpected: %s", u ? u : "(null)");
    if (GetMethodID(env, cls, "doesNotExist", "()V") != NULL) FAILF("unknown method should be NULL");
    g_fail[0] = 0;
    return 0;
}

int sombie_test_pthread_and_errno(void) {
    extern int sombie_darwin_to_bionic_errno(int);
    extern void sombie_sync_errno_from_darwin(void);
#if defined(__APPLE__)
    if (EAGAIN != 35) { /* just a sanity note; not all SDKs match */ }
    if (sombie_darwin_to_bionic_errno(35) != 11) FAILF("EAGAIN mapping wrong: %d", sombie_darwin_to_bionic_errno(35));
    if (sombie_darwin_to_bionic_errno(60) != 110) FAILF("ETIMEDOUT mapping wrong: %d", sombie_darwin_to_bionic_errno(60));
#endif
    int (*mlock)(void *) = (int (*)(void *))sombie_shim_lookup("pthread_mutex_lock", NULL, NULL);
    int (*munlock)(void *) = (int (*)(void *))sombie_shim_lookup("pthread_mutex_unlock", NULL, NULL);
    int (*minit)(void *, const void *) = (int (*)(void *, const void *))sombie_shim_lookup("pthread_mutex_init", NULL, NULL);
    int (*mdestroy)(void *) = (int (*)(void *))sombie_shim_lookup("pthread_mutex_destroy", NULL, NULL);
    int (*cwait)(void *, void *) = (int (*)(void *, void *))sombie_shim_lookup("pthread_cond_wait", NULL, NULL);
    int (*csignal)(void *) = (int (*)(void *))sombie_shim_lookup("pthread_cond_signal", NULL, NULL);
    if (!mlock || !munlock || !minit || !mdestroy || !cwait || !csignal) FAILF("pthread shims missing");
    int mutex[10];  // 40 bytes: bionic pthread_mutex_t
    int cond[12];   // 48 bytes: bionic pthread_cond_t
    memset(mutex, 0, sizeof(mutex));
    memset(cond, 0, sizeof(cond));
    if (minit(mutex, NULL) != 0) FAILF("mutex init failed");
    if (mlock(mutex) != 0) FAILF("mutex lock failed");
    if (munlock(mutex) != 0) FAILF("mutex unlock failed");
    if (mdestroy(mutex) != 0) FAILF("mutex destroy failed");
    (void)cond; (void)cwait;
    g_fail[0] = 0;
    return 0;
}

int sombie_test_elf_loader(void) {
    // Build a minimal aarch64 ET_DYN shared object in memory.
    const size_t fsz = 0x5000;
    uint8_t *img = (uint8_t *)calloc(1, fsz);
    if (!img) FAILF("oom");
    #define P32(off, val) do { uint32_t _v = (uint32_t)(val); memcpy(img + (off), &_v, 4); } while (0)
    #define P64(off, val) do { uint64_t _v = (uint64_t)(val); memcpy(img + (off), &_v, 8); } while (0)
    // ELF header
    img[0] = 0x7f; img[1] = 'E'; img[2] = 'L'; img[3] = 'F';
    img[4] = 2; img[5] = 1; img[6] = 1; img[7] = 0;
    P32(16, 3);        // ET_DYN
    P32(18, 183);      // EM_AARCH64
    P32(20, 1);        // version
    P64(24, 0);        // entry
    P64(32, 64);       // e_phoff
    P32(52, 64);       // e_ehsize
    P32(54, 56);       // e_phentsize
    P32(56, 3);        // e_phnum
    // Program headers at 64
    // PH0: text load vaddr 0 offset 0 filesz/memsz 0x200 flags R|X
    P32(64 + 0, 1); P32(64 + 4, 5); P64(64 + 8, 0); P64(64 + 16, 0); P64(64 + 24, 0);
    P64(64 + 32, 0x400); P64(64 + 40, 0x400); P64(64 + 48, 0x1000);
    // PH1: data load vaddr 0x4000 offset 0x4000 filesz 0x300 memsz 0x1000 flags R|W
    P32(64 + 56 + 0, 1); P32(64 + 56 + 4, 6); P64(64 + 56 + 8, 0x4000); P64(64 + 56 + 16, 0x4000); P64(64 + 56 + 24, 0x4000);
    P64(64 + 56 + 32, 0x300); P64(64 + 56 + 40, 0x1000); P64(64 + 56 + 48, 0x1000);
    // PH2: dynamic vaddr 0x4000 offset 0x4000 filesz 0xb0 flags R|W
    P32(176 + 0, 2); P32(176 + 4, 6); P64(176 + 8, 0x4000); P64(176 + 16, 0x4000); P64(176 + 24, 0x4000);
    P64(176 + 32, 0xb0); P64(176 + 40, 0xb0); P64(176 + 48, 8);
    // code at 0x200 (after the ELF header)
    P32(0x200, 0x52800540u); // mov w0, #42
    P32(0x204, 0xD65F03C0u); // ret
    P32(0x208, 0x58000089u); // ldr x9, [pc, #16] -> literal at 0x218
    P32(0x20c, 0x528009AAu); // mov w10, #77
    P32(0x210, 0xB900012Au); // str w10, [x9]
    P32(0x214, 0xD65F03C0u); // ret
    // dynamic at 0x4000
    struct { int64_t tag; uint64_t val; } dyns[] = {
        { 4, 0x4160 },   // DT_HASH
        { 6, 0x4100 },   // DT_SYMTAB
        { 5, 0x4150 },   // DT_STRTAB
        { 10, 16 },      // DT_STRSZ
        { 11, 24 },      // DT_SYMENT
        { 7, 0x4180 },   // DT_RELA
        { 8, 4 * 24 },   // DT_RELASZ
        { 9, 24 },       // DT_RELAENT
        { 25, 0x4200 },  // DT_INIT_ARRAY
        { 27, 8 },       // DT_INIT_ARRAYSZ
        { 0, 0 },
    };
    for (size_t i = 0; i < sizeof(dyns) / sizeof(dyns[0]); i++) {
        P64(0x4000 + i * 16, dyns[i].tag);
        P64(0x4000 + i * 16 + 8, dyns[i].val);
    }
    // dynsym at 0x4100: 3 entries
    // sym1 answer at 0x0, sym2 mydata at 0x4220
    P32(0x4100 + 24 + 0, 1);    // st_name -> "answer"
    img[0x4100 + 24 + 4] = 0x12; // GLOBAL FUNC
    *(uint16_t *)(img + 0x4100 + 24 + 6) = 1;
    P64(0x4100 + 24 + 8, 0x200);
    P64(0x4100 + 24 + 16, 8);
    P32(0x4100 + 48 + 0, 8);    // st_name -> "mydata"
    img[0x4100 + 48 + 4] = 0x11; // GLOBAL OBJECT
    *(uint16_t *)(img + 0x4100 + 48 + 6) = 2;
    P64(0x4100 + 48 + 8, 0x4220);
    P64(0x4100 + 48 + 16, 4);
    // dynstr at 0x4150
    memcpy(img + 0x4150, "\0answer\0mydata\0", 16);
    // DT_HASH at 0x4160: nbucket=1 nchain=3 bucket[0]=1 chain[0..2]=0
    P32(0x4160, 1); P32(0x4164, 3); P32(0x4168, 1);
    P32(0x416c, 0); P32(0x4170, 0); P32(0x4174, 0);
    // relocations at 0x4180 (4 entries)
    const uint64_t R_ABS64 = 257, R_GLOB_DAT = 1025, R_JUMP_SLOT = 1026, R_RELATIVE = 1027;
    P64(0x4180, 0x218); P64(0x4180 + 8, (2ull << 32) | R_ABS64); P64(0x4180 + 16, 0);
    P64(0x4180 + 24, 0x4200); P64(0x4180 + 32, (0ull << 32) | R_RELATIVE); P64(0x4180 + 40, 0x208);
    P64(0x4180 + 48, 0x4208); P64(0x4180 + 56, (1ull << 32) | R_JUMP_SLOT); P64(0x4180 + 64, 0);
    P64(0x4180 + 72, 0x4218); P64(0x4180 + 80, (2ull << 32) | R_GLOB_DAT); P64(0x4180 + 88, 0);

    const char *tdir = getenv("TMPDIR");
    if (!tdir || !*tdir) tdir = "/tmp";
    char tmpl[512];
    snprintf(tmpl, sizeof(tmpl), "%s/sombie_test_elf_XXXXXX", tdir);
    int fd = mkstemp(tmpl);
    if (fd < 0) { free(img); FAILF("mkstemp failed: %s", strerror(errno)); }
    if (write(fd, img, fsz) != (ssize_t)fsz) { close(fd); unlink(tmpl); free(img); FAILF("write failed"); }
    close(fd);
    free(img);

    char err[512] = {0};
    sombie_elf_init_resolver();
    sombie_elf *e = sombie_elf_load(tmpl, "synthetic.so", err, sizeof(err));
    unlink(tmpl);
    if (!e) FAILF("load failed: %s", err);
    sombie_elf_register_global(e);
    if (sombie_elf_relocate(e, err, sizeof(err)) != 0) { sombie_elf_free(e); FAILF("reloc failed: %s", err); }
    if (sombie_elf_run_init(e, err, sizeof(err)) != 0) { sombie_elf_free(e); FAILF("init failed: %s", err); }
    int (*answer)(void) = (int (*)(void))sombie_elf_lookup(e, "answer");
    int *mydata = (int *)sombie_elf_lookup(e, "mydata");
    if (!answer || !mydata) { sombie_elf_free(e); FAILF("exports not found"); }
    int v = answer();
    if (v != 42) { sombie_elf_free(e); FAILF("answer returned %d", v); }
    if (*mydata != 77) { sombie_elf_free(e); FAILF("init did not run, mydata=%d", *mydata); }
    uintptr_t base = (uintptr_t)sombie_elf_base(e);
    void *got_answer = *(void **)(base + 0x4208);
    void *got_mydata = *(void **)(base + 0x4218);
    if (got_answer != (void *)answer) { sombie_elf_free(e); FAILF("JUMP_SLOT wrong: %p vs %p", got_answer, (void *)answer); }
    if (got_mydata != (void *)mydata) { sombie_elf_free(e); FAILF("GLOB_DAT wrong: %p vs %p", got_mydata, (void *)mydata); }
    sombie_elf_free(e);
    g_fail[0] = 0;
    return 0;
}

// Minimal stored-zip writer for the XAPK import test.
typedef struct { const char *name; const uint8_t *data; size_t len; } zent;
static int write_zip_file(const char *path, const zent *entries, int count) {
    FILE *f = fopen(path, "wb");
    if (!f) return -1;
    uint32_t *offsets = (uint32_t *)calloc((size_t)count, sizeof(uint32_t));
    uint32_t *crcs = (uint32_t *)calloc((size_t)count, sizeof(uint32_t));
    uint32_t *sizes = (uint32_t *)calloc((size_t)count, sizeof(uint32_t));
    if (!offsets || !crcs || !sizes) { fclose(f); return -1; }
    for (int i = 0; i < count; i++) {
        uint32_t crc = (uint32_t)crc32(0, entries[i].data, (uInt)entries[i].len);
        crcs[i] = crc; sizes[i] = (uint32_t)entries[i].len;
        long off = ftell(f); offsets[i] = (uint32_t)off;
        uint16_t nlen = (uint16_t)strlen(entries[i].name);
        uint8_t lh[30] = {0};
        lh[0] = 0x50; lh[1] = 0x4b; lh[2] = 0x03; lh[3] = 0x04;
        lh[4] = 20; // version
        memcpy(lh + 18, &crc, 4);
        memcpy(lh + 22, &sizes[i], 4);
        memcpy(lh + 26, &sizes[i], 4);
        memcpy(lh + 28, &nlen, 2); // actually name len at 26, extra at 28! fix below
        memcpy(lh + 26, &nlen, 2);
        uint16_t zero = 0; memcpy(lh + 28, &zero, 2);
        fwrite(lh, 1, 30, f);
        fwrite(entries[i].name, 1, nlen, f);
        fwrite(entries[i].data, 1, entries[i].len, f);
    }
    long cd_start = ftell(f);
    for (int i = 0; i < count; i++) {
        uint16_t nlen = (uint16_t)strlen(entries[i].name);
        uint8_t ch[46] = {0};
        ch[0] = 0x50; ch[1] = 0x4b; ch[2] = 0x01; ch[3] = 0x02;
        ch[4] = 20; ch[5] = 20;
        memcpy(ch + 16, &crcs[i], 4);
        memcpy(ch + 20, &sizes[i], 4);
        memcpy(ch + 24, &sizes[i], 4);
        memcpy(ch + 28, &nlen, 2);
        memcpy(ch + 42, &offsets[i], 4);
        fwrite(ch, 1, 46, f);
        fwrite(entries[i].name, 1, nlen, f);
    }
    long cd_end = ftell(f);
    uint32_t cd_size = (uint32_t)(cd_end - cd_start);
    uint32_t cd_off = (uint32_t)cd_start;
    uint16_t cnt = (uint16_t)count;
    uint8_t eocd[22] = {0};
    eocd[0] = 0x50; eocd[1] = 0x4b; eocd[2] = 0x05; eocd[3] = 0x06;
    memcpy(eocd + 8, &cnt, 2); memcpy(eocd + 10, &cnt, 2);
    memcpy(eocd + 12, &cd_size, 4); memcpy(eocd + 16, &cd_off, 4);
    fwrite(eocd, 1, 22, f);
    fclose(f);
    free(offsets); free(crcs); free(sizes);
    return 0;
}

int sombie_test_zip_import(void) {
    const char *tdir = getenv("TMPDIR");
    if (!tdir || !*tdir) tdir = "/tmp";
    char dir[512];
    snprintf(dir, sizeof(dir), "%s/sombie_test_import_XXXXXX", tdir);
    if (!mkdtemp(dir)) FAILF("mkdtemp failed");
    char p_base[512], p_split[512], p_xapk[512];
    snprintf(p_base, sizeof(p_base), "%s/base.apk", dir);
    snprintf(p_split, sizeof(p_split), "%s/split.apk", dir);
    snprintf(p_xapk, sizeof(p_xapk), "%s/test.xapk", dir);

    const char *manifest = "test manifest\n";
    const char *shader = "// test shader\n";
    zent base_entries[] = {
        { "assets/manifest.txt", (const uint8_t *)manifest, strlen(manifest) },
        { "assets/shaders/scene3d.wgsl", (const uint8_t *)shader, strlen(shader) },
    };
    if (write_zip_file(p_base, base_entries, 2) != 0) FAILF("write base apk failed");
    const char *dummy = "ELF";
    zent split_entries[] = {
        { "lib/arm64-v8a/libmain.so", (const uint8_t *)dummy, 3 },
        { "lib/arm64-v8a/libc++_shared.so", (const uint8_t *)dummy, 3 },
        { "lib/arm64-v8a/libSDL3.so", (const uint8_t *)dummy, 3 },
        { "lib/arm64-v8a/libwgpu_native.so", (const uint8_t *)dummy, 3 },
    };
    if (write_zip_file(p_split, split_entries, 4) != 0) FAILF("write split apk failed");
    size_t bsz = 0, ssz = 0;
    uint8_t *bdata = (uint8_t *)sombie_read_file(p_base, &bsz);
    uint8_t *sdata = (uint8_t *)sombie_read_file(p_split, &ssz);
    if (!bdata || !sdata) FAILF("read nested apks failed");
    const char *xj = "{\"package_name\":\"sombie.app\",\"version_name\":\"test-1\",\"version_code\":\"1\"}";
    zent xapk_entries[] = {
        { "manifest.json", (const uint8_t *)xj, strlen(xj) },
        { "sombie.app.apk", bdata, bsz },
        { "config.arm64_v8a.apk", sdata, ssz },
    };
    if (write_zip_file(p_xapk, xapk_entries, 3) != 0) { free(bdata); free(sdata); FAILF("write xapk failed"); }
    free(bdata); free(sdata);

    char root[512];
    snprintf(root, sizeof(root), "%s/imported", dir);
    char err[512] = {0};
    if (sombie_import_xapk(p_xapk, root, NULL, NULL, err, sizeof(err)) != 0)
        FAILF("import failed: %s", err);
    char ver[64] = {0};
    if (!sombie_game_imported(root, ver, sizeof(ver))) FAILF("imported check false");
    if (strcmp(ver, "test-1") != 0) FAILF("version mismatch: %s", ver);
    char check[512];
    snprintf(check, sizeof(check), "%s/game/manifest.txt", root);
    if (!sombie_file_exists(check)) FAILF("manifest not extracted");
    snprintf(check, sizeof(check), "%s/game/shaders/scene3d.wgsl", root);
    if (!sombie_file_exists(check)) FAILF("shader not extracted");
    snprintf(check, sizeof(check), "%s/lib/libmain.so", root);
    if (!sombie_file_exists(check)) FAILF("libmain not extracted");
    g_fail[0] = 0;
    return 0;
}
